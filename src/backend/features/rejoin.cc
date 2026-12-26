#include "backend/features/rejoin.h"

#include "backend/features/native_move.h"
#include "backend/features/unit_activity.h"
#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include "DisplayClass.h"
#include "InfantryClass.h"
#include "UnitClass.h"
__YRTR_END_THIRD_PARTY_HEADERS

namespace yrtr::backend::features {
namespace {
using movement::Cell;
using movement::Live;
using movement::Lookup;
using yrpp::EventType;
using yrpp::FootClass;
using yrpp::HouseClass;
using yrpp::TechnoClass;

bool Number(int n) { return n >= 0 && n < 10; }

bool Alive(const TechnoClass* u, const HouseClass* player) {
  return u && u->Owner == player && u->IsAlive && u->Health > 0 &&
         !u->IsSinking && !u->IsCrashing;
}

bool Ground(const TechnoClass& u) {
  return u.IsOnMap && !u.InLimbo && !u.InAir && !u.Transporter &&
         !u.BeingWarpedOut && !u.WarpingOut && !u.IsFallingDown &&
         (u.AbstractFlags & yrpp::AbstractFlags::Foot) != yrpp::AbstractFlags::None;
}

Cell Position(const TechnoClass& u) {
  const auto p = yrpp::CellClass::Coord2Cell(u.Location);
  return {p.X, p.Y};
}

rejoin::Receipt ReadOrder(int slot, int id) {
  const auto& out = yrpp::EventClass::OutList.get();
  if (slot < 0 || slot >= std::ssize(out.List)) return {};
  const auto& e = out.List[slot];
  if (e.Type != EventType::MEGAMISSION || e.Data.MegaMission.Whom.m_ID != id) return {};
  const auto& m = e.Data.MegaMission;
  return {slot, out.Timings[slot], m.Mission, m.Target.m_ID, m.Destination.m_ID};
}

template <size_t N>
bool HasOrder(const yrpp::EventList<N>& q, int house, int event_id) {
  if (q.Head < 0 || q.Head >= int(N) || q.Count < 0 || q.Count >= int(N)) return true;
  for (int i = 0; i < q.Count; ++i) {
    const auto& e = q.List[(q.Head + i) % N];
    if (e.HouseIndex != house || e.IsExecuted) continue;
    switch (e.Type) {
      case EventType::MEGAMISSION:
        if (e.Data.MegaMission.Whom.m_ID == event_id) return true;
        break;
      case EventType::MEGAMISSION_F:
        if (e.Data.MegaMission_F.Whom.m_ID == event_id) return true;
        break;
      case EventType::IDLE: case EventType::DEPLOY: case EventType::DETONATE:
      case EventType::SCATTER:
        if (e.Data.Target.Whom.m_ID == event_id) return true;
        break;
      default: break;
    }
  }
  return false;
}

bool Ready(const FootClass& u) {
  if (!Ground(u) || u.IsSelected || u.Deactivated || u.IsImmobilized ||
      u.IsDeploying || u.CurrentMission == yrpp::Mission::Stop ||
      u.QueuedMission != yrpp::Mission::None || !activity::Idle(u)) return false;
  if (u.WhatAmI() == yrpp::AbstractType::Unit) {
    const auto& car = static_cast<const yrpp::UnitClass&>(u);
    return !car.Deployed && !car.Deploying && !car.Undeploying && !car.Unloading &&
           !car.IsHarvesting;
  }
  const auto& soldier = static_cast<const yrpp::InfantryClass&>(u);
  return !soldier.ShouldDeploy && !soldier.IsDeployed();
}

using LiveUnits = std::unordered_map<uint32_t, TechnoClass*>;

std::optional<Cell> Rendezvous(FootClass& u, std::span<const uint32_t> ids,
                               const LiveUnits& units) {
  std::vector<Cell> mates;
  for (const auto id : ids) {
    const auto* other = units.at(id);
    if (!Ground(*other) || !u.IsInSameZoneAsCoords(other->GetCoords())) continue;
    const auto pos = Position(*other);
    if (pos.Valid()) mates.push_back(pos);
  }
  return rejoin::Anchor(Position(u), mates);
}

}

void Rejoin::Reset() {
  pending_.clear();
  for (auto& roster : groups_) roster.clear();
  owner_ = 0;
}

bool Rejoin::Issued(uint32_t id, int slot) const {
  const auto it = pending_.find(id);
  return it != pending_.end() &&
         it->second.ours.Matches(ReadOrder(slot, it->second.event_id));
}

void Rejoin::Remember(FootClass* unit, HouseClass* player, int frame) {
  if (!player || player != HouseClass::CurrentPlayer.get() || !Alive(unit, player)) return;
  if (owner_ != player->UniqueID) Reset();
  owner_ = player->UniqueID;
  const auto id = unit->UniqueID;
  int group = unit->Group;
  if (group == -1 && pending_.contains(id)) group = pending_.at(id).group;
  if (!Number(group)) return;
  const auto* type = unit->GetTechnoType();
  const int event_id = yrpp::TargetClass(unit).m_ID;
  if (!type || !event_id) return;
  auto& roster = groups_[group];
  if (roster.empty()) {
    for (const auto* mate : Live(*TechnoClass::Array))
      if (Alive(mate, player) && mate->Group == group) roster.insert(mate->UniqueID);
    if (roster.size() < 2) {
      roster.clear();
      return;
    }
  }
  if (!roster.contains(id)) return;
  const int tail = yrpp::EventClass::OutList->Tail;
  if (tail < 0 || tail >= 128) return;
  pending_[id] = {group, event_id, frame, frame + 1, type->UniqueID,
                  ReadOrder((tail + 127) & 127, event_id)};
}

void Rejoin::Update(HouseClass* player, int frame, const std::unordered_map<int, int>& orders,
                    std::unordered_map<int, int>& reserved,
                    const std::function<bool(Cell)>& danger) {
  if (pending_.empty()) return;
  const auto& out = yrpp::EventClass::OutList.get();
  if (!player || player != HouseClass::CurrentPlayer.get() || player->UniqueID != owner_ ||
      out.Count < 0 || out.Count >= 128 || out.Tail < 0 || out.Tail >= 128) {
    Reset();
    return;
  }
  LiveUnits live;
  std::array<std::vector<uint32_t>, 10> current;
  for (auto* u : Live(*TechnoClass::Array)) {
    if (!Alive(u, player)) continue;
    live.emplace(u->UniqueID, u);
    if (Number(u->Group) && !groups_[u->Group].empty())
      current[u->Group].push_back(u->UniqueID);
  }
  const auto number = [&](uint32_t id) -> std::optional<int> {
    const auto it = live.find(id);
    if (it == live.end()) return {};
    return it->second->Group;
  };
  std::array<bool, 10> valid{};
  for (int g = 0; g < 10; ++g) {
    if (groups_[g].empty()) continue;
    valid[g] = rejoin::SameGroup(g, groups_[g], current[g], number,
        [&](uint32_t id) { return Contains(id); });
  }
  const auto types = Live(*yrpp::TechnoTypeClass::Array);
  const auto plans = Live(*yrpp::PlanningTokenClass::Array);
  std::array<bool, 10> retained{};
  FootClass* next = nullptr;
  int due = 0;
  std::erase_if(pending_, [&](const auto& item) {
    const auto& [id, job] = item;
    const auto it = live.find(id);
    if (!valid[job.group] || it == live.end()) return true;
    auto* obj = it->second;
    if (obj->WhatAmI() != yrpp::AbstractType::Unit &&
        obj->WhatAmI() != yrpp::AbstractType::Infantry) return true;
    auto* u = static_cast<FootClass*>(obj);
    const auto* type = u->GetTechnoType();
    if (!type || !std::ranges::contains(types, type)) return true;
    std::optional<rejoin::Receipt> order;
    if (auto input = orders.find(job.event_id); input != orders.end())
      order = ReadOrder(input->second, job.event_id);
    const auto* token = u->PlanningToken;
    if (!job.Belongs(frame, u->Group, type->UniqueID, order) ||
        (token && (!std::ranges::contains(plans, token) || token->OwnerUnit != u ||
                   token->PlanningNodes.Count))) {
      if (u->Group != job.group) groups_[job.group].erase(id);
      return true;
    }
    retained[job.group] = true;
    if (frame >= job.next && rejoin::Repaired(u->Health, type->Strength) && Ready(*u) &&
        (!next || job.next < due || (job.next == due && id < next->UniqueID))) {
      next = u;
      due = job.next;
    }
    return false;
  });
  for (int g = 0; g < 10; ++g)
    if (!retained[g]) groups_[g].clear();
  if (!next) return;
  const auto* display = yrpp::DisplayClass::Instance.get();
  if (!display || display->PlanningMode || display->DraggingRectangle) return;
  const auto id = next->UniqueID;
  auto& job = pending_.at(id);
  job.next = frame + 30;
  if (HasOrder(out, player->ArrayIndex, job.event_id) ||
      HasOrder(yrpp::EventClass::DoList.get(), player->ArrayIndex, job.event_id)) return;
  const Cell start = Position(*next);
  auto* origin = Lookup(start);
  if (!origin || origin->RadLevel > 0 || danger(start)) return;
  const auto anchor = Rendezvous(*next, current[job.group], live);
  if (!anchor) return;
  const auto finish = [&] {
    const int index = job.group;
    pending_.erase(id);
    if (std::ranges::none_of(pending_, [index](const auto& entry) {
          return entry.second.group == index;
        })) groups_[index].clear();
  };
  if (rejoin::Arrived(start, *anchor)) {
    next->Group = job.group;
    finish();
    return;
  }
  if (!job.Progress(start)) {
    groups_[job.group].erase(id);
    finish();
    return;
  }
  const auto& type = *next->GetTechnoType();
  const auto passable = [&](Cell p) {
    auto* c = Lookup(p);
    return c && !reserved.contains(p.Key()) && !c->IsShrouded() && c->RadLevel <= 0 &&
           !c->ContainsBridge() && !c->ContainsBridgeEx() && !c->Tile_Is_Cliff() &&
           !c->Tile_Is_DestroyableCliff() && !c->GetBuilding() && !c->GetTerrain(false) &&
           !c->GetUnit(false) && !c->GetInfantry(false) && !danger(p) &&
           c->IsClearToMove(type.SpeedType, false, false, -1, type.MovementZone, -1, false) &&
           next->IsInSameZoneAsCoords(c->GetCoords());
  };
  const auto goal = rejoin::NextLeg(start, *anchor, passable);
  const int slot = out.Tail;
  if (!goal || !passable(*goal) || !movement::PostMove(next, player, *goal)) return;
  job.ours = ReadOrder(slot, job.event_id);
  ++job.attempts;
  job.next = frame + 10;
  reserved[goal->Key()] = frame;
}

}
