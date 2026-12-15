#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <unordered_set>
#include "backend/features/cell_index.h"
#include "backend/features/support_plan.h"
#include "backend/features/retreat_plan.h"

namespace {
using namespace yrtr::backend::features;
using namespace support;
void Require(bool ok, const char* test) {
  if (!ok) { std::cerr << "[FAIL] " << test << '\n'; std::exit(1); }
}

void BoardingChecks() {
  auto a = Assign(3, {{3,true},{2,true}},
      {{0,0,1,1},{0,1,1,2},{1,0,1,3},{2,0,1,5}}, true);
  Require(a.size() == 3 && a[0].seat != a[1].seat && a[2].seat == 0, "spread before fill");
  a = Assign(3, {{2,false},{1,true},{1,true}}, {{0,0,1,1},{1,0,1,1},
      {1,1,1,4},{2,2,1,81},{0,2,1,9}}, true);
  Require(a.size()==3 && a[0].seat && a[1].seat && !a[2].seat, "empty buildings first");
  a = Assign(4, {{3,false},{1,true}},
      {{0,0,1,1},{0,1,1,5},{1,0,3,6},{2,0,1,6},{3,1,2,3}}, false);
  Require(a.size()==2 && a[0].unit==1 && a[1].seat==1, "volume and room");
  for (int mask = 0; mask < 512; ++mask) {
    std::vector<Choice> links;
    for (int i = 0; i < 9; ++i)
      if (mask & (1<<i)) links.push_back({i/3,i%3,1,i});
    const auto orders = Assign(3, {{3,true},{3,true},{3,true}}, links, true);
    int best=0;
    for (int mapping=0; mapping<64; ++mapping) {
      int houses = 0;
      for (int u=0; u<3; ++u) {
        const int b=(mapping>>(2*u))&3;
        if (b<3 && (mask & (1<<(u*3+b)))) houses |= 1<<b;
      }
      best=std::max(best,std::popcount(unsigned(houses)));
    }
    int seen = 0, assigned = 0;
    for (const auto& order : orders) {
      if (std::popcount(unsigned(seen)) < best)
        Require(!(seen & (1<<order.seat)), "empty seat skipped");
      Require(!(assigned & (1<<order.unit)), "duplicate soldier");
      seen |= 1<<order.seat;
      assigned |= 1<<order.unit;
    }
    Require(std::popcount(unsigned(seen)) == best, "maximum coverage");
  }
  std::cout << "[OK] Passenger sizes and 512 garrison compatibility graphs.\n";
}

void States() {
  Require(LowHealth(35,100,.35) && !LowHealth(36,100,.35) &&
          LowHealth(5,20,.25) && !LowHealth(0,100,.35), "red threshold");
  Producer q;
  q.Consider(0,false,false,true);
  q.Consider(1,false,false,true);
  Require(q.Pick()==-1, "no guessing");
  q.Consider(2,false,true,true);
  Require(q.Pick()==2, "shared primary");
  q.Consider(3,true,false,false);
  Require(q.Pick()==3, "direct link wins");
  Miner m;
  m.Observe(1,500,true,false);
  m.Observe(2,500,true,false);
  Require(m.Observe(226,500,true,false)==Miner::Wait, "idle debounce");
  Require(m.Observe(227,500,true,false)==Miner::Try, "idle");
  m.Attempt(227,true);
  Require(m.Observe(240,500,true,false)==Miner::Wait &&
          m.Observe(317,500,true,false)==Miner::Failed, "no repeated retry");
  m.TakeOver();
  m.Observe(330,500,false,true);
  Require(m.Observe(700,500,true,false)==Miner::Wait &&
          m.Observe(1500,500,true,false)==Miner::Wait, "manual order wins");
  m.TakeOver(true);
  m.Observe(1510,500,true,false);
  Require(m.Observe(1735,500,true,false)==Miner::Try, "explicit resume");
  m.Attempt(1735,false);
  Require(m.Observe(1765,500,true,false)==Miner::Wait, "retry delay");
  std::cout << "[OK] Manual override, harvest debounce, queue identity and red-only indicators.\n";
}

void Repair() {
  using namespace retreat;
  struct Map final : Board {
    int blocked = -1;
    bool CanStop(Cell p) const override { return p.Valid() && p.Key()!=blocked; }
    bool Irradiated(Cell p) const override { return p.x==16; }
  } map;
  const Cell current{20,20}, home{20,10};
  Pressure safe;
  const Service services[]={{{23,20},1},{{18,20},1}};
  int choice=-1;
  auto to=Choose(current,home,map,safe,services,&choice);
  Require(choice==1 && to && *to==Cell{19,20},"closer service first");
  map.blocked=to->Key();
  to=Choose(current,home,map,safe,services,&choice);
  Require(to && to->Key()!=map.blocked && *to!=home, "alternate free space");
  const Service unsafe[]={{{16,20},1},{{43,20},2}};
  Pressure threat;
  threat.Add({43,20},5);
  to=Choose(current,home,map,threat,unsafe,&choice);
  Require(to && *to==home && choice==-1, "irradiated and exposed repair providers");
  std::cout << "[OK] Safe repair priority, alternate slots and original fallback.\n";
}

void LookupStress() {
  constexpr int n = 512*512;
  std::vector<int> memory(n);
  std::vector<int*> table(n);
  std::unordered_set<const int*> targets;
  for (int i=0;i<n;++i) { memory[i]=i; table[i]=memory.data()+i; }
  for (int i=0;i<128;++i) targets.insert(table[n-1-2048*i]);
  CellIndex index;
  using Clock = std::chrono::steady_clock;
  auto t=Clock::now();
  index.Prepare(table.data(),n);
  auto init=Clock::now();
  uint64_t sum=0, expected=0;
  constexpr int passes=16, repeats=100;
  for (int j=0;j<passes;++j)
    for (const auto* cell : table)
      if (targets.contains(cell)) expected += *cell;
  auto old=Clock::now();
  for (int j=0;j<passes*repeats;++j) {
    index.Prepare(table.data(),n);
    for (const auto* target : targets) {
      auto* cell=index.Find(table.data(),n,target);
      if (cell) sum+=*cell;
    }
  }
  auto fast=Clock::now();
  Require(sum==expected*repeats && expected,"same resolved values");
  auto ms=[](auto d){return std::chrono::duration<double,std::milli>(d).count();};
  std::cout << "[PERF] Synthetic 262144 slots / 128 targets, ms. Build " << ms(init-t)
            << ", reference scan " << ms(old-init)/passes
            << ", warm indexed lookup " << ms(fast-old)/(passes*repeats) << '\n';
  table[73]=nullptr;
  Require(!index.Find(table.data(),n,&memory[73]),"expired cell rejected");
  auto copy=table;
  Require(!index.Find(copy.data(),n,&memory[77]),"replaced storage rejected");
  index.Clear();
  Require(!index.Find(table.data(),n,&memory[77]),"reset");
  index.Prepare(copy.data(),n);
  for (int i=0;i<n;++i)
    Require(index.Find(copy.data(),n,&memory[i])==copy[i],"rebuilt table");
  std::cout << "[OK] All 262144 cell identities, replacement and session reset.\n";
}
}  // namespace

int main() {
  BoardingChecks();
  States();
  Repair();
  LookupStress();
}
