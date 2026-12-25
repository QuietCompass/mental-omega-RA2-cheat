#pragma once

#include <array>
#include <cstdint>

namespace yrtr::backend::features::proxy {

struct KeyRoutes {
  enum class Owner : uint8_t { None, Panel, Shortcut, Game };
  std::array<Owner, 256> owners{};
  std::array<uint16_t, 256> scans{};

  template<class Panel>
  bool Down(unsigned key, unsigned scan, bool repeat, bool proxy, Panel panel, bool alt = false) {
    if (key >= owners.size()) return false;
    const auto prior = repeat ? owners[key] : Owner::None;
    if (prior == Owner::Game) return false;
    if (prior == Owner::Shortcut) return true;
    const bool consumed = panel() || prior == Owner::Panel;
    owners[key] = consumed ? (alt ? Owner::Shortcut : Owner::Panel)
                           : (proxy ? Owner::Game : Owner::None);
    scans[key] = owners[key] == Owner::Game ? static_cast<uint16_t>(scan) : 0;
    return consumed;
  }

  bool Captured(unsigned key) const {
    return key < owners.size() &&
           (owners[key] == Owner::Panel || owners[key] == Owner::Shortcut);
  }

  bool Up(unsigned key) {
    if (key >= owners.size()) return false;
    const bool consumed = Captured(key);
    owners[key] = Owner::None;
    scans[key] = 0;
    return consumed;
  }

  bool ConsumeChar(unsigned key, unsigned scan, bool panel, bool editing) const {
    if (Captured(key)) return true;
    if (!panel || editing) return panel;
    if (!scan) return key >= owners.size() || owners[key] != Owner::Game;
    for (const auto held : scans)
      if (held == scan) return false;
    return true;
  }
};

template<class Action>
constexpr bool PreserveCommand(bool proxy, bool selected, Action action) {
  if (!proxy || !selected) return false;
  switch (action) {
    case Action::None: case Action::Select: case Action::ToggleSelect:
    case Action::NoMove: case Action::NoSell: case Action::NoRepair:
    case Action::NoDeploy: case Action::NoEnter: case Action::NoGRepair:
    case Action::NoTogglePower: case Action::NoEnterTunnel:
    case Action::NoIvanBomb: case Action::NoForceShield:
      return false;
    default:
      return true;
  }
}

}
