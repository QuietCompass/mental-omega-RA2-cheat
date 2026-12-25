#pragma once

#include <memory>

namespace yrtr {
struct State;
namespace backend {
class Config;
namespace hook {
class ITrainer;
class MemoryAPI;
}
namespace features {
class HiddenUnitDisplay;

class GameOverlay {
 public:
  GameOverlay(hook::MemoryAPI& memory, const Config& config,
              HiddenUnitDisplay& units);
  ~GameOverlay();
  bool Update(hook::ITrainer& trainer, State& state);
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
