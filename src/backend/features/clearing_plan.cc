#include "backend/features/clearing_plan.h"

#include <string>

namespace yrtr::backend::features::clearing {
namespace {
std::string Lower(std::string_view text) {
  std::string s(text);
  for (char& c : s) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    if (c == '-' || c == '_') c = ' ';
  }
  return s;
}

bool Word(std::string_view s, std::string_view word) {
  for (auto p = s.find(word); p != s.npos; p = s.find(word, p + 1)) {
    const auto end = p + word.size();
    if ((p == 0 || s[p - 1] == ' ') && (end == s.size() || s[end] == ' '))
      return true;
  }
  return false;
}

bool Hazard(std::string_view s) {
  for (auto word : {"explosive", "explosives", "bomb", "dynamite", "napalm",
                    "fuel", "oil", "gasoline", "ammo", "ammunition", "mine",
                    "cryocoolant", "cryo", "volatile"})
    if (Word(s, word)) return true;
  if (Word(s, "barrel") || Word(s, "barrels"))
    return !Word(s, "water") && !Word(s, "steel");
  return false;
}

bool Reserved(std::string_view s, bool allow_wall = false) {
  return s.find("do not use") != s.npos || s.find("control panel") != s.npos ||
         Word(s, "marker") || Word(s, "spawn") || Word(s, "spawner") ||
         Word(s, "bridge") || Word(s, "tunnel") || Word(s, "staircase") ||
         (!allow_wall && Word(s, "wall")) || Word(s, "gate") || Word(s, "ore");
}

bool Residential(const Structure& t, std::string_view s) {
  if (!t.nominal || t.level >= 0) return false;
  if (s.starts_with("house ") || s.starts_with("hut ") ||
      s.starts_with("beach house ") || s.starts_with("bamboo hut ") ||
      s == "farm house" || s == "house" || s == "hut") return true;
  for (auto word : {"home", "residence", "residential", "cottage", "bungalow",
                    "apartment", "apartments", "villa", "dwelling", "cabin"})
    if (Word(s, word)) return true;
  return false;
}
}

bool WallType(std::string_view name, bool native_wall) {
  auto s = Lower(name);
  if (Hazard(s) || Reserved(s, true) || Word(s, "pipe") || Word(s, "pipeline") ||
      Word(s, "rock") || Word(s, "rocks") || Word(s, "tower") ||
      Word(s, "bunker") || Word(s, "post") || Word(s, "street")) return false;
  if (native_wall) return true;
  while (!s.empty() && s.back() == ' ') s.pop_back();
  for (auto suffix : {" corner", " north", " south", " east", " west", " ns",
                      " ew", " ne", " nw", " se", " sw", " segment", " section"}) {
    if (!s.ends_with(suffix)) continue;
    s.resize(s.size() - std::string_view(suffix).size());
    break;
  }
  for (auto noun : {"wall", "walls", "fence", "sandbag", "sandbags", "barbed wire"})
    if (s.ends_with(noun) && (s.size() == std::string_view(noun).size() ||
        s[s.size() - std::string_view(noun).size() - 1] == ' ')) return true;
  return false;
}

bool Scenery(Terrain t) {
  if (t.water || t.ore || t.vein) return false;
  const auto s = Lower(t.name);
  return !Hazard(s) && !Reserved(s) && !Word(s, "tiberium") && !Word(s, "veinhole");
}

bool Building(Structure t) {
  if (t.garrisonable || t.explosive || t.capturable || t.bridge || t.facility) return false;
  if (t.wall) return WallType(t.name, true);
  if (!t.insignificant) return false;
  if (t.nominal && !t.base && WallType(t.name, false)) return true;
  if (t.level >= 0 && t.level != 11) return false;
  const auto s = Lower(t.name);
  if (Hazard(s) || Reserved(s) || s.starts_with("house of ") ||
      Word(s, "military") || Word(s, "temple") || Word(s, "tech") ||
      Word(s, "bunker") || Word(s, "fortress")) return false;
  if (Residential(t, s)) return true;
  if (t.base) return false;
  if (Word(s, "lighthouse") || s == "light house" || s.ends_with(" light house"))
    return !Word(s, "pier");
  if (!t.selectable && t.level < 0) return true;
  if (s.find("merry go round") != s.npos || s.find("rusted drill") != s.npos)
    return true;
  for (auto word : {"container", "containers", "nanocontainer", "concrete",
                    "barrier", "roadblock", "blocks", "hedgehog", "pipes",
                    "pipe", "rods", "boards", "barrel", "box", "drum",
                    "storage", "silo", "water", "barrels", "crate", "crates",
                    "pallet", "pallets", "debris", "prop", "bench", "table",
                    "sign", "lightpost", "lamp", "pole", "billboard", "hydrant",
                    "booth", "tires", "fountain", "swing", "dumpster", "windmill"})
    if (Word(s, word)) return true;
  return false;
}

bool CivilianVehicle(Vehicle t) {
  if (!t.insignificant || t.cost != 0 || (t.level >= 0 && t.level != 11) ||
      !t.ground || t.armed || t.special || t.explosive) return false;
  const auto s = Lower(t.name);
  return !Hazard(s) && !Reserved(s) && !Word(s, "plane");
}

void Job::Start(TargetKey id, int frame, int hp, int64_t distance) {
  target = id;
  sent = progress = frame;
  health = hp;
  closest = distance;
  accepted = false;
}

void Job::Release(int frame, bool failed, RetryPolicy policy) {
  if (target && failed) {
    auto& due = retry[target];
    due = policy == RetryPolicy::Once && due ? -1 : frame + 450;
  }
  target = 0;
  accepted = false;
  next_scan = frame;
  if (policy == RetryPolicy::Repeat)
    std::erase_if(retry, [frame](const auto& item) { return frame >= item.second; });
}

bool Job::Stalled(int frame, int hp, int64_t distance) {
  if (distance < closest || hp < health) progress = frame;
  closest = std::min(closest, distance);
  health = hp;
  return frame - progress >= 300;
}

void Group::TakeOver(int event_id) {
  std::erase_if(units, [event_id](const auto& item) {
    return item.second.event_id == event_id;
  });
}
}
