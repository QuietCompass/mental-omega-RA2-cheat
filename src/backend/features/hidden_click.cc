#include "backend/features/hidden_unit_display.h"

#include <algorithm>
#include <span>

#include "base/windows_shit.h"
#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include <objbase.h>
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

// LeftMouseButtonDown stores a viewport-relative press at +11D4/+11D8
// and arms +11D0. LeftMouseButtonUp clears it, including on Action::None.
// Native band selection and modal tools must see their original release.
static_assert(offsetof(DisplayClass, DraggingRectangle) == 0x11CF);
static_assert(offsetof(DisplayClass, unknown_11D4) == 0x11D4);
static_assert(offsetof(DisplayClass, CurrentSWTypeIndex) == 0x11B8);
static_assert(offsetof(yrpp::GameOptionsClass, KeyForceFire1) == 0xA0);

bool PlainClick(const DisplayClass& d) {
  if (!listener || !listener->epoch() || !yrpp::Game::IsActive ||
      GetForegroundWindow() != yrpp::Game::hWnd ||
      yrpp::MessageListClass::Instance->IsEdit || d.DraggingRectangle ||
      !d.unknown_bool_11D0 || d.CurrentBuilding || d.CurrentBuildingType ||
      d.RepairMode || d.SellMode || d.PowerToggleMode || d.PlanningMode ||
      d.PlaceBeaconMode || d.CurrentSWTypeIndex != -1) return false;
  const auto* input = yrpp::InputManagerClass::Instance.get();
  return input && !input->IsForceSelectKeyPressed() &&
         !input->IsForceFireKeyPressed() && !input->IsForceMoveKeyPressed();
}

Click PickAt(const DisplayClass& d, const ObjectClass* native) {
  const auto* view = yrpp::TacticalClass::Instance.get();
  const yrpp::RectangleStruct& bounds = yrpp::DSurface::ViewBounds;
  const int x = static_cast<int>(d.unknown_11D4);
  const int y = static_cast<int>(d.unknown_11D8);
  if (!view || x < 0 || y < 0 || x >= bounds.Width || y >= bounds.Height)
    return {};
  const auto houses = Live(*yrpp::HouseClass::Array);
  const auto countries = Live(*yrpp::HouseTypeClass::Array);
  const auto* player = yrpp::HouseClass::CurrentPlayer.get();
  const auto valid_house = [&](const yrpp::HouseClass* h) {
    return h && std::ranges::contains(houses, h) && h->Type &&
           std::ranges::contains(countries, h->Type);
  };
  if (!valid_house(player) || player->IsObserver()) return {};
  const auto units = Live(*TechnoClass::Array);
  const auto types = Live(*yrpp::TechnoTypeClass::Array);
  const TechnoClass* best = nullptr;
  int closest = 1025;
  bool tied = false;
  for (const auto* unit : units) {
    // A visible object under the cursor always has priority.
    if (!unit || (native && native != unit) ||
        unit->CloakState != yrpp::CloakState::Cloaked || !LiveUnit(unit) ||
        unit->Owner == player || !valid_house(unit->Owner) ||
        (unit->AbstractFlags & yrpp::AbstractFlags::Foot) ==
            yrpp::AbstractFlags::None) continue;
    const auto* type = unit->GetTechnoType();
    if (!type || !std::ranges::contains(types, type)) continue;
    yrpp::Point2D anchor{};
    if (!view->CoordsToClient(unit->GetRenderCoords(), &anchor)) continue;
    const int score = HitScore(int64_t(x) - anchor.X, int64_t(y) - anchor.Y,
                              unit->WhatAmI() == yrpp::AbstractType::Infantry);
    if (score < 0 || score > closest ||
        unit->VisualCharacter(VARIANT_FALSE, nullptr) != yrpp::VisualType::Hidden)
      continue;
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
    const auto found = std::ranges::find(units, entry);
    if (found == units.end() || !LiveUnit(*found) || !(*found)->IsSelected ||
        !valid_house((*found)->Owner)) return {};
    group.Add((*found)->Owner == player);
  }
  const auto* owner = best->Owner;
  const bool enemy = !owner->IsNeutral() && !owner->IsObserver() &&
                     !player->IsAlliedWith(owner);
  const auto layer = best->InWhichLayer();
  const bool surface = !best->IsInAir() &&
      (layer == yrpp::Layer::Ground || layer == yrpp::Layer::Surface);
  const auto pos = yrpp::CellClass::Coord2Cell(best->Location);
  return {Route(group, enemy, surface),
          {listener->epoch(), best->UniqueID, best->GetTechnoType()->UniqueID,
           owner->UniqueID, player->UniqueID}, pos.X, pos.Y};
}

// MouseOverCell reads KeyForceFire1 and calls __thiscall IsKeyPressed(key).
// The unused EDX argument preserves the original ECX and ret 4 ABI.
bool __fastcall ForceKey(const yrpp::InputManagerClass* input, void*, int key) {
  return ForceCell::current || input->IsKeyPressed(key);
}

// The group dispatch resolves MouseOverCell again for each member, then
// calls vtable +140h (__thiscall, ret 10h). Never turn a rejected attack into
// a move, deploy, or another action for an unarmed member of a mixed group.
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

// The tactical WM_LBUTTONUP caller has five stack arguments and ECX=this.
// Forward once to the verified original (ret 14h), including its UI cleanup
// on inspect/rejection. The object argument is null for every converted click.
void __fastcall Release(DisplayClass* display, void*, const CoordStruct* world,
                        const CellStruct* cell, ObjectClass* object,
                        Action original, DWORD extra) {
  using Native = void(__thiscall*)(DisplayClass*, const CoordStruct*,
                                  const CellStruct*, ObjectClass*, Action, DWORD);
  const auto release = reinterpret_cast<Native>(hook::kNativeLeftRelease);
  if (ForceCell::current || !display || !PlainClick(*display))
    return release(display, world, cell, object, original, extra);
  // Forward the unmodified native release before looking for a nearby
  // cloaked sprite. Its screen hit box can overlap a valid ground move.
  // Observe only local queue activity, which is not a multiplayer receipt.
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
  auto click = PickAt(*display, object);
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
        // Ask the real selection for its ground action. Disallow a fallback
        // move if the engine rejects force fire (including actual shroud).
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

}  // namespace

HiddenUnitDisplay::Handlers HiddenUnitDisplay::ClickHandlers() {
  return {ForceKey, CellAction, Release};
}

void HiddenUnitDisplay::BindListener(bool active) {
  if (active) listener = this;
  else if (listener == this) listener = nullptr;
}

}  // namespace yrtr::backend::features
