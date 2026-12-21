#include "backend/features/building_sale.h"
#include "backend/features/battlefield_pick.h"

#include <algorithm>
#include "backend/features/inspection_text.h"
#include "base/logging.h"
#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include "BuildingClass.h"
#include "BuildingTypeClass.h"
#include "HouseTypeClass.h"
#include "SessionClass.h"
#include "WWMouseClass.h"
__YRTR_END_THIRD_PARTY_HEADERS

namespace yrtr::backend::features {
namespace {
using namespace yrpp;
using movement::Live;
using movement::Lookup;
using coast::Cell;
using sale::Identity;
using sale::Reason;

bool ValidHouse(const HouseClass* h) {
  const auto houses = Live(*HouseClass::Array);
  return h && std::ranges::contains(houses, h) && h->ArrayIndex >= 0 &&
         h->ArrayIndex < std::ssize(houses) && houses[h->ArrayIndex] == h &&
         h->Type && std::ranges::contains(Live(*HouseTypeClass::Array), h->Type);
}

HouseClass* Player(uint32_t original) {
  auto* p = HouseClass::CurrentPlayer.get();
  if (!original || !ValidHouse(p) || original != p->UniqueID ||
      p->IsObserver() || p->Defeated || p->IsGameOver) return nullptr;
  return p;
}

bool Allied(const HouseClass* a, const HouseClass* b) {
  return a->IsAlliedWith(b) || b->IsAlliedWith(a);
}

bool Cooperative(const HouseClass* player) {
  if (SessionClass::IsSingleplayer()) return true;
  if (!SessionClass::IsMultiplayer() || !player->IsHumanPlayer) return false;
  for (auto* h : Live(*HouseClass::Array)) {
    if (!h || h == player) continue;
    const bool valid = ValidHouse(h);
    if (!sale::CooperativePeer(h->IsHumanPlayer, h->IsObserver(), valid,
                               valid && player->IsAlliedWith(h),
                               valid && h->IsAlliedWith(player))) return false;
  }
  return true;
}

bool Placed(const BuildingClass* b) {
  return b && b->IsAlive && b->IsOnMap && !b->InLimbo && b->Health > 0 &&
         b->Type && std::ranges::contains(Live(*BuildingTypeClass::Array), b->Type) &&
         ValidHouse(b->Owner);
}

// Do not retain the building, its owner or any foundation cell across frames.
Identity Identify(const BuildingClass& b, uint32_t epoch, uint32_t player) {
  return {epoch, player, b.Owner->UniqueID, b.UniqueID, b.Type->UniqueID};
}

// Check the entire footprint, including tags on cells other than the one
// under the cursor. Irregular foundations may have holes or a displaced origin.
bool Footprint(const BuildingClass& b, Cell hit, std::vector<intent::Marker>* marks) {
  const int w = b.Type->GetFoundationWidth(), h = b.Type->GetFoundationHeight(false);
  const auto* view = TacticalClass::Instance.get();
  if (w <= 0 || h <= 0 || w > 32 || h > 32 || !view) return false;
  bool found = false;
  for (int y = 1-h; y < h; ++y) {
    for (int x = 1-w; x < w; ++x) {
      const auto* cell = Lookup(hit + Cell{x,y});
      if (!cell || cell->GetBuilding() != &b) continue;
      found = true;
      if (cell->AttachedTag) return false;
      if (marks) {
        Point2D pixel{};
        view->CoordsToClient(cell->GetCoords(), &pixel);
        marks->push_back({pixel.X + view->TacticalPos.X, pixel.Y + view->TacticalPos.Y,
                          intent::Mark::Assigned, !x && !y});
      }
    }
  }
  return found;
}

sale::Target Inspect(Cell at, HouseClass* player, uint32_t epoch, bool reveal,
                     std::vector<intent::Marker>* marks = nullptr,
                     std::wstring* name = nullptr) {
  auto* cell = Lookup(at);
  if (!player || !cell || (!reveal && (cell->IsShrouded() || cell->IsFogged()))) return {};
  auto* b = cell->GetBuilding();
  if (!b || !std::ranges::contains(Live(*BuildingClass::Array), b) || !Placed(b) ||
      b->Type->InvisibleInGame) return {};
  const auto* h = b->Owner;
  sale::Target result{
      .id = Identify(*b, epoch, player->UniqueID),
      .human = h->IsHumanPlayer || h->IsInPlayerControl || h->LostConnection || h->IsResigner,
      .neutral = h->IsNeutral(),
      .observer = h->IsObserver(),
      .allied = Allied(player, h),
      .inactive = h->Defeated || h->IsGameOver,
      .busy = b->CurrentMission == Mission::Selling || b->QueuedMission == Mission::Selling ||
              b->CurrentMission == Mission::Construction || b->BeingWarpedOut ||
              b->WarpingOut || b->MindControlledBy || b->MindControlledByHouse,
      .protected_site = b->AttachedTag || b->Type->BridgeRepairHut || cell->AttachedTag,
      .unsellable = b->Type->Unsellable || !b->AI_Sellable};
  if (sale::Check(result) == Reason::Allowed && !Footprint(*b, at, marks)) {
    result.protected_site = true;
    if (marks) marks->clear();
  }
  if (name && sale::Check(result) == Reason::Allowed) {
    for (const unsigned char ch : b->Type->ID) {
      if (!ch) break;
      *name += wchar_t(ch);
    }
  }
  return result;
}

std::wstring Explain(Reason why) {
  switch (why) {
    case Reason::NotEnemy: return L"仅限敌对 AI 建筑";
    case Reason::Protected: return L"任务标记、桥头或占地异常，已保护";
    case Reason::Forbidden: return L"建筑或地图规则禁止出售";
    case Reason::Busy: return L"建筑正在建造、出售或状态异常";
    case Reason::Allowed: return L"左键出售绿色标记的建筑";
    default: return L"请指向敌对 AI 建筑的占地格";
  }
}

bool Post(Cell at, Identity expected) {
  auto* cell = Lookup(at);
  auto* b = cell ? cell->GetBuilding() : nullptr;
  if (!b || !std::ranges::contains(Live(*BuildingClass::Array), b) || !Placed(b) ||
      Identify(*b, expected.epoch, expected.player) != expected) return false;
  auto& out = EventClass::OutList.get();
  if (!sale::HasSpace(out.Count, out.Tail)) return false;

  // Use the SDK's native single-object order for the verified computer house.
  // The target overload is __thiscall with four stack arguments (ret 10h).
  // Keep the engine's validation and execution intact. Never sell locally.
  const TargetClass target(b);
  const volatile int rtti = target.m_RTTI;
  const EventClass order(b->Owner->ArrayIndex, EventType::SELL, target.m_ID, rtti);
  return order.Type == EventType::SELL && order.HouseIndex == b->Owner->ArrayIndex &&
         order.Data.Target.Whom.m_ID == target.m_ID &&
         order.Data.Target.Whom.m_RTTI == target.m_RTTI && EventClass::AddEvent(order);
}

struct Sample {
  Identity id;
  int current = -1, queued = -1;
};

Sample Snapshot(Identity expected) {
  for (const auto* b : Live(*BuildingClass::Array)) {
    if (!b || b->UniqueID != expected.building || !Placed(b)) continue;
    return {Identify(*b, expected.epoch, expected.player),
            static_cast<int>(b->CurrentMission), static_cast<int>(b->QueuedMission)};
  }
  return {};
}

const char* Stage(sale::Result result) {
  using enum sale::Result;
  switch (result) {
    case Queued: return "mission_queued";
    case Started: return "selling";
    case Lost: return "target_changed";
    case TimedOut: return "no_mission";
    case QueueTimeout: return "queued_without_start";
    case Interrupted: return "selling_stopped";
    case StillSelling: return "still_selling";
    default: return "queue_changed";
  }
}

std::wstring Feedback(sale::Result result, sale::Local local, bool started) {
  using enum sale::Result;
  switch (result) {
    case Queued: return L"建筑已排入出售任务，等待开始";
    case Started: return L"建筑已开始出售";
    case Lost: return started ? L"曾见出售，目标已离场或变化"
                              : L"目标离场或变化，未确认出售";
    case TimedOut:
      return local == sale::Local::Pending ? L"出售超时，仍在本机队列"
                                           : L"未见建筑执行出售，未重发";
    case QueueTimeout: return L"曾排入出售任务，未见开始";
    case Interrupted: return L"出售任务已结束，建筑仍在";
    case StillSelling: return L"仍在出售中，未确认完成";
    default: return {};
  }
}
}  // namespace

std::wstring BuildingSale::Begin(uint32_t epoch, uint32_t original, bool reveal) {
  Cancel();
  auto* player = Player(original);
  if (!epoch || !player) return L"出售 AI 建筑  ·  请先恢复原阵营";
  if (!battlefield::PlainMap()) return L"请先退出当前指令模式";
  if (!Cooperative(player)) return L"出售 AI 建筑  ·  仅限单机或合作对抗电脑";
  epoch_ = epoch;
  player_ = original;
  reveal_ = reveal;
  hint_ = L"指向敌对 AI 建筑占地  ·  绿框后左键出售  ·  右键取消";
  return hint_;
}

void BuildingSale::Press(int x, int y) {
  if (!Active() || click_.Pending() || click_.Pressed()) return;
  const auto hit = battlefield::Pick(x,y);
  click_.Press(hit ? Inspect(*hit, Player(player_), epoch_, reveal_) : sale::Target{});
}

void BuildingSale::Release(int x, int y) {
  if (!click_.Pressed()) return;
  release_ = battlefield::Pick(x,y).value_or(Cell{-1,-1});
  click_.Release();
}

void BuildingSale::Poll(uint32_t epoch, uint32_t original) {
  if (tracking_.empty()) return;
  const auto id = tracking_.front().watch.id;
  if (id.epoch != epoch || id.player != original || !Player(original)) {
    Reset();
    return;
  }
  const int frame = Unsorted::CurrentFrame;
  if (frame == last_frame_) return;
  last_frame_ = frame;
  const auto& out = EventClass::OutList.get();
  constexpr int selling = static_cast<int>(Mission::Selling);
  for (auto it = tracking_.begin(); it != tracking_.end();) {
    auto& item = *it;
    auto& watch = item.watch;
    // Leaving the local queue does not establish acceptance by the game.
    const auto receipt = watch.receipt;
    auto local = item.local;
    if (local != sale::Local::Left && receipt.Valid()) {
      local = receipt.Read(out.Head, out.Tail, out.Count, out.Timings[receipt.slot]);
    }
    const auto sample = Snapshot(watch.id);
    const auto result = watch.Observe(sample.id, sample.current == selling,
                                     sample.queued == selling, frame);
    if (result != sale::Result::Waiting || local != item.local) {
      LOG_F(INFO, "AI sale stage={} building={} submitted={} frame={} local={} current={} queued={}",
            Stage(result), watch.id.building, watch.submitted, frame,
            local == sale::Local::Left ? "left" : local == sale::Local::Pending ? "pending" : "unknown",
            sample.current, sample.queued);
    }
    item.local = local;
    auto message = Feedback(result, local, watch.started);
    if (!message.empty()) report_ = item.name + L"  ·  " + message;
    if (sale::Done(result)) it = tracking_.erase(it);
    else ++it;
  }
}

std::wstring BuildingSale::Tick(uint32_t epoch, uint32_t original, bool reveal,
                               Clock::time_point now) {
  if (!player_) return {};
  using namespace std::chrono_literals;
  auto* player = Player(original);
  if (!epoch || epoch != epoch_ || player_ != original || !player) {
    Cancel();
    return {};
  }
  if (!Pending() && now < next_) return {};
  next_ = now + 45ms;
  if (!battlefield::PlainMap() || !Cooperative(player)) {
    Cancel();
    return L"操作模式或玩家关系已变化，已取消出售";
  }
  reveal_ = reveal;
  if (Pending()) {
    std::wstring name;
    const auto current = Inspect(release_, player, epoch_, reveal, nullptr, &name);
    if (!click_.Confirm(current)) {
      const auto why = sale::Check(current);
      Cancel();
      return why == Reason::Allowed ? L"未锁定同一建筑，已取消出售" : Explain(why);
    }
    const auto& out = EventClass::OutList.get();
    const int slot = out.Tail;
    const int frame = Unsorted::CurrentFrame;
    const auto code = InspectionText(name.c_str(), name.size());
    if (!Post(release_, current.id)) {
      LOG_F(WARNING, "AI sale stage=not_enqueued building={} type={} frame={}",
            current.id.building, code, frame);
      Cancel();
      return L"出售指令未能进入本机队列";
    }
    // Post validated the slot. Keep only the timestamp and stable object IDs.
    sale::Receipt receipt{slot};
    if (receipt.Valid()) receipt.timestamp = out.Timings[slot];
    tracking_.push_back({{current.id, frame, receipt}, name});
    LOG_F(INFO, "AI sale stage=local_queue building={} type={} submitted={} mode={}",
          current.id.building, code, frame, SessionClass::IsMultiplayer() ? "MP" : "SP");
    Cancel();
    return name + L"  ·  已入本机队列，等待建筑响应";
  }
  if (Pressed()) return {};
  markers_.clear();
  auto* mouse = yrpp::WWMouseClass::Instance.get();
  auto hit = mouse ? battlefield::Pick(mouse->GetX(), mouse->GetY()) : std::nullopt;
  std::wstring name;
  const auto current = hit ? Inspect(*hit, player, epoch, reveal, &markers_, &name) : sale::Target{};
  click_.Show(current);
  const auto why = sale::Check(current);
  auto message = name.empty() ? Explain(why) : L"左键出售 " + name;
  message += L"  ·  右键或 Esc 取消";
  if (message == hint_) return {};
  hint_ = message;
  return message;
}
}  // namespace yrtr::backend::features
