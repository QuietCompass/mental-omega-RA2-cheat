#include "backend/features/hidden_unit_display.h"

#include <algorithm>
#include <span>

#include "base/windows_shit.h"
#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include <objbase.h>
#include "BuildingClass.h"
#include "DisplayClass.h"
#include "EventClass.h"
#include "HouseClass.h"
#include "InputManagerClass.h"
#include "MessageListClass.h"
#include "Surface.h"
#include "TacticalClass.h"
#include "TechnoClass.h"
#include "Unsorted.h"
__YRTR_END_THIRD_PARTY_HEADERS
#include "backend/features/proxy_input.h"
#include "backend/features/unit_proxy_control.h"
#include "backend/hook/hook_point.h"
#include "base/logging.h"

namespace yrtr::backend::features {
namespace {
using namespace hidden;
using yrpp::Action;
using yrpp::CellStruct;
using yrpp::CoordStruct;
using yrpp::DisplayClass;
using yrpp::ObjectClass;
using yrpp::TechnoClass;

thread_local HiddenUnitDisplay* listener = nullptr;

template <class T>
std::span<T* const> Live(const yrpp::DynamicVectorClass<T*>& list) {
  if (!list.IsInitialized || !list.Items || list.Count <= 0 ||
      list.Count > list.Capacity || list.Count > 65536) return {};
  return {list.Items, static_cast<size_t>(list.Count)};
}

bool LiveUnit(const TechnoClass* unit) {
  return unit && unit->IsOnMap && unit->IsAlive && unit->Health > 0 &&
         !unit->InLimbo && !unit->IsSinking && !unit->IsCrashing;
}

static_assert(offsetof(DisplayClass, DraggingRectangle) == 0x11CF);
static_assert(offsetof(DisplayClass, unknown_11D4) == 0x11D4);
static_assert(offsetof(DisplayClass, CurrentSWTypeIndex) == 0x11B8);
static_assert(offsetof(yrpp::GameOptionsClass, KeyForceFire1) == 0xA0);

bool HiddenInput(const DisplayClass& d) {
  if (!listener || !listener->epoch() || !yrpp::Game::IsActive ||
      GetForegroundWindow() != yrpp::Game::hWnd ||
      yrpp::MessageListClass::Instance->IsEdit ||
      d.CurrentBuilding || d.CurrentBuildingType ||
      d.RepairMode || d.SellMode || d.PowerToggleMode || d.PlanningMode ||
      d.PlaceBeaconMode || d.CurrentSWTypeIndex != -1) return false;
  const auto* input = yrpp::InputManagerClass::Instance.get();
  if (!input || input->IsForceFireKeyPressed() || input->IsForceMoveKeyPressed())
    return false;
  if (d.DraggingRectangle) return listener->ProxyControl();
  return d.unknown_bool_11D0 && !input->IsForceSelectKeyPressed();
}

struct HiddenTargets {
  const yrpp::TacticalClass* view;
  const yrpp::HouseClass* player = yrpp::HouseClass::CurrentPlayer.get();
  std::span<yrpp::HouseClass* const> houses = Live(*yrpp::HouseClass::Array);
  std::span<yrpp::HouseTypeClass* const> countries = Live(*yrpp::HouseTypeClass::Array);
  std::span<TechnoClass* const> units = Live(*TechnoClass::Array);
  std::span<yrpp::TechnoTypeClass* const> types = Live(*yrpp::TechnoTypeClass::Array);

  bool ValidHouse(const yrpp::HouseClass* h) const {
    return h && std::ranges::contains(houses, h) && h->Type &&
           std::ranges::contains(countries, h->Type);
  }

  bool Ready() const { return ValidHouse(player) && !player->IsObserver(); }

  bool Enemy(const yrpp::HouseClass* owner) const {
    return !owner->IsNeutral() && !owner->IsObserver() &&
           !player->IsAlliedWith(owner);
  }

  bool Project(TechnoClass* unit, yrpp::Point2D& anchor) const {
    if (!unit || unit->CloakState != yrpp::CloakState::Cloaked || !LiveUnit(unit) ||
        unit->Owner == player || !ValidHouse(unit->Owner) ||
        unit->Transporter || unit->BeingWarpedOut || unit->WarpingOut) return false;
    const bool deployed = unit->WhatAmI() == yrpp::AbstractType::Building;
    if (deployed) {
      if (!IsHiddenDeployment(static_cast<const yrpp::BuildingClass*>(unit))) return false;
    } else if ((unit->AbstractFlags & yrpp::AbstractFlags::Foot) ==
               yrpp::AbstractFlags::None) {
      return false;
    }
    const auto* type = unit->GetTechnoType();
    if (!type || !std::ranges::contains(types, type)) return false;
    auto coords = deployed ? unit->GetCenterCoords() : unit->GetRenderCoords();
    if (deployed) coords.Z = unit->Location.Z;
    return view->CoordsToClient(coords, &anchor) &&
           (deployed || unit->VisualCharacter(VARIANT_FALSE, nullptr) ==
                            yrpp::VisualType::Hidden);
  }
};

bool ProxySelectable(const TechnoClass* unit) {
  return unit->WhatAmI() != yrpp::AbstractType::Building ||
         (unit->GetTechnoType()->Selectable && unit->IsArmed());
}

static_assert(offsetof(TechnoClass, IsSelected) == 0x83);
static_assert(offsetof(TechnoClass, CloakState) == 0x220);
void __fastcall DeselectOnCloak(TechnoClass* unit, void*) {
  if (listener && KeepSelection(unit, listener->ProxyControl(), listener->epoch(),
                                UnitProxyControl::IsSelectedEnemy)) {
    if (unit->WhatAmI() != yrpp::AbstractType::Building) return;
    if (IsCloakDeployment(static_cast<const yrpp::BuildingClass*>(unit)) &&
        ProxySelectable(unit)) return;
  }
  unit->Deselect();
}

template <class Forward>
void ReleaseBox(Forward forward) {
  auto* view = yrpp::TacticalClass::Instance.get();
  if (!view || !(view->Band.Left || view->Band.Top)) return forward();
  const auto& band = view->Band;
  const DragBox box{band.Left, band.Top, band.Right, band.Bottom};
  BoxCandidates candidates(yrpp::Unsorted::TacticalSelectables.get(),
      view->SelectableCount, box, view->TacticalPos.X, view->TacticalPos.Y);
  const HiddenTargets targets{view};
  if (!candidates.Full() && targets.Ready()) {
    for (auto* unit : targets.units) {
      yrpp::Point2D anchor{};
      if (!targets.Project(unit, anchor) || !targets.Enemy(unit->Owner) ||
          !ProxySelectable(unit)) continue;
      candidates.Add(unit, anchor.X, anchor.Y);
      if (candidates.Full()) break;
    }
  }
  listener->Publish({});
  forward();
}

struct Hit {
  Click click;
  TechnoClass* target = nullptr;
};

Hit PickAt(const DisplayClass& d, const ObjectClass* native) {
  const auto* view = yrpp::TacticalClass::Instance.get();
  const yrpp::RectangleStruct& bounds = yrpp::DSurface::ViewBounds;
  const int x = static_cast<int>(d.unknown_11D4);
  const int y = static_cast<int>(d.unknown_11D8);
  if (!view || x < 0 || y < 0 || x >= bounds.Width || y >= bounds.Height)
    return {};
  const HiddenTargets targets{view};
  if (!targets.Ready()) return {};
  TechnoClass* best = nullptr;
  int closest = 1025;
  bool tied = false;
  for (auto* unit : targets.units) {
    yrpp::Point2D anchor{};
    if ((native && native != unit) || !targets.Project(unit, anchor)) continue;
    const int score = HitScore(int64_t(x) - anchor.X, int64_t(y) - anchor.Y,
                              unit->WhatAmI() == yrpp::AbstractType::Infantry);
    if (score < 0 || score > closest) continue;
    tied = score == closest;
    best = unit;
    closest = score;
  }
  if (!best || tied) return {};

  const auto& list = ObjectClass::CurrentObjects.get();
  const auto selected = Live(list);
  if (list.Count != std::ssize(selected)) return {};
  Selection group;
  for (const auto* entry : selected) {
    const auto found = std::ranges::find(targets.units, entry);
    if (found == targets.units.end() || !LiveUnit(*found) || !(*found)->IsSelected ||
        !targets.ValidHouse((*found)->Owner)) return {};
    group.Add((*found)->Owner == targets.player);
  }
  const auto* owner = best->Owner;
  const bool enemy = targets.Enemy(owner);
  const auto layer = best->InWhichLayer();
  const bool surface = !best->IsInAir() &&
      (layer == yrpp::Layer::Ground || layer == yrpp::Layer::Surface);
  const auto pos = yrpp::CellClass::Coord2Cell(best->Location);
  const bool selectable = listener->ProxyControl() && ProxySelectable(best);
  const Pick pick{listener->epoch(), best->UniqueID, best->GetTechnoType()->UniqueID,
                  owner->UniqueID, targets.player->UniqueID};
  return {{Route(group, enemy, surface, selectable), pick, pos.X, pos.Y}, best};
}

bool __fastcall ForceKey(const yrpp::InputManagerClass* input, void*, int key) {
  return ForceCell::current || input->IsKeyPressed(key);
}

bool __fastcall CellAction(ObjectClass* source, void*, Action action,
                           CellStruct* pos, CellStruct* alternate, bool flag) {
  auto* scope = ForceCell::current;
  if (scope) {
    if (!source || !pos || (source->AbstractFlags & yrpp::AbstractFlags::Techno) ==
            yrpp::AbstractFlags::None) return false;
    const auto* unit = static_cast<const TechnoClass*>(source);
    if (!LiveUnit(unit) || !AllowDispatch(scope->cell, {pos->X, pos->Y},
            unit->Owner == yrpp::HouseClass::CurrentPlayer.get(),
            unit->IsSelected, action == Action::Attack)) return false;
  }
  const bool accepted = source->CellClickedAction(action, pos, alternate, flag);
  if (scope) scope->dispatched |= accepted;
  return accepted;
}

void __fastcall Release(DisplayClass* display, void*, const CoordStruct* world,
                        const CellStruct* cell, ObjectClass* object,
                        Action original, DWORD extra) {
  using Native = void(__thiscall*)(DisplayClass*, const CoordStruct*,
                                  const CellStruct*, ObjectClass*, Action, DWORD);
  const auto release = reinterpret_cast<Native>(hook::kNativeLeftRelease);
  if (ForceCell::current || !display || !HiddenInput(*display))
    return release(display, world, cell, object, original, extra);
  if (display->DraggingRectangle) {
    return ReleaseBox([&] { release(display, world, cell, object, original, extra); });
  }
  if (listener->ForwardNativeMove(original == Action::Move, cell && !object,
          !Live(ObjectClass::CurrentObjects.get()).empty(), [&](bool sample) {
            if (!sample) return release(display, world, cell, object, original, extra);
            const auto& out = yrpp::EventClass::OutList.get();
            const int tail = out.Tail, count = out.Count;
            const auto selected = Live(ObjectClass::CurrentObjects.get()).size();
            release(display, world, cell, object, original, extra);
            LOG_F(INFO, "Proxy move: native release, selected={} local queue changed={}",
                  selected, out.Tail != tail || out.Count != count);
          })) return;
  if (proxy::PreserveCommand(listener->ProxyControl(),
          !Live(ObjectClass::CurrentObjects.get()).empty(), original)) {
    listener->Publish({});
    return release(display, world, cell, object, original, extra);
  }
  auto [click, target] = PickAt(*display, object);
  if (click.result == Result::Select) {
    listener->Publish({});
    return release(display, world, cell, target, SelectionAction(original), extra);
  }
  if (click.result == Result::Native) {
    listener->Publish(click);
    return release(display, world, cell, object, original, extra);
  }
  if (click.result == Result::Ground) {
    click.result = Result::Rejected;
    if (click.x >= 0 && click.x < 512 && click.y >= 0 && click.y < 512) {
      CellStruct pos{static_cast<short>(click.x), static_cast<short>(click.y)};
      const int index = yrpp::MapClass::GetCellIndex(pos);
      const auto& cells = display->Cells;
      const auto* dest = cells.IsInitialized && cells.Items && index < cells.Capacity
                             ? cells.Items[index] : nullptr;
      if (dest && dest->MapCoords.X == pos.X && dest->MapCoords.Y == pos.Y) {
        const auto center = dest->GetCoordsWithBridge();
        ForceCell scope({click.x, click.y});
        const auto selected = Live(ObjectClass::CurrentObjects.get());
        const bool accepts = std::ranges::any_of(selected, [&](const auto* src) {
          return src->MouseOverCell(&pos, false, false) == Action::Attack;
        });
        if (accepts) {
          release(display, &center, &pos, nullptr, Action::Attack, extra);
          if (scope.dispatched) click.result = Result::Ground;
          listener->Publish(click);
          return;
        }
      }
    }
  }
  listener->Publish(click);
  release(display, world, cell, nullptr, Action::None, extra);
}

}

HiddenUnitDisplay::Handlers HiddenUnitDisplay::ClickHandlers() {
  return {ForceKey, CellAction, Release, DeselectOnCloak};
}

void HiddenUnitDisplay::BindListener(bool active) {
  if (active) listener = this;
  else if (listener == this) listener = nullptr;
}

}
