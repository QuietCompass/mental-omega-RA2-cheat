#pragma once
#include <map>
#include <memory>
#include <mutex>
#include <thread>

#include "backend/hook/trainer.h"
#include "base/macro.h"
#include "base/task_queue.h"
#include "protocol/model.h"
#include "websocketpp/config/asio_no_tls.hpp"
#include "websocketpp/server.hpp"

namespace yrtr {

class Server {
 public:
  Server(backend::hook::ITrainer* trainer, uint16_t port);
  void Stop();
  void Update();

 private:
  struct quiet_config : public websocketpp::config::asio {
    // Exclude frame_header from logging.
    static const long alog_level = websocketpp::config::asio::alog_level &
                                   ~websocketpp::log::alevel::frame_header;
  };
  // using WebsocketServer = websocketpp::server<websocketpp::config::asio>;
  using WebsocketServer = websocketpp::server<quiet_config>;

  // The client connects over loopback. A longer timeout can queue enough sends
  // to make native window actions lag while the backend is shutting down.
  static constexpr int kConnTimeoutMilliseconds = 50;

  backend::hook::ITrainer* trainer_;
  std::thread evloop_;
  WebsocketServer svr_;
  // websocketpp can retain a connection after the close callback. Only the
  // network thread owns this token, and queued commands observe it weakly.
  struct OpenClient {};
  std::map<websocketpp::connection_hdl, std::shared_ptr<OpenClient>,
           std::owner_less<websocketpp::connection_hdl>>
      conns_;
  TaskQueue game_loop_ch_;
  // Unlike commands, an unread snapshot request is superseded by the next
  // tab or retry from that connection while the game loop is paused.
  using InspectionQueue = std::map<websocketpp::connection_hdl, InspectionRequest,
                                   std::owner_less<websocketpp::connection_hdl>>;
  std::mutex inspection_mutex_;
  InspectionQueue inspections_;

  void Init(uint16_t port);
  void OnOpenConn(websocketpp::connection_hdl hdl);
  void OnCloseConn(websocketpp::connection_hdl hdl);
  void OnMessage(WebsocketServer& svr, websocketpp::connection_hdl hdl,
                 WebsocketServer::message_ptr msg);
  void OnStateUpdated(State state);
  void OnGetStateEvent(websocketpp::connection_hdl hdl);
  void OnTechAction(websocketpp::connection_hdl hdl, TechAction request);
  void ReadInspection(websocketpp::connection_hdl hdl,
                      const InspectionRequest& request);
  void SendText(websocketpp::connection_hdl hdl, const std::string& data);
  void SendState(State&& state, websocketpp::connection_hdl hdl);
  void OnPostCheckboxEvent(Event<bool>&& event);
  void OnPostHouseControlEvent(Event<uint32_t>&& event);
  void OnPostRecallEnemyAircraftEvent(Event<bool>&& event);

  DISALLOW_COPY_AND_ASSIGN(Server);
};

}  // namespace yrtr
