#include "backend/features/air_ground.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <format>
#include <utility>

#include "backend/features/air_plan.h"
#include "backend/features/battlefield_pick.h"
#include "backend/features/hidden_click.h"
#include "backend/hook/memory_api.h"
#include "base/logging.h"
#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include "BulletTypeClass.h"
#include "InputManagerClass.h"
#include "MessageListClass.h"
#include "WarheadTypeClass.h"
#include "WeaponTypeClass.h"
__YRTR_END_THIRD_PARTY_HEADERS

namespace yrtr::backend::features::air_ground {
namespace {
using namespace yrpp;
using movement::Live;

// Numeric identities are scoped to the current scenario. Group membership
// lasts for just one dispatch. No cross-callback game pointers are retained.
struct Group {
  std::array<uint32_t, 127> ids{};
  int count = 0;
  bool Has(const ObjectClass* member) const {
    return member && std::find(ids.begin(), ids.begin() + count, member->UniqueID)
                         != ids.begin() + count;
  }
};

struct Evidence {
  WatchKey key;
  uint32_t type = 0, owner = 0, target_owner = 0;
  int start = 0, next_check = 0, slot = -1, attempts = 0, reported = 0, frame = 0;
  bool acquired = false, placed = false;
  char weapon[25] = {};
};
struct Tracking {
  std::array<Evidence, 128> items{};
  int count = 0, last_frame = -1;
  int confirmed = 0, missed = 0;
};

struct Session {
  uint32_t epoch = 0, player = 0;
  bool reveal = false, pending = false;
  int tail = 0, mixed = -1;
  Report report;
  Tracking tracking;
  Evidence pending_cell;
  Group group;
  PlanResult plan_notice = PlanResult::None;
  int plan_count = 0;
};
thread_local Session session;
#ifdef YRTR_INERT_HOOK_TEST
bool probing = false;
int probes = 0;
#endif

bool Ordinary(Action a) {
  return a == Action::None || a == Action::Move || a == Action::NoMove ||
         a == Action::Attack;
}

CellClass* ControlCell(const CellStruct* pos) {
  if (!session.epoch || !pos || !(GetAsyncKeyState(VK_CONTROL) & 0x8000) ||
      PlanningNodeClass::PlanningModeActive ||
      !Game::IsActive || Game::hWnd != GetForegroundWindow() ||
      MessageListClass::Instance->IsEdit) return nullptr;
  const auto* input = InputManagerClass::Instance.get();
  if (!input) return nullptr;
  auto* cell = movement::Lookup({pos->X, pos->Y});
  if (!cell) return nullptr;
  const bool modified = input->IsForceMoveKeyPressed() || input->IsForceSelectKeyPressed() ||
      ((GetAsyncKeyState(VK_MENU) | GetAsyncKeyState(VK_SHIFT)) & 0x8000);
  if (!Eligible({true, modified, battlefield::PlainMap(), hidden::ForceCell::current != nullptr,
                 session.reveal || (!cell->IsShrouded() && !cell->IsFogged()),
                 cell->LandType != LandType::Water || cell->ContainsBridge()}))
    return nullptr;
  const auto* player = HouseClass::CurrentPlayer.get();
  if (!player || !std::ranges::contains(Live(*HouseClass::Array), player) ||
      player->UniqueID != session.player || player->IsObserver() || player->Defeated)
    return nullptr;
  return cell;
}

struct Weapons {
  const decltype(Live(*WeaponTypeClass::Array)) weapons = Live(*WeaponTypeClass::Array);
  const decltype(Live(*BulletTypeClass::Array)) shots = Live(*BulletTypeClass::Array);
  const decltype(Live(*WarheadTypeClass::Array)) effects = Live(*WarheadTypeClass::Array);

  Slot Read(const TechnoClass& unit, int index, char* name = nullptr) const {
    if (index < 0 || index >= TechnoTypeClass::MaxWeapons) return {};
    const auto* mount = unit.GetWeapon(index);
    const auto* w = mount ? mount->WeaponType : nullptr;
    if (!w || !std::ranges::contains(weapons, w)) return {};
    // Bounded label copies for the local click report only. Names never
    // participate in eligibility or slot selection.
    if (name) std::memcpy(name, w->ID, sizeof(w->ID));
    if (w->NeverUse || w->Camera ||
        w->Damage <= 0 || w->Range <= 0 || !w->Projectile ||
        !std::ranges::contains(shots, w->Projectile) || !w->Warhead ||
        !std::ranges::contains(effects, w->Warhead)) return {};
    const auto& effect = *w->Warhead;
    if (effect.BombDisarm || effect.MakesDisguise || effect.MindControl ||
        effect.IsLocomotor || effect.Parasite || effect.IvanBomb || effect.Airstrike)
      return {};
    return {true, w->Projectile->AA, w->Projectile->AG};
  }
};

TechnoClass* FindUnit(const ObjectClass* object) {
  if (!object) return nullptr;
  const auto units = Live(*TechnoClass::Array);
  const auto it = std::ranges::find(units, object);
  return it == units.end() ? nullptr : *it;
}

void Summarize(const Evidence& w, const char* reason) {
  LOG_F(INFO, "AA ground result: unit={} target={} cell=({}, {}) start={} acquired={} "
              "fire_calls={} last_slot={} actual_weapon={} projectile={} reason={}",
        w.key.source, w.key.target, w.key.x, w.key.y, w.start, w.acquired,
        w.attempts, w.slot, w.weapon, w.placed, reason);
}

void Track(const Evidence& next) {
  auto& t = session.tracking;
  for (int i = 0; i < t.count; ++i) {
    if (t.items[i].key.source != next.key.source) continue;
    Summarize(t.items[i], t.items[i].placed ? "projectile" : "superseded");
    t.items[i] = next;
    return;
  }
  if (t.count == int(t.items.size())) {
    const auto oldest = std::ranges::min_element(t.items, {}, &Evidence::start);
    Summarize(*oldest, "capacity");
    *oldest = next;
    return;
  }
  t.items[t.count++] = next;
}

Evidence Start(const TechnoClass& unit, const CellClass& cell, const TechnoClass* target) {
  Evidence w;
  w.key = {unit.UniqueID, target ? target->UniqueID : 0,
           cell.MapCoords.X, cell.MapCoords.Y};
  w.type = unit.GetTechnoType()->UniqueID;
  w.owner = session.player;
  w.target_owner = target ? target->Owner->UniqueID : 0;
  w.start = Unsorted::CurrentFrame;
  return w;
}

// This runs inside the two read-only observers. The target argument can
// disappear during firing. Compare addresses against live lists before
// reading object IDs. Never call weapon selection, log or order from here.
void __fastcall Observe(TechnoClass* source, AbstractClass* target,
                        int slot, WeaponTypeClass* weapon, bool placed) {
#ifdef YRTR_INERT_HOOK_TEST
  if (probing) {
    if (reinterpret_cast<uintptr_t>(source) == 0x2222 &&
        reinterpret_cast<uintptr_t>(target) == 0x4444 && slot == 3 &&
        reinterpret_cast<uintptr_t>(weapon) == 0x5555)
      probes |= placed ? 2 : 1;
    return;
  }
#endif
  auto& t = session.tracking;
  if (!t.count || !source || !target || !source->Owner ||
      source->Owner != HouseClass::CurrentPlayer.get()) return;
  for (int i = 0; i < t.count; ++i) {
    auto& w = t.items[i];
    if (w.key.source != source->UniqueID || w.placed ||
        source->Owner->UniqueID != w.owner) continue;
    uint32_t object = 0;
    if (w.key.target) {
      const auto units = Live(*TechnoClass::Array);
      const auto it = std::ranges::find(units, target);
      if (it == units.end() || !(*it)->Owner ||
          !std::ranges::contains(Live(*HouseClass::Array), (*it)->Owner) ||
          (*it)->Owner->UniqueID != w.target_owner)
        return;
      object = (*it)->UniqueID;
    } else {
      const auto* map = MapClass::Instance.get();
      const int index = movement::Cell{w.key.x, w.key.y}.Key();
      if (!map || !map->Cells.IsInitialized || !map->Cells.Items || index < 0 ||
          index >= map->Cells.Capacity || map->Cells.Items[index] != target) return;
    }
    if (!w.key.Matches(source->UniqueID, object, w.key.x, w.key.y)) return;
    if (!placed) ++w.attempts;
    w.placed = placed;
    w.frame = Unsorted::CurrentFrame;
    w.slot = slot;
    w.weapon[0] = 0;
    if (weapon && std::ranges::contains(Live(*WeaponTypeClass::Array), weapon))
      std::memcpy(w.weapon, weapon->ID, sizeof(weapon->ID));
    return;
  }
}

// TechnoClass::Fire uses EBP for the two original arguments even after
// aligning ESP. ESI is the shooter. The first site follows GetWeapon.
// Preserve the registers, replay the TEST for the native null branch,
// and restore the weapon local. No weapon or projectile is substituted.
__declspec(naked) void WeaponObserver() {
  static constexpr auto resume = hook::GetJumpBack(hook::kHpAirWeapon);
  __asm {
    pushad
    push 0
    push dword ptr [eax]
    push dword ptr [ebp+0Ch]
    mov edx, [ebp+8]
    mov ecx, esi
    call Observe
    popad
    mov ebx, [eax]
    test ebx, ebx
    mov [esp+40h], ebx
#ifdef YRTR_INERT_HOOK_TEST
    ret
#else
    jmp [resume]
#endif
  }
}

// The second site is reached on the successful projectile placement path,
// before even an invisible shot can disappear. EBX holds the new bullet.
// Preserve EFLAGS too because the original MOV does not set them.
__declspec(naked) void ProjectileObserver() {
  static constexpr auto resume = hook::GetJumpBack(hook::kHpAirProjectile);
  __asm {
    pushfd
    pushad
    push 1
    push dword ptr [esp+68h]
    push dword ptr [ebp+0Ch]
    mov edx, [ebp+8]
    mov ecx, esi
    call Observe
    popad
    popfd
    mov edx, [ebx+0ACh]
#ifdef YRTR_INERT_HOOK_TEST
    ret
#else
    jmp [resume]
#endif
  }
}

void Poll() {
  auto& t = session.tracking;
  if (!t.count) return;
  const int frame = Unsorted::CurrentFrame;
  if (frame == t.last_frame) return;
  t.last_frame = frame;
  const auto units = Live(*TechnoClass::Array);
  const auto resolve = [&](uint32_t id, uint32_t owner) -> TechnoClass* {
    for (auto* u : units) {
      if (!u || u->UniqueID != id) continue;
      return u->IsAlive && !u->InLimbo && u->Health > 0 && u->Owner &&
             std::ranges::contains(Live(*HouseClass::Array), u->Owner) &&
             u->Owner->UniqueID == owner ? u : nullptr;
    }
    return nullptr;
  };
  for (int i = 0; i < t.count;) {
    auto& w = t.items[i];
    if (w.attempts != w.reported || w.placed) {
      LOG_F(INFO, "AA ground fire: unit={} target={} frame={} actual_slot={} "
                  "actual_weapon={} calls={} projectile={}", w.key.source, w.key.target,
            w.frame, w.slot, w.weapon, w.attempts, w.placed);
      w.reported = w.attempts;
    }
    const char* end = w.placed ? "projectile" : nullptr;
    if (!end && (frame < w.start || frame - w.start >= 240)) end = "timeout";
    if (!end && frame - w.start < w.next_check) {
      ++i;
      continue;
    }
    if (!end) {
      w.next_check = frame - w.start + 5;
      const auto* u = resolve(w.key.source, w.owner);
      auto* enemy = w.key.target ? resolve(w.key.target, w.target_owner) : nullptr;
      AbstractClass* target = enemy;
      if (!w.key.target) target = movement::Lookup({w.key.x, w.key.y});
      const auto* type = u ? u->GetTechnoType() : nullptr;
      if (!u || !u->IsOnMap || u->Owner != HouseClass::CurrentPlayer.get() ||
          !type || !std::ranges::contains(Live(*TechnoTypeClass::Array), type) ||
          type->UniqueID != w.type)
        end = "source-lost";
      else if (!target) end = "target-lost";
      else if (!w.acquired && u->Target == target && (!enemy || enemy->IsOnMap)) {
        w.acquired = true;
        const int index = u->SelectWeapon(target);
        char name[25] = {};
        const auto selected = Weapons{}.Read(*u, index, name);
        const int error = selected.damaging ? int(u->GetFireError(target, index, false)) : -1;
        LOG_F(INFO, "AA ground acquired: unit={} target={} frame={} query_slot={} "
                    "query_weapon={} damaging={} fire_error={}",
              w.key.source, w.key.target, frame, index, name, selected.damaging, error);
      }
    }
    if (!end) { ++i; continue; }
    Summarize(w, end);
    if (w.placed) ++t.confirmed;
    else ++t.missed;
    w = t.items[--t.count];
  }
}

bool Trial(const ObjectClass* member, CellClass* cell, bool click, bool changed,
           bool* own = nullptr) {
  if (!member) return false;
  const auto units = Live(*TechnoClass::Array);
  const auto it = std::ranges::find(units, member);
  if (it == units.end()) return false;
  const auto* u = *it;
  if (!u->IsSelected || !u->IsAlive || !u->IsOnMap || u->InLimbo || u->Health <= 0 ||
      u->Transporter || u->IsSinking || u->IsCrashing || u->BeingWarpedOut ||
      u->WarpingOut || u->Owner != HouseClass::CurrentPlayer.get()) return false;
  if (own) *own = true;
  const auto* type = u->GetTechnoType();
  if (!type || !std::ranges::contains(Live(*TechnoTypeClass::Array), type)) return false;

  Weapons weapons;
  Arsenal kit;
  const int count = std::clamp(type->WeaponCount, 2, int(TechnoTypeClass::MaxWeapons));
  char aa[25] = {}, chosen[25] = {};
  for (int i = 0; i < count && !kit.air; ++i)
    kit.Add(weapons.Read(*u, i, click ? aa : nullptr));
  if (!kit.air) return false;

  // A standard cell order carries no weapon index. Query the engine's
  // current choice, including elite/alternate slots, without forcing it.
  const int index = u->SelectWeapon(cell);
  const Slot selected = weapons.Read(*u, index, click ? chosen : nullptr);
  if (!kit.Trial(type->LandTargeting == LandTargetingType::Land_Not_OK, selected))
    return false;
  if (click) {
    // Only ask the native read-only fire check about a valid live slot.
    // Its result is diagnostic: a rejected order must never become a Move.
    const auto error = selected.damaging ? u->GetFireErrorWithoutRange(cell, index)
                                         : FireError::NONE;
    session.report.Begin(cell->MapCoords.X, cell->MapCoords.Y, index, changed,
                         !selected.damaging, static_cast<int>(error));
    static_assert(sizeof(type->ID) == 24 && sizeof(WeaponTypeClass::ID) == 24);
    std::memcpy(session.report.unit, type->ID, sizeof(type->ID));
    std::memcpy(session.report.chosen, chosen, sizeof(chosen));
    std::memcpy(session.report.anti_air, aa, sizeof(aa));
    session.tail = EventClass::OutList.get().Tail;
    session.pending_cell = Start(*u, *cell, nullptr);
    LOG_F(INFO, "AA ground order: unit={} type={} target=0 cell=({}, {}) "
                "query_slot={} query_weapon={} aa_weapon={} damaging={}", u->UniqueID,
          session.report.unit, cell->MapCoords.X, cell->MapCoords.Y,
          index, chosen, aa, selected.damaging);
    session.pending = true;
  }
  return true;
}

bool HasTrial(CellClass* cell) {
  return std::ranges::any_of(Live(ObjectClass::CurrentObjects.get()),
      [cell](const auto* u) { return Trial(u, cell, false, false); });
}

// Resolve either the actual object under the cursor or an exact-cell
// tunnel vehicle. No radius search and no transport borrowed from the player.
bool EnemyTarget(TechnoClass* u, CellClass* cell, bool direct) {
  if (!u || !u->IsAlive || u->InLimbo || u->Health <= 0 || u->Transporter ||
      u->IsSinking || u->IsCrashing || u->BeingWarpedOut || u->WarpingOut) return false;
  const auto pos = CellClass::Coord2Cell(u->Location);
  const bool same = pos.X == cell->MapCoords.X && pos.Y == cell->MapCoords.Y;
  if (!direct && !same) return false;
  const auto kind = u->WhatAmI();
  if (kind != AbstractType::Unit && kind != AbstractType::Infantry &&
      kind != AbstractType::Aircraft) return false;
  const auto* player = HouseClass::CurrentPlayer.get();
  const auto* h = u->Owner;
  if (!h || !std::ranges::contains(Live(*HouseClass::Array), h)) return false;
  const bool enemy = h != player && !h->Defeated && !h->IsNeutral() &&
                     !h->IsObserver() && !player->IsAlliedWith(h);
  const auto* type = u->GetTechnoType();
  if (!type || !std::ranges::contains(Live(*TechnoTypeClass::Array), type)) return false;
  const bool underground = u->InWhichLayer() == Layer::Underground;
  const bool tunnel = kind == AbstractType::Unit &&
      (underground || type->IsSubterranean ||
       type->MovementZone == MovementZone::Subterrannean);
  return Candidate(enemy, direct, same, tunnel, u->IsOnMap, underground, u->IsInAir());
}

void PlanClick(CellClass* cell, ObjectClass* hit) {
  auto* target = FindUnit(hit);
  if (hit) {
    if (!EnemyTarget(target, cell, true)) return;
  } else {
    for (auto* u : Live(*TechnoClass::Array)) {
      if (EnemyTarget(u, cell, false)) { target = u; break; }
    }
    if (!target) return;
  }
  const auto& list = ObjectClass::CurrentObjects.get();
  const auto selection = Live(list);
  if (std::ssize(selection) != list.Count) return;
  std::array<TechnoClass*, 127> shooters;
  int n = 0;
  for (auto* member : selection) {
    if (!Trial(member, cell, false, false)) continue;
    if (n == int(shooters.size())) {
      session.plan_notice = PlanResult::Full;
      return;
    }
    shooters[n++] = static_cast<TechnoClass*>(member);
  }
  if (!n) return;
  auto& group = session.group;
  const auto result = SubmitPlan(HouseClass::CurrentPlayer.get(), target,
                                 std::span(shooters.data(), n));
  session.plan_notice = result;
  session.plan_count = n;
  LOG_F(INFO, "AA ground Z: cell=({}, {}) hit={} target={} type={} underground={} "
              "shooters={} submitted={} result={}", cell->MapCoords.X, cell->MapCoords.Y,
        hit != nullptr, target->UniqueID, target->GetTechnoType()->ID,
        target->InWhichLayer() == Layer::Underground, n,
        result == PlanResult::Submitted, int(result));
  // A failed plan must not turn into a second, ordinary command that
  // interrupts a previous waypoint path.
  group.count = n;
  for (int i = 0; i < n; ++i) group.ids[i] = shooters[i]->UniqueID;
  if (result != PlanResult::Submitted) return;
  for (int i = 0; i < n; ++i) {
    auto* u = shooters[i];
    Track(Start(*u, *cell, target));
    const int index = u->SelectWeapon(target);
    char name[25] = {};
    const auto selected = Weapons{}.Read(*u, index, name);
    LOG_F(INFO, "AA ground order: unit={} type={} target={} query_slot={} "
                "query_weapon={} damaging={} aa={} ag={}", u->UniqueID,
          u->GetTechnoType()->ID, target->UniqueID, index, name,
          selected.damaging, selected.air, selected.ground);
  }
}

Action __fastcall ObjectCursor(Action original, const CellStruct* pos, ObjectClass* hit) {
#ifdef YRTR_INERT_HOOK_TEST
  if (probing) return reinterpret_cast<uintptr_t>(hit) == 0x4444 &&
      reinterpret_cast<uintptr_t>(pos) == 0x1111 ? original : Action::None;
#endif
  if (original == Action::Attack || (!Ordinary(original) && original != Action::Select))
    return original;
  auto* cell = ControlCell(pos);
  return cell && EnemyTarget(FindUnit(hit), cell, true) && HasTrial(cell)
          ? Action::Attack : original;
}

// ESI contains the object here. The first original argument at ESP+24h
// still holds the cell pointer. Thiscall cleans up all three arguments.
__declspec(naked) void ObjectCursorTail() {
  __asm {
    push esi
    mov edx, [esp+28h]
    mov ecx, eax
    call ObjectCursor
    pop edi
    pop esi
    pop ebp
    pop ebx
    add esp, 10h
    ret 0Ch
  }
}

bool __fastcall ObjectMember(ObjectClass* source, int index, ObjectClass* hit,
                             const CellStruct* pos, Action group, Action action) {
#ifdef YRTR_INERT_HOOK_TEST
  if (probing) return reinterpret_cast<uintptr_t>(source) == 0x2222 &&
      reinterpret_cast<uintptr_t>(hit) == 0x4444 && index == 7 &&
      pos->X == 12 && pos->Y == 34 && group == Action::Attack && action == Action::Move;
#endif
  if (!index) {
    session.group.count = 0;
    if (group == Action::Attack && hit) {
      if (auto* cell = ControlCell(pos)) PlanClick(cell, hit);
    }
  }
  if (!session.group.count || !source) return false;
  if (session.group.Has(source)) return true;
  auto* member = action == Action::Move ? FindUnit(source) : nullptr;
  return member && member->Owner == HouseClass::CurrentPlayer.get();
}

// At entry the original thiscall has three arguments. With its return
// address and those arguments, cell and group are at ESP+38h/+3Ch.
// Keep the original ECX and EDX vtable for an exact tail call on pass.
// Suppress duplicate orders for planned shooters only (ret 0Ch).
__declspec(naked) void ObjectDispatch() {
  __asm {
    push edx
    push ecx
    push dword ptr [esp+0Ch]
    push dword ptr [esp+48h]
    lea eax, [esp+48h]
    push eax
    push ebp
    mov edx, esi
    call ObjectMember
    pop ecx
    pop edx
    test al, al
    jnz consumed
    jmp dword ptr [edx+144h]
  consumed:
    ret 0Ch
  }
}

// At the ground branch epilogue EAX is the native (or proxy) action and
// ESI still holds the cell. Object actions return via a separate epilogue.
// Replay the four saved registers, 16 bytes of locals and thiscall ret 0Ch.
Action __fastcall Cursor(Action original, const CellStruct* pos) {
#ifdef YRTR_INERT_HOOK_TEST
  if (probing) return reinterpret_cast<uintptr_t>(pos) == 0x1111 ? original : Action::None;
#endif
  if (original == Action::Attack || !Ordinary(original)) return original;
  auto* cell = ControlCell(pos);
  return cell && HasTrial(cell) ? Action::Attack : original;
}

__declspec(naked) void CursorTail() {
  __asm {
    mov ecx, eax
    mov edx, esi
    call Cursor
    pop edi
    pop esi
    pop ebp
    pop ebx
    add esp, 10h
    ret 0Ch
  }
}

Action __fastcall Member(ObjectClass* source, const CellStruct* pos,
                         bool ignore, Action group, int member_index) {
#ifdef YRTR_INERT_HOOK_TEST
  if (probing) return reinterpret_cast<uintptr_t>(source) == 0x2222 &&
      reinterpret_cast<uintptr_t>(pos) == 0x3333 && ignore && member_index == 7
          ? group : Action::None;
#endif
  session.pending = false;
  if (!member_index) {
    session.mixed = -1;
    session.group.count = 0;
  }
  // In this loop both checkFog and ignoreForce were pushed from EBX.
  const auto original = source->MouseOverCell(pos, ignore, ignore);
  if (ignore || group != Action::Attack) return original;
  auto* cell = ControlCell(pos);
  if (!member_index && cell && HasTrial(cell)) PlanClick(cell, nullptr);
  if (session.group.count) {
    if (session.group.Has(source)) return Action::None;
    auto* member = original == Action::Move ? FindUnit(source) : nullptr;
    if (member && member->Owner == HouseClass::CurrentPlayer.get()) return Action::None;
    return original;
  }
  if (!cell || !Ordinary(original)) return original;
  bool own = false;
  const bool trial = Trial(source, cell, true, original != Action::Attack, &own);
  const bool move = original == Action::Move;
  // The UI loop starts ESI at zero. Check the whole selection at most once
  // per click for unarmed members. Recheck each actual shooter individually.
  if (trial) session.mixed = 1;
  if (own && move && session.mixed < 0) session.mixed = HasTrial(cell);
  switch (Resolve(trial, move, own && session.mixed == 1)) {
    case Route::Attack: return Action::Attack;
    case Route::Ignore: return Action::None;
    default: return original;
  }
}

// The original member call pushes EBX and EDX then invokes slot +70h.
// ECX=source, EDX=cell. IgnoreForce is already on the stack. The native
// group action at ESP+2Ch precedes four pushes and this wrapper's return.
// ESI is the native member index. Push it before copying the two existing
// arguments. fastcall pops the three copies, ret 4 pops ignoreForce.
__declspec(naked) void MemberQuery() {
  __asm {
    push esi
    push dword ptr [esp+44h]
    push dword ptr [esp+0Ch]
    call Member
    ret 4
  }
}

// Native +140h still runs exactly once. AL and the outgoing ring tail
// indicate local handling only. Replay the loop's current selection count.
int __fastcall Receipt(bool handled) {
#ifdef YRTR_INERT_HOOK_TEST
  if (probing) return handled ? 37 : 0;
#endif
  if (session.pending) {
    session.pending = false;
    const bool queued = EventClass::OutList.get().Tail != session.tail;
    session.report.Finish(handled, queued);
    if (queued) Track(session.pending_cell);
  }
  return ObjectClass::CurrentObjects.get().Count;
}

__declspec(naked) void MemberReceipt() {
  __asm {
    movzx ecx, al
    jmp Receipt
  }
}
}  // namespace

#ifdef YRTR_INERT_HOOK_TEST
// Exercise the actual adapters under MSVC x86 with the same stack layout
// as the two callers. Inert values above substitute for game-only objects.
__declspec(naked) static void SimulateCursor() {
  __asm {
    sub esp, 10h
    push ebx
    push ebp
    push esi
    push edi
    mov esi, 1111h
    mov eax, 2
    jmp CursorTail
  }
}

__declspec(naked) static void SimulateObjectCursor() {
  __asm {
    sub esp, 10h
    push ebx
    push ebp
    push esi
    push edi
    mov esi, 4444h
    mov eax, 5
    jmp ObjectCursorTail
  }
}

__declspec(naked) static int SimulateObject() {
  __asm {
    push ebp
    push esi
    mov esi, 7
    mov ebp, 4444h
    push 5
    push 0022000Ch
    sub esp, 28h
    push 0
    push ebp
    push 1
    mov ecx, 2222h
    call ObjectDispatch
    movzx eax, al
    add esp, 30h
    pop esi
    pop ebp
    ret
  }
}

__declspec(naked) static int SimulateObservers() {
  __asm {
    push esi
    push ebp
    push ebx
    sub esp, 0C0h
    mov esi, 2222h
    mov ebp, esp
    mov dword ptr [ebp+8], 4444h
    mov dword ptr [ebp+0Ch], 3
    mov dword ptr [ebp+10h], 5555h
    lea eax, [ebp+10h]
    call WeaponObserver
    jz failed
    cmp ebx, 5555h
    jne failed
    cmp dword ptr [esp+3Ch], ebx
    jne failed
    mov ebx, esp
    mov dword ptr [ebx+0ACh], 6666h
    stc
    call ProjectileObserver
    jnc failed
    cmp edx, 6666h
    jne failed
    mov eax, 1
    jmp done
  failed:
    xor eax, eax
  done:
    add esp, 0C0h
    pop ebx
    pop ebp
    pop esi
    ret
  }
}

bool VerifyInputAdapters() {
  int saved = 0, after_cursor = 0, after_member = 0;
  int cursor = 0, action = 0, count = 0;
  probing = true;
  probes = 0;
  int object_cursor = 0, after_object = 0;
  const bool passed = SimulateObject() == 1 && SimulateObservers() == 1 && probes == 3;
  __asm {
    mov saved, esp
    push 0
    push 4444h
    push 1111h
    call SimulateObjectCursor
    mov after_object, esp
    mov esp, saved
    mov object_cursor, eax
    push 0
    push 0
    push 0
    call SimulateCursor
    mov after_cursor, esp
    mov esp, saved
    mov cursor, eax
    push 5
    sub esp, 38h
    push 1
    mov esi, 7
    mov ecx, 2222h
    mov edx, 3333h
    call MemberQuery
    add esp, 3Ch
    mov after_member, esp
    mov esp, saved
    mov action, eax
    mov eax, 0FFFFFF01h
    call MemberReceipt
    mov count, eax
  }
  probing = false;
  return passed && saved == after_object && object_cursor == 5 &&
         saved == after_cursor && saved == after_member &&
         cursor == 2 && action == 5 && count == 37;
}
#endif

void Report::Begin(int cx, int cy, int index, bool changed, bool empty, int reason) {
  ++tried;
  converted += changed;
  placeholder += empty;
  restricted += !empty && (reason == static_cast<int>(yrpp::FireError::ILLEGAL) ||
                             reason == static_cast<int>(yrpp::FireError::CANT));
  x = cx;
  y = cy;
  slot = index;
  error = reason;
}

void Report::Finish(bool handled, bool posted) {
  accepted += handled;
  queued += posted;
}

std::wstring Report::Text() const {
  if (!tried) return {};
  auto text = std::format(L"防空对地试射  ·  指令入队 {}/{}", queued, tried);
  if (placeholder) text += std::format(L"  ·  {} 个未选到伤害武器", placeholder);
  if (restricted) text += std::format(L"  ·  {} 个开火受限", restricted);
  return text;
}

void GroundFire::Sync(uint32_t epoch, uint32_t player, bool reveal) {
  if (!enabled_) return;
  if (session.epoch != epoch || session.player != player)
    session = Session{epoch, player};
  session.reveal = reveal;
  if (epoch && player) Poll();
}

std::wstring GroundFire::TakeNotice() {
  if (!enabled_) return {};
  const auto plan = std::exchange(session.plan_notice, PlanResult::None);
  if (plan == PlanResult::Submitted)
    return std::format(L"防空试射  ·  Z 攻击已提交 {} 个  ·  等待开火", session.plan_count);
  if (plan == PlanResult::Busy) return L"保留已有路径  ·  未提交 Z 攻击";
  if (plan == PlanResult::Full) return L"队列空间不足  ·  未提交 Z 攻击";
  if (plan == PlanResult::Invalid) return L"目标或选区已变化  ·  未提交 Z 攻击";
  if (!session.report.tried) {
    auto& t = session.tracking;
    if (t.confirmed) return std::format(L"防空试射  ·  已观察到 {} 个单位发射弹体",
                                        std::exchange(t.confirmed, 0));
    if (t.missed) return std::format(L"防空试射  ·  {} 个单位未观察到弹体",
                                     std::exchange(t.missed, 0));
    return {};
  }
  const auto r = std::exchange(session.report, Report{});
  LOG_F(INFO, "AA ground trial: cell=({}, {}) units={} converted={} handled={} queued={} "
              "no_payload={} restricted={} last_slot={} last_fire_error={} "
              "last_type={} selected_weapon={} aa_weapon={}",
        r.x, r.y, r.tried, r.converted, r.accepted, r.queued,
        r.placeholder, r.restricted, r.slot, r.error, r.unit, r.chosen, r.anti_air);
  return r.Text();
}

GroundFire::~GroundFire() {
  SetEnabled(false);
}

bool GroundFire::SetEnabled(bool enabled) {
  if (enabled_ == enabled) return enabled_;
  struct Binding { hook::HookPoint point; void* proc; bool call; };
  // Install the observer before the member query, expose the cursor last.
  const Binding sites[] = {
      {hook::kHpAirWeapon, WeaponObserver, false},
      {hook::kHpAirProjectile, ProjectileObserver, false},
      {hook::kHpAirGroundReceipt, MemberReceipt, true},
      {hook::kHpAirObjectClick, ObjectDispatch, true},
      {hook::kHpAirObjectCursor, ObjectCursorTail, false},
      {hook::kHpAirGroundMember, MemberQuery, true},
      {hook::kHpAirGroundCursor, CursorTail, false}};
  auto change = [&](const Binding& b, bool install) {
    if (!install) return memory_.RestoreHook(b.point);
    return b.call ? memory_.HookCall(b.point, b.proc) : memory_.HookJump(b.point, b.proc);
  };
  for (size_t i = 0; i < std::size(sites); ++i) {
    const auto& b = sites[enabled ? i : std::size(sites)-1-i];
    if (change(b, enabled)) continue;
    LOG_F(WARNING, "AA ground input unavailable at {:08X}", b.point.address);
    while (i) {
      --i;
      change(sites[enabled ? i : std::size(sites)-1-i], !enabled);
    }
    return enabled_;
  }
  session = {};
  enabled_ = enabled;
  return enabled_;
}

}  // namespace yrtr::backend::features::air_ground
