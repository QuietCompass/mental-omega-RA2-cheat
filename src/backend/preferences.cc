#include "backend/preferences.h"

#include <algorithm>
#include <optional>
#include <string>
#include <utility>

#include "base/windows_shit.h"

namespace yrtr::backend {
namespace {
namespace fs = std::filesystem;
using Json = nlohmann::json;

constexpr size_t kMaxBytes = 1024 * 1024;
constexpr std::string_view kToggles[] = {
    "BuildEveryWhere", "ForceEnableInput", "SelectAllUnits", "HiddenUnitDisplay",
    "PlayerOverview", "LocalMapBoundary", "UnlockPlayerFactionTech",
    "RepairGarrisonedBuildings", "ProxyUnitControl", "EnemyIntentLines", "AutoRetreat",
    "BattleWarning", "Production", "Harvest", "OreValue", "AutoRepair", "InstantBuild"};

fs::path DefaultPath() {
  const auto size = GetEnvironmentVariableW(L"LOCALAPPDATA", nullptr, 0);
  if (!size) return {};
  std::wstring base(size, L'\0');
  const auto count = GetEnvironmentVariableW(L"LOCALAPPDATA", base.data(), size);
  if (!count || count >= size) return {};
  base.resize(count);
  if (!fs::path(base).is_absolute()) return {};
  return fs::path(base) / L"Mental Omega Local Assist" / L"preferences.json";
}

std::string TypeKey(std::string_view id) {
  if (id.empty() || id.size() > 96 || id.front() == ' ' || id.back() == ' ') return {};
  std::string key(id);
  bool ascii = true;
  for (char& ch : key) {
    if (static_cast<unsigned char>(ch) < 32 || ch == 127) return {};
    if (static_cast<unsigned char>(ch) > 127) ascii = false;
    if (ch >= 'a' && ch <= 'z') ch = static_cast<char>(ch - 'a' + 'A');
  }
  if (!ascii && !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, key.data(),
                                     static_cast<int>(key.size()), nullptr, 0)) return {};
  return key;
}

struct WriteLock {
  HANDLE mutex = CreateMutexW(nullptr, FALSE, L"Local\\MentalOmegaLocalAssist.Preferences");
  DWORD status = mutex ? WaitForSingleObject(mutex, 250) : WAIT_FAILED;
  bool locked = status == WAIT_OBJECT_0 || status == WAIT_ABANDONED;
  ~WriteLock() {
    if (locked) ReleaseMutex(mutex);
    if (mutex) CloseHandle(mutex);
  }
};

struct File {
  HANDLE handle;
  ~File() {
    if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle);
  }
};

std::optional<Json> Read(const fs::path& path) {
  Json values = Json::object();
  File file{CreateFileW(path.c_str(), GENERIC_READ,
      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
      OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr)};
  if (file.handle == INVALID_HANDLE_VALUE) {
    const DWORD error = GetLastError();
    if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) return values;
    return std::nullopt;
  }
  LARGE_INTEGER size{};
  if (!GetFileSizeEx(file.handle, &size) || size.QuadPart < 0 ||
      size.QuadPart > static_cast<LONGLONG>(kMaxBytes)) return std::nullopt;
  std::string bytes(static_cast<size_t>(size.QuadPart), '\0');
  DWORD count = 0;
  if (!ReadFile(file.handle, bytes.data(), static_cast<DWORD>(bytes.size()), &count, nullptr) ||
      count != bytes.size()) return std::nullopt;
  const auto raw = Json::parse(bytes, nullptr, false);
  if (!raw.is_object()) return values;
  const auto toggles = raw.find("toggles");
  if (toggles != raw.end() && toggles->is_object()) {
    for (const auto& [key, value] : toggles->items())
      if (value.is_boolean() && std::ranges::contains(kToggles, key))
        values["toggles"][key] = value;
  }
  for (const bool staged : {false, true}) {
    const char* group = staged ? "staged" : "dual";
    const auto weapons = raw.find(group);
    if (weapons == raw.end() || !weapons->is_object()) continue;
    for (const auto& [id, mode] : weapons->items()) {
      auto key = TypeKey(id);
      if (!key.empty() && mode.is_number_integer() && mode >= 0 &&
          mode.get<uint64_t>() <= (staged ? 6u : 3u))
        values[group][key] = mode;
    }
  }
  return values;
}

bool Replace(const fs::path& path, const std::string& bytes) {
  if (bytes.size() > kMaxBytes) return false;
  auto tmp = path;
  tmp += L"." + std::to_wstring(GetCurrentProcessId()) + L"." +
         std::to_wstring(GetTickCount64()) + L".tmp";
  bool ok = false;
  {
    File file{CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                          FILE_ATTRIBUTE_NORMAL, nullptr)};
    if (file.handle == INVALID_HANDLE_VALUE) return false;
    DWORD count = 0;
    ok = WriteFile(file.handle, bytes.data(), static_cast<DWORD>(bytes.size()), &count, nullptr) &&
         count == bytes.size() && FlushFileBuffers(file.handle);
  }
  if (ok && MoveFileExW(tmp.c_str(), path.c_str(),
                        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
  DeleteFileW(tmp.c_str());
  return false;
}

}

Preferences::Preferences() : Preferences(DefaultPath()) {}

Preferences::Preferences(fs::path file) : file_(std::move(file)) {
  if (file_.empty()) return;
  if (auto data = Read(file_)) values_ = std::move(*data);
}

bool Preferences::Toggle(std::string_view key, bool fallback) const {
  const auto toggles = values_.find("toggles");
  if (toggles == values_.end()) return fallback;
  const auto it = toggles->find(key);
  return it == toggles->end() ? fallback : it->get<bool>();
}

bool Preferences::SetToggle(std::string_view key, bool enabled) {
  if (!std::ranges::contains(kToggles, key)) return false;
  values_["toggles"][key] = enabled;
  pending_["toggles"][key] = enabled;
  return Save();
}

int Preferences::Weapon(std::string_view type_id, bool staged, int fallback) const {
  const auto weapons = values_.find(staged ? "staged" : "dual");
  if (weapons == values_.end()) return fallback;
  const auto it = weapons->find(TypeKey(type_id));
  return it == weapons->end() ? fallback : it->get<int>();
}

bool Preferences::SetWeapon(std::string_view type_id, bool staged, int mode) {
  const auto id = TypeKey(type_id);
  if (id.empty() || mode < 0 || mode > (staged ? 6 : 3)) return false;
  const char* group = staged ? "staged" : "dual";
  values_[group][id] = mode;
  pending_[group][id] = mode;
  return Save();
}

bool Preferences::HasDualWeapons() const {
  const auto weapons = values_.find("dual");
  return weapons != values_.end() &&
         std::any_of(weapons->begin(), weapons->end(), [](const Json& v) { return v != 0; });
}

bool Preferences::Save() {
  if (file_.empty()) return false;
  try {
    WriteLock lock;
    if (!lock.locked) return false;
    if (file_.has_parent_path()) fs::create_directories(file_.parent_path());
    auto data = Read(file_);
    if (!data) return false;
    auto merged = *data;
    merged.merge_patch(pending_);
    if (merged != *data && !Replace(file_, merged.dump(2) + "\n")) return false;
    values_ = std::move(merged);
    pending_.clear();
    return true;
  } catch (const std::exception&) {
    return false;
  }
}

}
