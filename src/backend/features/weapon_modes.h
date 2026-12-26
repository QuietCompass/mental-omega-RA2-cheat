#pragma once

#include <cstdint>
#include <memory>
#include <span>

namespace yrtr {
struct SelectionSnapshot;
namespace backend {
class Preferences;
namespace hook { class MemoryAPI; }
namespace features { struct SelectionRef; }
namespace features::weapon {

class Modes {
 public:
  Modes(hook::MemoryAPI& memory, Preferences& preferences);
  ~Modes();
  void Reset();
  void ObserveControl(uint32_t session, uint32_t takeover, bool proxy);
  void Update(uint32_t epoch, uint32_t original);
  void Describe(SelectionSnapshot& snapshot, uint32_t epoch, uint32_t original,
                std::span<const SelectionRef> refs);
  bool Configure(uint32_t epoch, uint32_t original, uint32_t uid, int mode);

 private:
  void Sync(uint32_t epoch, uint32_t original, std::span<const SelectionRef> refs);
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}
}
}
