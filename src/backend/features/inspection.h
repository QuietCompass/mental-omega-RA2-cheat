#pragma once

#include "backend/features/live_inspection.h"

namespace yrtr::backend {
class Config;
namespace features {
class TechnologyUnlock;

class Inspection {
 public:
  explicit Inspection(const Config* config) : config_(config) {}
  void Observe(bool available);
  uint32_t epoch() const { return identity_.scenario ? epoch_ : 0; }
  bool HasCatalogId(const std::string& id) const;
  InspectionReply Read(const InspectionRequest& request,
                       const TechnologyUnlock& unlock, SelectionRefs& refs);

 private:
  struct Identity {
    uintptr_t scenario = 0, player = 0;
    uint32_t house_id = 0;
    int side = -1;
    std::string file;
    bool operator==(const Identity&) const = default;
  };

  const Config* config_;
  Identity identity_;
  uintptr_t types_identity_ = 0;
  int type_count_ = 0;
  int last_frame_ = 0;
  uint32_t epoch_ = 0;
  std::shared_ptr<const TechCatalog> catalog_;
};

}
}
