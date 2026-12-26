#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace yrtr::backend::features::warning {

struct Threat {
  int x, y;
  double radius;
  int frames;
  bool evacuate;
  std::wstring label;
  int from_x = -1, from_y = -1;
  bool approximate = false;
  uint32_t warhead_id = 0;
  int damage = 0;
};

class Monitor {
 public:
  Monitor();
  ~Monitor();
  void Update(uint32_t epoch, uint32_t original_house);
  void Reset();
  std::span<const Threat> Items() const { return items_; }
  std::span<const std::wstring> Charges() const { return charges_; }

 private:
  struct Session;
  std::unique_ptr<Session> session_;
  std::vector<Threat> items_;
  std::vector<std::wstring> charges_;
};

}
