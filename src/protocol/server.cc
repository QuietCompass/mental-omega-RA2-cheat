#include "protocol/server.h"

#include <chrono>

#include "base/logging.h"
#include "base/thread.h"
#include "nlohmann/json.hpp"
using json = nlohmann::json;

namespace yrtr {

Server::Server(backend::hook::ITrainer* trainer, uint16_t port)
    : trainer_(trainer) {
  Init(port);
}

void Server::Init(uint16_t port) {
  game_loop_ch_.SetThreadId(GetGameLoopThreadId());
  trainer_->set_on_state_updated(
      std::bind_front(&Server::OnStateUpdated, this));
  svr_.set_open_handshake_timeout(kConnTimeoutMilliseconds);
  svr_.set_close_handshake_timeout(kConnTimeoutMilliseconds);
  svr_.set_pong_timeout(kConnTimeoutMilliseconds * 4);
  svr_.set_access_channels(websocketpp::log::alevel::all);
  svr_.clear_access_channels(websocketpp::log::alevel::frame_payload);
  svr_.init_asio();
  svr_.set_open_handler(
      [this](websocketpp::connection_hdl hdl) { OnOpenConn(hdl); });
  svr_.set_close_handler(
      [this](websocketpp::connection_hdl hdl) { OnCloseConn(hdl); });
  svr_.set_message_handler(
      [this](websocketpp::connection_hdl hdl,
             WebsocketServer::message_ptr msg) { OnMessage(svr_, hdl, msg); });
  try {
    svr_.listen("127.0.0.1", std::to_string(port));
    svr_.start_accept();
  } catch (const std::exception& e) {
    LOG_F(ERROR, "Server start listen with err={}", e.what());
  }
  if (svr_.is_listening()) {
    LOG_F(INFO, "Server start listen on port={}", port);
    evloop_ = std::thread([this]() {
      SetupNetThreadOnce();
      try {
        svr_.run();
      } catch (const std::exception& e) {
        LOG_F(ERROR, "Server exit with err={}", e.what());
      }
      DLOG_F(INFO, "Server exit");
    });
  }
}

void Server::Stop() {
  try {
    svr_.stop();
  } catch (const std::exception& e) {
    LOG_F(ERROR, "Server stop with err={}", e.what());
  }
  if (evloop_.joinable()) {
    evloop_.join();
  }
}

void Server::Update() {
  DCHECK(IsWithinGameLoopThread());
  game_loop_ch_.ExecuteTasks();
  InspectionQueue pending;
  {
    std::lock_guard lock(inspection_mutex_);
    pending.swap(inspections_);
  }
  for (const auto& [hdl, request] : pending) {
    if (!hdl.expired()) ReadInspection(hdl, request);
  }
}

void Server::OnOpenConn(websocketpp::connection_hdl hdl) {
  DCHECK(IsWithinNetThread());
  conns_.emplace(hdl, std::make_shared<OpenClient>());
}

void Server::OnCloseConn(websocketpp::connection_hdl hdl) {
  DCHECK(IsWithinNetThread());
  conns_.erase(hdl);
  std::lock_guard lock(inspection_mutex_);
  inspections_.erase(hdl);
}

void Server::OnMessage(WebsocketServer&,
                       websocketpp::connection_hdl hdl,
                       WebsocketServer::message_ptr msg) {
  DCHECK(IsWithinNetThread());
  std::string payload = msg->get_payload();
  try {
    json raw_data = json::parse(payload);
    std::string type = raw_data.at("type");
    if (type == "get_state") {
      OnGetStateEvent(hdl);
    } else if (type == "inspect") {
      if (auto request = ParseInspectionRequest(raw_data)) {
        std::lock_guard lock(inspection_mutex_);
        inspections_.insert_or_assign(hdl, std::move(*request));
      }
    } else if (type == "unlock_tech") {
      if (auto request = ParseTechAction(raw_data)) {
        OnTechAction(hdl, std::move(*request));
      }
    } else if (type == "weapon_mode") {
      if (auto request = ParseWeaponAction(raw_data)) OnWeaponAction(hdl, *request);
    } else if (type == "checkbox") {
      OnPostCheckboxEvent(ParseCheckboxEvent(raw_data));
    } else if (type == "control_house") {
      OnPostHouseControlEvent(ParseControlHouseEvent(raw_data));
    } else if (type == "recall_enemy_aircraft") {
      OnPostRecallEnemyAircraftEvent(
          ParseRecallEnemyAircraftEvent(raw_data));
    } else {
      LOG_F(ERROR, "Unknown event type={} from data={}", type, payload);
    }
  } catch (const std::exception& e) {
    LOG_F(ERROR, "Failed to parse json data={} error={}", payload, e.what());
  }
}

void Server::OnStateUpdated(State state) {
  DCHECK(IsWithinGameLoopThread());
  boost::asio::dispatch(svr_.get_io_service(), [this, state = std::move(state)]() mutable {
    DCHECK(IsWithinNetThread());
    if (conns_.empty()) return;
    try {
      const auto message = MakeGetStateEvent(std::move(state));
      for (const auto& client : conns_) SendText(client.first, message);
    } catch (const std::exception& e) {
      LOG_F(ERROR, "State broadcast failed error={}", e.what());
    }
  });
}

void Server::OnGetStateEvent(websocketpp::connection_hdl hdl) {
  DCHECK(IsWithinNetThread());
  game_loop_ch_.ExecuteOrScheduleTask([this, hdl = hdl]() {
    DCHECK(IsWithinGameLoopThread());
    State state = trainer_->state();
    boost::asio::dispatch(
        svr_.get_io_service(),
        [this, hdl = hdl, state = std::move(state)]() mutable {
          DCHECK(IsWithinNetThread());
          SendState(std::move(state), hdl);
        });
  });
}

void Server::OnTechAction(websocketpp::connection_hdl hdl, TechAction request) {
  DCHECK(IsWithinNetThread());
  const auto it = conns_.find(hdl);
  if (it == conns_.end()) return;
  const std::weak_ptr<OpenClient> client = it->second;
  const auto received = std::chrono::steady_clock::now();
  game_loop_ch_.ExecuteOrScheduleTask(
      [this, hdl, client, received, request = std::move(request)] {
        DCHECK(IsWithinGameLoopThread());
        if (client.expired() || hdl.expired()) return;
        auto result = TechActionResult::For(request);
        if (TechActionExpired(std::chrono::steady_clock::now() - received)) {
          result.reason = "expired";
        } else {
          try {
            result = trainer_->OnTechAction(request);
          } catch (const std::exception& e) {
            LOG_F(ERROR, "Tech action failed serial={} error={}",
                  request.serial, e.what());
            result.reason = "error";
          }
        }
        const bool publish = result.ok;
        boost::asio::dispatch(svr_.get_io_service(),
            [this, hdl, client, result = std::move(result)] {
              if (client.expired()) return;
              try {
                SendText(hdl, MakeTechActionResult(result));
              } catch (const std::exception& e) {
                LOG_F(ERROR, "Tech reply failed serial={} error={}",
                      result.serial, e.what());
              }
            });
        if (publish) OnStateUpdated(trainer_->state());
      });
}

void Server::OnWeaponAction(websocketpp::connection_hdl hdl, WeaponAction request) {
  DCHECK(IsWithinNetThread());
  const auto it = conns_.find(hdl);
  if (it == conns_.end()) return;
  const std::weak_ptr<OpenClient> client = it->second;
  const auto received = std::chrono::steady_clock::now();
  game_loop_ch_.ExecuteOrScheduleTask([this, hdl, client, received, request] {
    DCHECK(IsWithinGameLoopThread());
    if (client.expired() || hdl.expired()) return;
    std::string reason;
    try {
      if (TechActionExpired(std::chrono::steady_clock::now() - received))
        reason = "expired";
      else if (trainer_->state().tech_epoch != request.epoch)
        reason = "stale";
      else if (!trainer_->OnWeaponMode(request.epoch, request.uid, request.mode))
        reason = "unavailable";
    } catch (const std::exception& e) {
      LOG_F(ERROR, "Weapon mode failed serial={} error={}", request.serial, e.what());
      reason = "error";
    }
    boost::asio::dispatch(svr_.get_io_service(), [this, hdl, client, request, reason] {
      if (!client.expired()) SendText(hdl, MakeWeaponActionResult(request, reason));
    });
  });
}

void Server::ReadInspection(websocketpp::connection_hdl hdl,
                            const InspectionRequest& request) {
  DCHECK(IsWithinGameLoopThread());
  InspectionReply reply;
  try {
    reply = trainer_->Inspect(request);
  } catch (const std::exception& e) {
    LOG_F(ERROR, "Inspection read failed view={} serial={} error={}",
          request.view, request.serial, e.what());
    reply.serial = request.serial;
    reply.view = request.view;
  }
  boost::asio::dispatch(svr_.get_io_service(),
      [this, hdl, reply = std::move(reply)] {
        if (hdl.expired()) return;
        try {
          SendText(hdl, MakeInspectionReply(reply));
        } catch (const std::exception& e) {
          LOG_F(ERROR, "Inspection reply failed view={} serial={} error={}",
                reply.view, reply.serial, e.what());
        }
      });
}

void Server::SendState(State&& state, websocketpp::connection_hdl hdl) {
  SendText(hdl, MakeGetStateEvent(std::move(state)));
}

void Server::SendText(websocketpp::connection_hdl hdl, const std::string& data) {
  DCHECK(IsWithinNetThread());
  if (hdl.expired()) [[unlikely]] return;
  websocketpp::lib::error_code ec;
  svr_.send(hdl, data, websocketpp::frame::opcode::value::text, ec);
  if (ec) {
    LOG_F(ERROR, "Failed to send client data with error=[{}]{}", ec.value(),
          ec.message());
  }
}

void Server::OnPostCheckboxEvent(Event<bool>&& event) {
  DCHECK(IsWithinNetThread());
  game_loop_ch_.ExecuteOrScheduleTask([this, event = std::move(event)]() {
    trainer_->OnCheckboxEvent(event.label, event.val);
  });
}

void Server::OnPostHouseControlEvent(Event<uint32_t>&& event) {
  DCHECK(IsWithinNetThread());
  game_loop_ch_.ExecuteOrScheduleTask([this, event = std::move(event)]() {
    trainer_->OnHouseControlEvent(event.val);
  });
}

void Server::OnPostRecallEnemyAircraftEvent(Event<bool>&& event) {
  DCHECK(IsWithinNetThread());
  game_loop_ch_.ExecuteOrScheduleTask(
      [this, event = std::move(event)]() {
        DCHECK(event.val);
        trainer_->OnRecallEnemyAircraftEvent();
      });
}

}
