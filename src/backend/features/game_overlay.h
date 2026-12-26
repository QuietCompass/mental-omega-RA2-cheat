#pragma once

#include <memory>

namespace yrtr {
struct State;
namespace backend {
class Config;
class Preferences;
namespace hook {
class ITrainer;
class MemoryAPI;
}
namespace features {
class HiddenUnitDisplay;
namespace warning { class Monitor; }

class GameOverlay {
 public:
  GameOverlay(hook::MemoryAPI& memory, const Config& config,
              HiddenUnitDisplay& units, Preferences& preferences);
  ~GameOverlay();
  bool Update(hook::ITrainer& trainer, State& state, const warning::Monitor& warnings);
  bool CapturesMouse();
  bool WantsFrame() const;
  bool HasInput() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}
}
}
