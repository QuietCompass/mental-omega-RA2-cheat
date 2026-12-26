#pragma once

namespace yrpp {
class AbstractClass;
class TechnoClass;
}

namespace yrtr::backend::hook {
class MemoryAPI;
}

namespace yrtr::backend::features::weapon {

enum class Kind { Vehicle, Infantry, Aircraft, Building };
using Callback = int (*)(void*, const yrpp::TechnoClass*, yrpp::AbstractClass*, int native) noexcept;

class Selector {
 public:
  explicit Selector(hook::MemoryAPI& memory) : memory_(memory) {}
  ~Selector();
  Selector(const Selector&) = delete;
  Selector& operator=(const Selector&) = delete;

  bool Enable(Kind kind, void* context, Callback callback);
  void Disable(Kind kind);

 private:
  hook::MemoryAPI& memory_;
};

}
