#include "backend/hook/memory_api.h"

#include "base/windows_shit.h"
#define EAT_SHIT_FIRST  // prevent linter move windows shit down
#include "base/logging.h"

namespace yrtr {
namespace backend {
namespace hook {

class HandleGuard {
 public:
  HandleGuard(HANDLE handle) : handle_(handle) {}
  ~HandleGuard() { CloseHandle(handle_); }
  HandleGuard(HandleGuard&&) = delete;
  HandleGuard& operator=(HandleGuard&&) = delete;

  HANDLE handle() const { return handle_; }

 private:
  HANDLE handle_;

  DISALLOW_COPY_AND_ASSIGN(HandleGuard);
};

std::unique_ptr<MemoryAPI> MemoryAPI::inst_;

void MemoryAPI::Init() {
  inst_ = std::make_unique<MemoryAPI>();
}

MemoryAPI::MemoryAPI() {
  HANDLE hProcess = GetCurrentProcess();
  PCHECK(hProcess != NULL);
  handle_ = std::make_unique<HandleGuard>(hProcess);
}

MemoryAPI::~MemoryAPI() {
  RestoreAllHooks();
}

bool MemoryAPI::CheckHandle() const { return handle_ != nullptr; }

#define CHECK_HANDLE_OR_RETURN_FALSE() \
  if (!CheckHandle()) {                \
    LOG_F(WARNING, "Invalid handle");  \
    return false;                      \
  }

bool MemoryAPI::ReadMemory(uint32_t address, std::span<uint8_t> data) const {
  CHECK_HANDLE_OR_RETURN_FALSE();
#ifdef YRTR_INERT_HOOK_TEST
  std::memcpy(data.data(), TestImageBytes(address, data.size()), data.size());
  return true;
#else
  DWORD oldprotect;
  if (!VirtualProtectEx(handle_->handle(), (void*)address, data.size(),
                        PAGE_EXECUTE_READWRITE, &oldprotect)) {
    PLOG_F(WARNING, "VirtualProtectEx failed on addr={}", (void*)address);
    return false;
  }
  if (!ReadProcessMemory(handle_->handle(), (void*)address, data.data(),
                         data.size(), nullptr)) {
    PLOG_F(WARNING, "ReadProcessMemory failed on addr={}", (void*)address);
    return false;
  }
  if (!VirtualProtectEx(handle_->handle(), (void*)address, data.size(),
                        oldprotect, &oldprotect)) {
    PLOG_F(WARNING, "VirtualProtectEx failed on addr={}", (void*)address);
    return false;
  }
  return true;
#endif
}

bool MemoryAPI::WriteMemory(uint32_t address,
                            std::span<const uint8_t> data) const {
  CHECK_HANDLE_OR_RETURN_FALSE();
#ifdef YRTR_INERT_HOOK_TEST
  std::memcpy(TestImageBytes(address, data.size()), data.data(), data.size());
  return true;
#else
  DWORD oldprotect;
  if (!VirtualProtectEx(handle_->handle(), (void*)address, data.size(),
                        PAGE_EXECUTE_READWRITE, &oldprotect)) {
    PLOG_F(WARNING, "VirtualProtectEx failed on addr={}", (void*)address);
    return false;
  }
  if (!WriteProcessMemory(handle_->handle(), (void*)address, data.data(),
                          data.size(), nullptr)) {
    PLOG_F(WARNING, "WriteProcessMemory failed on addr={}", (void*)address);
    return false;
  }
  if (!VirtualProtectEx(handle_->handle(), (void*)address, data.size(),
                        oldprotect, &oldprotect)) {
    PLOG_F(WARNING, "VirtualProtectEx failed on addr={}", (void*)address);
    return false;
  }
  return true;
#endif
}

bool MemoryAPI::HasHook(const HookPoint hook_point) const {
  return hooks_.contains(hook_point.address);
}

bool MemoryAPI::HookJump(const HookPoint hook_point, void* dest) {
  CHECK_HANDLE_OR_RETURN_FALSE();
  uint32_t addr = hook_point.address;
  uint32_t asm_len = hook_point.size;
  if (hooks_.contains(addr)) {
    return true;
  }
  // jmp <function>
  if (asm_len < 5) {
    asm_len = 5;
  }
  absl::InlinedVector<uint8_t, 10> asm_code(asm_len);
  asm_code[0] = static_cast<uint32_t>(0xE9);  // jmp
  *reinterpret_cast<int32_t*>(&asm_code[1]) =
      static_cast<int32_t>(reinterpret_cast<uint32_t>(dest) - (addr + 5));
  for (size_t i = 5; i < asm_len; i++) {
    asm_code[i] = static_cast<uint32_t>(0x90);  // nop
  }
  return WriteHook(hook_point, asm_code);
}

bool MemoryAPI::HookCall(const HookPoint hook_point, void* dest) {
  CHECK_HANDLE_OR_RETURN_FALSE();
  uint32_t addr = hook_point.address;
  uint32_t asm_len = hook_point.size;
  if (hooks_.contains(addr)) {
    return true;
  }
  if (asm_len < 5) {
    asm_len = 5;
  }
  absl::InlinedVector<uint8_t, 10> asm_code(asm_len);
  asm_code[0] = static_cast<uint32_t>(0xE8);  // call
  *reinterpret_cast<int32_t*>(&asm_code[1]) =
      static_cast<int32_t>(reinterpret_cast<uint32_t>(dest) - (addr + 5));
  for (size_t i = 5; i < asm_len; i++) {
    asm_code[i] = static_cast<uint32_t>(0x90);  // nop
  }
  return WriteHook(hook_point, asm_code);
}

bool MemoryAPI::HookCode(const HookPoint hook_point,
                         std::span<const uint8_t> asm_code) {
  CHECK_HANDLE_OR_RETURN_FALSE();
  uint32_t addr = hook_point.address;
  if (hooks_.contains(addr)) {
    return true;
  }
  if (asm_code.size() != hook_point.size) {
    LOG_F(WARNING, "HookCode length mismatch at={:08X} expected={} actual={}",
          addr, hook_point.size, asm_code.size());
    return false;
  }
  return WriteHook(hook_point, asm_code);
}

bool MemoryAPI::RestoreHook(const HookPoint hook_point) {
  uint32_t addr = hook_point.address;
  auto it = hooks_.find(addr);
  if (it == hooks_.end()) {
    return true;
  }
  const absl::InlinedVector<uint8_t, 10>& original_code = it->second;
#ifdef YRTR_DEBUG
  uint32_t asm_len = hook_point.size;
  DCHECK_EQ(asm_len, original_code.size());
#endif
  if (!WriteMemory(addr, original_code)) {
    return false;
  }
  DLOG_F(INFO, "RestoreHook at={:08X} len={}", addr, original_code.size());
  hooks_.erase(it);
  return true;
}

#undef CHECK_HANDLE_OR_RETURN_FALSE

bool MemoryAPI::WriteHook(HookPoint hook_point,
                          std::span<const uint8_t> code) {
  const uint32_t addr = hook_point.address;
  absl::InlinedVector<uint8_t, 10> original_code(code.size(), 0);
  if (!ReadMemory(addr, /*out*/ original_code)) {
    return false;
  }
  const std::span<const uint8_t> expected = hook_point.ExpectedBytes();
  if (!expected.empty() &&
      !std::ranges::equal(original_code, expected)) {
    LOG_F(WARNING,
          "Refusing incompatible hook at={:08X}: executable bytes differ",
          addr);
    return false;
  }
  if (!WriteMemory(addr, code)) {
    return false;
  }
  DLOG_F(INFO, "Hook at={:08X} len={}", addr, code.size());
  hooks_.emplace(addr, std::move(original_code));
  return true;
}

void MemoryAPI::RestoreAllHooks() {
  for (const auto& [addr, original_code] : hooks_) {
    DLOG_F(INFO, "RestoreHook at={:08X} len={}", addr, original_code.size());
    WriteMemory(addr, original_code);
  }
  hooks_.clear();
}

}  // namespace hook
}  // namespace backend
}  // namespace yrtr
