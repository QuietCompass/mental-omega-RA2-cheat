#pragma once
#include <cstdint>
#include <memory>
#include <ranges>

#include "base/logging.h"
#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include "absl/container/inlined_vector.h"
#include "absl/container/flat_hash_map.h"
__YRTR_END_THIRD_PARTY_HEADERS
#include "backend/hook/hook_point.h"

namespace yrtr {
namespace backend {
namespace hook {

class HandleGuard;

#ifdef YRTR_INERT_HOOK_TEST
uint8_t* TestImageBytes(uint32_t address, size_t size);
#endif

class MemoryAPI {
 public:
  static MemoryAPI* instance() { return inst_.get(); }
  static void Init();
  MemoryAPI();
  ~MemoryAPI();
  MemoryAPI(MemoryAPI&&) = delete;
  MemoryAPI& operator=(MemoryAPI&&) = delete;

  bool WriteMemory(uint32_t address, std::span<const uint8_t> data) const;

  template <class T>
    requires(!std::is_convertible_v<T, std::span<const uint8_t>>)
  bool WriteMemory(uint32_t address, T data) const {
    return WriteMemory(
        address,
        std::span<const uint8_t>(reinterpret_cast<uint8_t*>(&data), sizeof(T)));
  }

  bool HasHook(const HookPoint hook_point) const;
  bool HookJump(const HookPoint hook_point, void* dest);
  bool HookCall(const HookPoint hook_point, void* dest);
  bool HookCode(const HookPoint hook_point, std::span<const uint8_t> asm_code);
  bool RestoreHook(const HookPoint hook_point);

 private:
  static std::unique_ptr<MemoryAPI> inst_;
  std::unique_ptr<HandleGuard> handle_;
  absl::flat_hash_map<uint32_t /*addr*/, absl::InlinedVector<uint8_t, 10>>
      hooks_;

  bool CheckHandle() const;
  bool ReadMemory(uint32_t address, std::span<uint8_t> data) const;
  bool WriteHook(HookPoint hook_point, std::span<const uint8_t> code);
  void RestoreAllHooks();

  DISALLOW_COPY_AND_ASSIGN(MemoryAPI);
};

}  // namespace hook
}  // namespace backend
}  // namespace yrtr
