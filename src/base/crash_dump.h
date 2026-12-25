#pragma once
#include <filesystem>
namespace fs = std::filesystem;

namespace yrtr {
namespace debug {
extern void CauseCrash();
extern void InitCrashDump(const fs::path& dump_dir);
}
}
