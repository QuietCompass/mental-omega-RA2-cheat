#include "backend/features/production_icon.h"

#include <cstring>
#include <vector>
#include "base/windows_shit.h"
#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include <objbase.h>
#include "CCINIClass.h"
#include "TechnoTypeClass.h"
__YRTR_END_THIRD_PARTY_HEADERS

namespace yrtr::backend::features::cameo {
namespace {

template <size_t N>
const char* Section(const char (&s)[N]) {
  return s[0] && std::memchr(s, 0, N) ? s : "";
}

std::string Name(yrpp::CCINIClass& art, const char* section) {
  if (!*section || !art.Exists(section, nullptr)) return {};
  for (const char* key : {"CameoPCX", "Cameo"}) {
    char name[80]{};
    if (art.ReadString(section, key, "", name) > 0 &&
        std::memchr(name, 0, sizeof(name)) && SafeName(name)) return name;
  }
  return {};
}

Thumbnail Read(const std::string& filename) {
  if (!SafeName(filename)) return {};
  // CCFileClass resolves both loose files and the game's mounted MIX files.
  std::unique_ptr<yrpp::CCFileClass, yrpp::GameDeleter> file(
      yrpp::GameCreate<yrpp::CCFileClass>(filename.c_str()));
  if (!file || !file->Exists() || !file->Open(yrpp::FileAccessMode::Read)) return {};
  const int size = file->GetFileSize();
  if (size < 128 || size > 512*1024) return {};
  std::vector<uint8_t> bytes(size);
  const int got = file->ReadBytes(bytes.data(), size);
  file->Close();
  return got == size ? Decode(bytes) : Thumbnail{};
}

}  // namespace

Thumbnail Cache::For(const yrpp::TechnoTypeClass& type) {
  const auto* id = Section(type.ID);
  const auto* image = Section(type.ImageFile);
  if (!*id) return {};
  auto [entry, fresh] = by_type_.try_emplace(id);
  if (!fresh) return entry->second;
  auto& art = yrpp::CCINIClass::INI_Art.get();
  auto filename = Name(art, image);
  if (filename.empty()) filename = Name(art, id);
  // Some game sessions no longer retain all art sections. Reopen artmo.ini
  // at most once per scenario and save names only, never engine objects.
  if (filename.empty() && !tried_art_) {
    tried_art_ = true;
    std::unique_ptr<yrpp::CCINIClass, yrpp::GameDeleter> source(
        yrpp::CCINIClass::LoadINIFile("artmo.ini"));
    const auto& list = *yrpp::TechnoTypeClass::Array;
    if (source && list.Items && list.IsInitialized && list.Count > 0 &&
        list.Count <= list.Capacity && list.Count <= 65536) {
      for (int i=0; i < list.Count; ++i) {
        const auto* item = list.Items[i];
        if (!item) continue;
        for (const auto* key : {Section(item->ImageFile), Section(item->ID)}) {
          if (*key && !fallback_.contains(key)) fallback_.emplace(key, Name(*source, key));
        }
      }
    }
  }
  if (filename.empty()) {
    for (const auto* key : {image, id}) {
      const auto it = fallback_.find(key);
      if (it != fallback_.end() && !it->second.empty()) {
        filename = it->second;
        break;
      }
    }
  }
  entry->second = Read(filename);
  return entry->second;
}
}  // namespace yrtr::backend::features::cameo
