#include "backend/features/coast_deployment.h"

#include <algorithm>
#include <format>
#include <type_traits>
#include <unordered_set>

#include "base/windows_shit.h"
#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include <objbase.h>
#include "DisplayClass.h"
#include "EventClass.h"
#include "HouseClass.h"
#include "InfantryClass.h"
#include "Surface.h"
#include "TacticalClass.h"
#include "UnitClass.h"
#include "WWMouseClass.h"
__YRTR_END_THIRD_PARTY_HEADERS

namespace yrtr::backend::features {
namespace {

using coast::Cell;
using coast::Surface;
using yrpp::CellClass;
using yrpp::MovementZone;
using yrpp::SpeedType;
using yrpp::FootClass;
using yrpp::InfantryClass;
using yrpp::UnitClass;

template <class T>
std::span<T* const> Live(const yrpp::DynamicVectorClass<T*>& list) {
  if (!list.IsInitialized || !list.Items || list.Count <= 0 ||
      list.Count > list.Capacity || list.Count > 65536) return {};
  return {list.Items, static_cast<size_t>(list.Count)};
}

bool PlainMap() {
  const auto* d = yrpp::DisplayClass::Instance.get();
  return yrpp::Game::IsActive && d && !d->DraggingRectangle &&
         !d->CurrentBuilding && !d->CurrentBuildingType && !d->RepairMode &&
         !d->SellMode && !d->PowerToggleMode && !d->PlanningMode &&
         !d->PlaceBeaconMode && d->CurrentSWTypeIndex == -1;
}

CellClass* Lookup(Cell p) {
  const auto* map = yrpp::MapClass::Instance.get();
  if (!p.Valid() || !map || !map->Cells.IsInitialized ||
      !map->Cells.Items || p.Key() >= map->Cells.Capacity) return nullptr;
  auto* cell = map->Cells.Items[p.Key()];
  return cell && cell->MapCoords.X == p.x && cell->MapCoords.Y == p.y &&
                 map->IsWithinUsableArea(cell->MapCoords, false)
             ? cell : nullptr;
}

std::optional<Cell> Pick(int x, int y) {
  auto* view = yrpp::TacticalClass::Instance.get();
  const yrpp::RectangleStruct& bounds = yrpp::DSurface::ViewBounds;
  if (!view || x < bounds.X || y < bounds.Y ||
      x - bounds.X >= bounds.Width || y - bounds.Y >= bounds.Height) return {};
  // The native display adds the viewport origin before CoordsToCell.
  // WWMouse already supplies full surface pixels. The thiscall takes an
  // output cell and a screen point (ret 8), including the height correction.
  yrpp::CoordStruct screen{x, y, 0};
  yrpp::CellStruct hit{-1, -1};
  view->CoordsToCell(&hit, &screen);
  Cell p{hit.X, hit.Y};
  return Lookup(p) ? std::optional{p} : std::nullopt;
}

bool Mobile(const FootClass& unit, const yrpp::TechnoTypeClass& type) {
  if (!unit.IsSelected || !unit.IsAlive || unit.InLimbo || !unit.IsOnMap ||
      unit.Health <= 0 || unit.IsSinking || unit.IsCrashing || unit.Deactivated ||
      unit.IsImmobilized || unit.BeingWarpedOut || unit.WarpingOut ||
      type.Naval || type.IsTrain || type.Speed <= 0 || type.ConsideredAircraft ||
      type.MovementZone == MovementZone::Fly ||
      type.MovementZone < MovementZone::Normal ||
      type.MovementZone > MovementZone::CrusherAll) return false;
  return type.SpeedType == SpeedType::Foot || type.SpeedType == SpeedType::Track ||
         type.SpeedType == SpeedType::Wheel || type.SpeedType == SpeedType::Amphibious ||
         type.SpeedType == SpeedType::Hover;
}

struct Member {
  FootClass* unit;
  const yrpp::TechnoTypeClass* type;
  coast::Rank rank;
};

struct Selection {
  yrpp::HouseClass* player = nullptr;
  std::vector<Member> units;
  std::vector<uint32_t> ids;
  std::vector<Cell> locations;
};

Selection ReadSelection(uint32_t house) {
  Selection result;
  auto* player = yrpp::HouseClass::CurrentPlayer.get();
  const auto houses = Live(*yrpp::HouseClass::Array);
  if (!player || !std::ranges::contains(houses, player) ||
      player->IsObserver() || (house && player->UniqueID != house) ||
      player->ArrayIndex < 0 || player->ArrayIndex >= std::ssize(houses) ||
      houses[player->ArrayIndex] != player) return result;
  const auto selected = Live(yrpp::ObjectClass::CurrentObjects.get());
  if (selected.empty()) return result;
  std::unordered_set<const yrpp::ObjectClass*> wanted(selected.begin(), selected.end());
  result.player = player;
  // Iterate live object tables, never dereference a stale selection entry.
  // Keep the original vehicle eligibility and use the infantry's own type
  // for both movement and the crushability it retains while moving.
  const auto gather = [&]<class Object, class Type>(
                          std::span<Object* const> objects,
                          std::span<Type* const> types) {
    std::unordered_set<const Type*> valid(types.begin(), types.end());
    for (auto* unit : objects) {
      if (!unit || !wanted.erase(unit) || unit->Owner != player || !unit->Type ||
          !valid.contains(unit->Type) || !Mobile(*unit, *unit->Type)) continue;
      auto rank = coast::Rank::Vehicle;
      if constexpr (std::is_same_v<Object, InfantryClass>) {
        if (unit->IsFallingDown || unit->InAir) continue;
        rank = unit->Type->Crushable ? coast::Rank::Infantry
                                     : coast::Rank::UncrushableInfantry;
      } else if (unit->Type->SpeedType == SpeedType::Foot) {
        continue;
      }
      const auto pos = CellClass::Coord2Cell(unit->Location);
      Cell p{pos.X, pos.Y};
      if (!p.Valid()) continue;
      result.units.push_back({unit, unit->Type, rank});
      result.ids.push_back(unit->UniqueID);
      result.locations.push_back(p);
    }
  };
  gather(Live(*UnitClass::Array), Live(*yrpp::UnitTypeClass::Array));
  if (!wanted.empty())
    gather(Live(*InfantryClass::Array), Live(*yrpp::InfantryTypeClass::Array));
  return result;
}

struct LiveBoard final : coast::Board {
  explicit LiveBoard(const Selection& selection) : selected(selection) {}
  const Selection& selected;

  coast::Rank FrontRank(int i) const override { return selected.units[i].rank; }

  coast::Tile Read(Cell p) const override {
    auto* c = Lookup(p);
    if (!c || c->LandType < yrpp::LandType::Clear ||
        c->LandType > yrpp::LandType::Weeds ||
        c->ContainsBridge() || c->ContainsBridgeEx() ||
        c->LandType == yrpp::LandType::Rock || c->Tile_Is_Cliff() ||
        c->Tile_Is_DestroyableCliff()) return {};
    const auto kind = c->LandType == yrpp::LandType::Water ? Surface::Water :
                      c->LandType == yrpp::LandType::Beach ? Surface::Beach :
                                                             Surface::Land;
    // Test the merged terrain and overlays as an amphibious approach. A
    // parked vehicle does not change whether this is a landing contour.
    const bool open = c->IsClearToMove(SpeedType::Amphibious, true, true, -1,
                                       MovementZone::Amphibious, -1, false);
    return {kind, c->Height, c->SlopeIndex != 0, open};
  }

  bool CanPark(int i, Cell p) const override {
    auto* cell = Lookup(p);
    auto* u = selected.units[i].unit;
    if (!cell || cell->ContainsBridge() || cell->ContainsBridgeEx() ||
        cell->GetBuilding() || cell->GetTerrain(false)) return false;
    if (const auto* occupant = cell->GetUnit(false))
      return occupant == u && selected.locations[i] == p;
    // Keep one destination per cell even though infantry have subpositions.
    // A selected occupant may keep its place without another move event.
    if (const auto* occupant = cell->GetInfantry(false))
      return occupant == u && selected.locations[i] == p;
    const auto& t = *selected.units[i].type;
    return cell->IsClearToMove(t.SpeedType, false, false, -1,
                               t.MovementZone, -1, false) &&
           u->IsInSameZoneAsCoords(cell->GetCoords());
  }
};

// The YRpp MegaMission constructor uses the native thiscall (ret 28h).
// The native Move event has a null target and follow object. The destination
// is a cell, never a shared group center. Only post to the local outgoing
// event ring. Execution, pathfinding and subsequent player orders stay native.
bool PostMove(const Selection& selected, const coast::Order& order) {
  auto* unit = selected.units[order.unit].unit;
  auto* dest = Lookup(order.to);
  auto& out = yrpp::EventClass::OutList.get();
  if (!dest || !unit->IsSelected || unit->Owner != selected.player ||
      unit->UniqueID != selected.ids[order.unit] ||
      selected.player != yrpp::HouseClass::CurrentPlayer.get() ||
      out.Count < 0 || out.Count >= 128 || out.Tail < 0 || out.Tail >= 128)
    return false;
  static_assert(offsetof(yrpp::EventClass, Data) == 7);
  static_assert(offsetof(yrpp::EventData, MegaMission.Destination) == 12);
  yrpp::EventClass event(selected.player->ArrayIndex, yrpp::TargetClass(unit),
                         yrpp::Mission::Move, yrpp::TargetClass{},
                         yrpp::TargetClass(dest), yrpp::TargetClass{});
  event.IsExecuted = false;
  event.Data.MegaMission._gap_ = 0;
  return event.Type == yrpp::EventType::MEGAMISSION &&
         event.Data.MegaMission.Destination.m_RTTI ==
             static_cast<int>(yrpp::AbstractType::Cell) &&
         yrpp::EventClass::AddEvent(event);
}

std::wstring Submit(const Selection& selected, const coast::Plan& plan) {
  if (plan.result == coast::Result::NoShore) return L"附近没有可登陆岸线";
  if (plan.result == coast::Result::Disconnected) return L"请在同一段岸线上拖动";
  if (plan.result == coast::Result::NoSpace) return L"岸边两排没有可到达的空位";
  const auto [front, back, busy] =
      coast::Dispatch(plan.orders, [&](const coast::Order& order) {
        const bool parked = selected.locations[order.unit] == order.to &&
                            !selected.units[order.unit].unit->Destination;
        return parked || PostMove(selected, order);
      });
  const int rest = static_cast<int>(selected.units.size()) - front - back;
  auto message = std::format(L"沿岸布阵  ·  第一排 {}  第二排 {}", front, back);
  if (rest) message += std::format(L"  ·  {} 个单位未分配", rest);
  if (busy) message += L"（指令繁忙）";
  return message;
}

}  // namespace

std::wstring CoastDeployment::Begin(uint32_t epoch, uint32_t original_house) {
  Cancel();
  if (!epoch || !PlainMap()) return L"请先退出当前指令模式";
  auto selected = ReadSelection(original_house);
  if (selected.units.empty()) return L"请先选中己方地面载具或步兵";
  epoch_ = epoch;
  house_ = selected.player->UniqueID;
  selection_ = std::move(selected.ids);
  return L"沿岸布阵  ·  载具优先，步兵补位  ·  单击或拖选，右键取消";
}

void CoastDeployment::Press(int x, int y) {
  if (!Active() || pressed_ || pending_) return;
  pressed_ = true;
  start_ = Pick(x, y);
  next_ = {};
}

void CoastDeployment::Release(int x, int y) {
  if (!pressed_) return;
  pressed_ = false;
  pending_ = true;
  finish_ = Pick(x, y);
}

std::wstring CoastDeployment::Tick(uint32_t epoch, Clock::time_point now) {
  if (!Active()) return {};
  if (!epoch || epoch != epoch_ || !PlainMap()) {
    Cancel();
    return L"沿岸布阵已取消";
  }
  if (!pending_ && now < next_) return {};
  next_ = now + std::chrono::milliseconds(45);
  markers_.clear();
  const auto current = ReadSelection(house_);
  if (current.ids != selection_) {
    Cancel();
    return L"选区已变化，沿岸布阵已取消";
  }
  const auto* view = yrpp::TacticalClass::Instance.get();
  auto* mouse = yrpp::WWMouseClass::Instance.get();
  auto cursor = pending_ ? finish_ : mouse ? Pick(mouse->GetX(), mouse->GetY())
                                          : std::nullopt;
  auto anchor = pressed_ || pending_ ? start_ : cursor;
  if (!view || !anchor || !cursor) {
    if (!pending_) return Hint(L"沿岸布阵  ·  移到岸边预览  ·  右键或 Esc 取消");
    Cancel();
    return L"请在战场内指定岸线";
  }
  const LiveBoard board(current);
  const auto plan = coast::Arrange(board, current.locations, *anchor,
                                  cursor != anchor ? cursor : std::nullopt);
  if (pending_) {
    // Disarm before publishing events. A repeated frame cannot replay them.
    Cancel();
    return Submit(current, plan);
  }
  for (const auto& order : plan.orders) {
    if (const auto* cell = Lookup(order.to)) {
      yrpp::Point2D pixel{};
      view->CoordsToClient(cell->GetCoords(), &pixel);
      markers_.push_back({pixel.X + view->TacticalPos.X,
                          pixel.Y + view->TacticalPos.Y});
    }
  }
  if (plan.result == coast::Result::Disconnected)
    return Hint(L"岸段不连通  ·  请拖回同一段岸线  ·  右键取消");
  if (plan.result == coast::Result::NoSpace)
    return Hint(L"两排均无可达空位  ·  请换一段岸线  ·  右键取消");
  if (plan.result != coast::Result::Ready)
    return Hint(L"沿岸布阵  ·  移到可登陆岸边单击或拖选  ·  右键取消");
  const auto front = std::ranges::count(plan.orders, 1, &coast::Order::row);
  return Hint(std::format(L"第一排 {}  第二排 {}  ·  {}  ·  右键取消",
                          front, std::ssize(plan.orders) - front,
                          pressed_ ? L"松开左键确认" : L"单击或拖选岸段"));
}

std::wstring CoastDeployment::Hint(std::wstring text) {
  if (text == hint_) return {};
  hint_ = text;
  return text;
}

}  // namespace yrtr::backend::features
