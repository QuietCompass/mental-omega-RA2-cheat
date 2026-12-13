#pragma once

#include <memory>

namespace yrtr {
struct State;
namespace backend {
class Config;
namespace hook {
class ITrainer;
class MemoryAPI;
}  // namespace hook
namespace features {
class HiddenUnitDisplay;

// Owns one local render callback and a subclass of the existing game HWND.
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

}  // namespace features
}  // namespace backend
}  // namespace yrtr
