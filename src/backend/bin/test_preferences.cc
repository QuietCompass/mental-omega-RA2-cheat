#include "backend/preferences.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>

#include "base/windows_shit.h"
#include "protocol/model.h"

namespace {
namespace fs = std::filesystem;
using yrtr::backend::Preferences;

void Require(bool condition, const char* description) {
  if (!condition) throw std::runtime_error(description);
}

struct Workspace {
  fs::path parent = fs::canonical(fs::temp_directory_path());
  fs::path root = parent / (L"MO-测试-" + std::to_wstring(GetCurrentProcessId()) +
                            L"-" + std::to_wstring(GetTickCount64()));
  Workspace() {
    Require(fs::create_directory(root), "temporary directory");
  }
  ~Workspace() {
    std::error_code ec;
    const auto resolved = fs::canonical(root, ec);
    if (!ec && resolved.parent_path() == parent && resolved.filename() == root.filename())
      fs::remove_all(resolved, ec);
  }
};

void CheckToggles(const fs::path& root) {
  Require(SetEnvironmentVariableW(L"LOCALAPPDATA", root.c_str()) != FALSE, "isolated app data");
  const auto file = root / L"Mental Omega Local Assist" / L"preferences.json";
  Preferences settings;
  Require(!fs::exists(file) && settings.Toggle("Production", true) &&
          !settings.Toggle("Production", false) && !settings.Unsaved(), "read-only startup");
  Require(settings.SetToggle("Production", false), "first save");
  const auto first = nlohmann::json::parse(std::ifstream(file));
  Require(first.size() == 1 && first.at("toggles").size() == 1, "only changed settings");
  for (const auto& feature : yrtr::kFeatureDefinitions) {
    using enum yrtr::FnLabel;
    const auto label = feature.label;
    const bool command = label == kUnlockSelectedTech || label == kTankSpin ||
                         label == kAutoClear || label == kBuildingSweep;
    Require(settings.SetToggle(yrtr::StrFnLabel(label), !feature.default_active) == !command,
            "only persistent protocol switches");
  }
  for (const char* key : {"Production", "Harvest", "OreValue", "AutoRepair", "InstantBuild"})
    Require(settings.SetToggle(key, false), "overlay setting");
  Require(!settings.SetToggle("LocalClearShroud", true) && !settings.SetToggle("unknown", true),
          "reject aliases and unsupported commands");
  const Preferences restored;
  Require(nlohmann::json::parse(std::ifstream(file)).at("toggles").size() == 17,
          "17 persistent switches");
  Require(restored.Toggle("ProxyUnitControl", false) && !restored.Toggle("PlayerOverview", true) &&
          !restored.Toggle("Harvest", true) && !restored.Toggle("InstantBuild", true),
          "restore switches on restart");
}

void CheckWeapons(const fs::path& file) {
  Preferences p(file);
  Require(p.Weapon("YTNK", true, 3) == 3 && p.Weapon("YTNK", false, 0) == 0 &&
          !p.HasDualWeapons(), "staged and ordinary defaults");
  Require(p.SetWeapon("yTnK", true, 0) && p.SetWeapon("YTNK", false, 2) &&
          p.HasDualWeapons(), "independent staged and dual preferences");
  const Preferences restored(file);
  Require(restored.Weapon("YTNK", true, 3) == 0 && restored.Weapon("ytnk", false, 0) == 2 &&
          restored.HasDualWeapons(), "explicit automatic survives highest default");
  Require(p.SetWeapon("ytnk", false, 0) && !p.HasDualWeapons() &&
          !Preferences(file).HasDualWeapons(), "no non-automatic dual preferences");
  Require(p.SetWeapon("Tank_01", true, 6) && p.SetWeapon("TEST-B", false, 3),
          "upper bounds");
  Require(!p.SetWeapon("", true, 1) && !p.SetWeapon("Tank_01", true, 7) &&
          !p.SetWeapon("TEST-B", false, 4) && !p.SetWeapon("TEST-B", false, -1) &&
          !p.SetWeapon(std::string("A\0B", 3), true, 1) &&
          !p.SetWeapon(std::string(97, 'X'), true, 1) && !p.SetWeapon("\xff", false, 1),
          "reject invalid types and modes");
  Require(p.Weapon("tank_01", true, 0) == 6 && p.Weapon("test-b", false, 0) == 3 &&
          !p.Unsaved(), "rejected changes leave previous values untouched");
}

void CheckRecovery(const fs::path& file) {
  std::ofstream(file) << "{broken";
  Preferences damaged(file);
  Require(damaged.Toggle("Harvest", true) && damaged.Weapon("ABC", true, 3) == 3 &&
          damaged.SetToggle("Harvest", false), "malformed file recovery");
  std::ofstream(file) << R"({"toggles":{"Production":false,"Harvest":1,"TankSpin":true},)"
                         R"("staged":{"abc":2,"def":-1,"ghi":7},"dual":{"A":true,"B":3.0}})";
  Preferences p(file);
  Require(!p.Toggle("Production", true) && p.Toggle("Harvest", true) &&
          !p.Toggle("TankSpin", false) && p.Weapon("ABC", true, 3) == 2 &&
          p.Weapon("DEF", true, 3) == 3 && p.Weapon("GHI", true, 3) == 3 &&
          !p.HasDualWeapons(), "invalid entries do not affect valid settings");
  const HANDLE lock = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                  OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  Require(lock != INVALID_HANDLE_VALUE, "lock current settings");
  const bool saved_toggle = p.SetToggle("Production", true);
  const bool saved_weapon = p.SetWeapon("ABC", true, 0);
  CloseHandle(lock);
  Require(!saved_toggle && !saved_weapon && p.Unsaved() && p.Toggle("Production", false) &&
          p.Weapon("abc", true, 3) == 0, "failed writes keep local changes");
  Preferences other(file);
  Require(!other.Toggle("Production", true) && other.Weapon("ABC", true, 3) == 2,
          "atomic replacement failure preserves the previous file");
  Require(other.SetToggle("Harvest", false) && p.SetToggle("OreValue", true) && !p.Unsaved(),
          "retry pending changes");
  Preferences next(file);
  Require(next.Toggle("Production", false) && !next.Toggle("Harvest", true) &&
          next.Toggle("OreValue", false) && next.Weapon("ABC", true, 3) == 0,
          "merge pending changes with a newer file");
}

void CheckWriters(const fs::path& file) {
  Preferences a(file), b(file);
  bool ok = false;
  std::thread writer([&] { ok = a.SetToggle("AutoRepair", false); });
  const bool saved = b.SetWeapon("SAME", false, 2);
  writer.join();
  Require(ok && saved, "concurrent writers");
  Require(!Preferences(file).Toggle("AutoRepair", true) &&
          Preferences(file).Weapon("SAME", false, 0) == 2, "distinct changes merged");
  Require(a.SetWeapon("same", false, 1) && b.SetToggle("InstantBuild", true) &&
          Preferences(file).Weapon("SAME", false, 0) == 1, "stale writer keeps newer values");
}
}

int main() {
  try {
    Workspace workspace;
    CheckToggles(workspace.root);
    CheckWeapons(workspace.root / "weapons.json");
    CheckRecovery(workspace.root / "recovery.json");
    CheckWriters(workspace.root / "writers.json");
    for (const auto& item : fs::recursive_directory_iterator(workspace.root))
      Require(item.path().extension() != ".tmp", "no abandoned staging files");
    std::cout << "[OK] Preferences: 17 switches, weapon modes, recovery and concurrent saves.\n";
    return 0;
  } catch (const std::exception& e) {
    std::cerr << "[FAIL] " << e.what() << '\n';
    return 1;
  }
}
