#include "backend/features/building_sale.h"
#include "backend/features/battlefield_pick.h"

#include <algorithm>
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

sale::Result Observe(Identity expected, int start) {
  for (const auto* b : Live(*BuildingClass::Array)) {
    if (!b || b->UniqueID != expected.building || !Placed(b)) continue;
    return sale::Observe(expected, Identify(*b, expected.epoch, expected.player),
                         b->CurrentMission == Mission::Selling,
                         Unsorted::CurrentFrame - start);
  }
  return sale::Result::Lost;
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
  if (watch_) {
    const auto observed = Observe(watch_, submitted_);
    if (observed == sale::Result::Waiting) return {};
    Cancel();
    if (observed == sale::Result::Started) return L"AI 建筑已开始出售";
    return observed == sale::Result::Lost ? L"目标已离场或变化，未确认出售"
                                         : L"未观察到出售，未重发";
  }
  if (!battlefield::PlainMap() || !Cooperative(player)) {
    Cancel();
    return L"操作模式或玩家关系已变化，已取消出售";
  }
  reveal_ = reveal;
  if (Pending()) {
    const auto current = Inspect(release_, player, epoch_, reveal);
    if (!click_.Confirm(current)) {
      const auto why = sale::Check(current);
      Cancel();
      return why == Reason::Allowed ? L"未锁定同一建筑，已取消出售" : Explain(why);
    }
    if (!Post(release_, current.id)) {
      Cancel();
      return L"出售指令未能提交";
    }
    watch_ = current.id;
    submitted_ = yrpp::Unsorted::CurrentFrame;
    markers_.clear();
    return L"已提交 AI 建筑出售指令  ·  等待游戏确认";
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
