#pragma once

#include <cstdint>

namespace yrtr::backend::hook {
class MemoryAPI;
}

namespace yrtr::backend::features::instant {

constexpr int kFinished = 54;

struct Context {
  bool solo, original, current, human, observer, defeated;
};

constexpr bool Allowed(Context c) {
  return c.solo && c.original && c.current && c.human && !c.observer && !c.defeated;
}

// The native insufficient-funds branch reverses exactly ONE step. Never
// take a larger step unless the entire outstanding charge is affordable.
constexpr int Remaining(int progress, int rate, int step, int balance, long cash,
                        bool suspended, bool own_product, bool special) {
  if (suspended || !own_product || special || rate <= 0 || step != 1 ||
      progress < 0 || progress >= kFinished || balance < 0 || cash < balance)
    return 0;
  return kFinished - progress;
}

enum class Result { Off, On, NotSolo, NotOriginal, Incompatible };

class InstantBuild {
 public:
  explicit InstantBuild(hook::MemoryAPI& memory) : memory_(memory) {}
  ~InstantBuild();
  Result Toggle(uint32_t epoch, uint32_t original);
  bool Sync(uint32_t epoch, uint32_t original);
  bool enabled() const { return epoch_ != 0; }

 private:
  void Disable();
  hook::MemoryAPI& memory_;
  uint32_t epoch_ = 0;
  uint32_t original_ = 0;
};

#ifdef YRTR_INERT_HOOK_TEST
bool VerifyFactoryAdapter();
#endif
}  // namespace yrtr::backend::features::instant
