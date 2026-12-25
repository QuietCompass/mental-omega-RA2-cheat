#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <unordered_set>
#include "backend/features/cell_index.h"
#include "backend/features/support_plan.h"
#include "backend/features/sale_plan.h"
#include "backend/features/retreat_plan.h"

namespace {
using namespace yrtr::backend::features;
using namespace support;
void Require(bool ok, const char* test) {
  if (!ok) { std::cerr << "[FAIL] " << test << '\n'; std::exit(1); }
}

void SaleChecks() {
  using namespace sale;
  for (int flags = 0; flags < 32; ++flags) {
    const bool ok = CooperativePeer(flags&1, flags&2, flags&4, flags&8, flags&16);
    Require(ok == (!(flags&1) || (flags&2) || (flags&28)==28), "cooperative peers only");
  }
  Require(HasSpace(0,0) && HasSpace(127,127) && !HasSpace(128,0) &&
          !HasSpace(-1,0) && !HasSpace(1,128) && !HasSpace(2,-1), "order capacity");
  const Target good{{1, 100, 200, 300, 400}};
  Require(Check(good) == Reason::Allowed, "hostile computer");
  Require(Check({}) == Reason::Empty, "empty ground");
  for (int mask = 0; mask < 256; ++mask) {
    const Target target{good.id, bool(mask&1), bool(mask&2), bool(mask&4), bool(mask&8),
                        bool(mask&16), bool(mask&32), bool(mask&64), bool(mask&128)};
    Require((Check(target) == Reason::Allowed) == (mask==0), "target filters");
    for (int phase = 0; phase < 3; ++phase) {
      Click c;
      c.Show(phase==0 ? target : good);
      c.Press(phase==1 ? target : good);
      c.Release();
      c.Release();
      Require(c.Pending() && !c.Pressed(), "release pending");
      Require(c.Confirm(phase==2 ? target : good) == (mask==0), "check each stage");
      Require(!c.Confirm(good), "no second order");
    }
  }
  auto own = good;
  own.id.owner = own.id.player;
  Require(Check(own) == Reason::NotEnemy, "local building");
  for (auto field : {&Identity::epoch, &Identity::player, &Identity::owner,
                     &Identity::building, &Identity::type}) {
    auto other = good;
    ++(other.id.*field);
    Click c;
    c.Show(good);
    c.Press(good);
    c.Show(other);
    c.Release();
    Require(!c.Confirm(other), "identity changed before release");
    c.Show(good);
    c.Press(other);
    c.Release();
    Require(!c.Confirm(good), "identity changed at press");
    Require(Watch{good.id}.Observe(other.id,true,true,40) == Result::Lost, "unrelated animation");
  }
  Click c;
  c.Press(good);
  c.Release();
  Require(!c.Confirm(good), "no preview");
  c.Show(good);
  c.Press(good);
  c = {};
  c.Release();
  Require(!c.Pending() && !c.Confirm(good), "cancelled");
  Watch quiet{good.id, 100};
  Require(quiet.Observe(good.id,false,false,249)==Result::Waiting, "local queue is not success");
  Require(quiet.Observe(good.id,false,false,250)==Result::TimedOut, "no retry");
  Require(Watch{good.id,100}.Observe(good.id,true,false,99)==Result::Lost, "frame rewind");
  Require(Watch{good.id}.Observe({},false,false,10)==Result::Lost, "disappearance is inconclusive");
  Watch pending{good.id, 200};
  Require(pending.Observe(good.id,false,true,201)==Result::Queued, "queued only");
  Require(pending.Observe(good.id,false,true,202)==Result::Waiting, "report only transitions");
  Require(pending.Observe(good.id,false,false,350)==Result::QueueTimeout, "queue cleared without start");
  Watch running{good.id, 120};
  Require(running.Observe(good.id,true,true,125)==Result::Started, "current mission wins");
  Require(running.Observe(good.id,true,false,126)==Result::Waiting, "continue after start");
  auto remains = running;
  Require(running.Observe(good.id,false,false,127)==Result::Interrupted, "building still present");
  Require(remains.Observe(good.id,true,false,270)==Result::StillSelling, "still selling at deadline");
  Require(!Done(Result::Queued) && !Done(Result::Started) && !Done(Result::Waiting) &&
          Done(Result::TimedOut) && Done(Result::Lost) && Done(Result::QueueTimeout) &&
          Done(Result::StillSelling) && Done(Result::Interrupted), "terminal observations");
  for (int head = 0; head < 128; ++head) {
    for (int count = 0; count <= 128; ++count) {
      const int tail = (head + count) % 128;
      for (int i = 0; i < 128; ++i) {
        Receipt item{(head+i)%128, 99};
        Require(item.Read(head,tail,count,99) == (i < count ? Local::Pending : Local::Left),
                "receipt wraps and distinguishes full from empty");
        Require(item.Read(head,tail,count,100) == Local::Left, "slot reused");
      }
    }
  }
  Receipt slot{0, 99};
  Require(slot.Read(-1,1,1,99)==Local::Unknown && slot.Read(0,128,1,99)==Local::Unknown &&
          slot.Read(0,0,129,99)==Local::Unknown && slot.Read(0,0,1,99)==Local::Unknown &&
          Receipt{}.Read(0,1,1,99)==Local::Unknown, "invalid snapshot is inconclusive");
  std::cout << "[OK] AI sale: 256 flag combinations, click identity, local receipts, queued, started, interrupted and timeout.\n";
}

void TransportChecks() {
  using Contents = std::vector<std::vector<uint32_t>>;
  auto simulate = [](std::vector<Seat> seats, std::vector<uint32_t> kinds,
                     int budget = 128, uint32_t bulky = 0) {
    std::vector<Choice> links;
    for (int i=0; i<std::ssize(kinds); ++i) {
      for (int j=0; j<std::ssize(seats); ++j) {
        links.push_back({i,j,kinds[i]==bulky?2:1, j*100+i, kinds[i]});
      }
    }
    const auto plan = Assign(static_cast<int>(kinds.size()),seats,std::move(links),false,budget);
    Require(std::ssize(plan)<=budget,"order budget");
    std::vector<bool> taken(kinds.size());
    for (auto p : plan) {
      Require(!taken[p.unit] && p.kind==kinds[p.unit],"distinct real passenger");
      taken[p.unit] = true;
      auto& seat = seats[p.seat];
      seat.space -= p.size;
      Require(seat.space>=0,"no overfilling");
      seat.aboard.push_back(p.kind);
    }
    Contents result;
    for (auto& seat : seats) {
      std::ranges::sort(seat.aboard);
      result.push_back(seat.aboard);
    }
    return result;
  };
  const std::vector<Seat> two(2,Seat{4,true});
  Require(simulate(two,{1,1,1,1,1,1,2,2}) == Contents{{1,1,1,2},{1,1,1,2}},
          "three to one");
  Require(simulate(two,{1,1,2,2,3,3,4,4}) == Contents{{1,2,3,4},{1,2,3,4}},
          "four different types");
  Require(simulate({{2,false,2,{1,1}},{4,true}},{1,1,2,2,2,2}) ==
          Contents{{1,1,2,2},{1,1,2,2}}, "existing passengers count");
  Require(simulate({{2,false,2,{1,4}},{3,false,1,{2}},{3,false,1,{3}}},
                   {1,1,2,2,3,3,4,4}) ==
          Contents{{1,2,3,4},{1,2,3,4},{1,2,3,4}}, "different partial crews");
  Require(simulate(two,{1,1,2,2}) == Contents{{1,2},{1,2}}, "spread before filling");
  Require(simulate(two,{1,2,3,4,1,2,3,4,1,2,3,4}) ==
          Contents{{1,2,3,4},{1,2,3,4}}, "proportional when oversubscribed");
  Require(simulate(two,{1,1,1,1,2,2,2,2},4) == Contents{{1,2},{1,2}},
          "short queue still balanced");
  Require(simulate(two,{1,2},0) == Contents{{},{}}, "full queue");
  Require(simulate({{4,true},{8,true}}, {1,1,1,2,2,2}) ==
          Contents{{1,2},{1,1,2,2}}, "proportional capacity");
  Require(simulate(two,{9,9,1,1,2,2},128,9) == Contents{{1,2,9},{1,2,9}},
          "mixed passenger sizes");
  Require(simulate({{2,false,2,{9}},{4,true}},{9,1,1,2,2},128,9) ==
          Contents{{1,2,9},{1,2,9}}, "occupied volume is not passenger count");
  Require(simulate({{0,false,4,{1,1,1,1}},{4,true}}, {1,2,3,4}) ==
          Contents{{1,1,1,1},{1,2,3,4}}, "never dislodge previous passengers");
  Require(simulate({{4,false,2,{9}},{3,false,3,{1,2,3}}},
                   {9,1,2,3,4,4},128,9) == Contents(2,{1,2,3,4,9}),
          "different-size partial crews can converge");
  Require(simulate({{3,false,1,{1}},{3,false,1,{2}}},{1,2,3,3,4,4}) ==
          Contents{{1,2,3,4},{1,2,3,4}}, "fill holes in four-type mixes");
  Require(simulate({{2,false,2,{1,1}},{4,true}},{1,1,1,1,2,2,2,2}) ==
          Contents{{1,1,2,2},{1,1,2,2}}, "existing passengers with surplus");
  auto constrained=Assign(2,{{1,true},{1,true}},
      {{0,0,1,1,1},{0,1,1,2,1},{1,0,1,30,2}},false);
  Require(constrained.size()==2 && constrained[0].seat==1 && constrained[1].seat==0,
          "respect exclusive entrances");
  auto nearby=Assign(2,{{1,true},{1,true}},
      {{0,0,1,12,1},{0,1,1,1,1},{1,0,1,1,1},{1,1,1,16,1}},false);
  Require(nearby.size()==2 && nearby[0].seat==1 && nearby[1].seat==0,
          "distance breaks ties");
  for (int mask=0; mask<256; ++mask) {
    auto seats=two;
    std::vector<uint32_t> missing;
    for (int j=0;j<2;++j) for (int k=0;k<4;++k) {
      const uint32_t kind=1000+17*k;
      if (mask & (1<<(4*j+k))) {
        --seats[j].space;
        ++seats[j].used;
        seats[j].empty=false;
        seats[j].aboard.push_back(kind);
      } else missing.push_back(kind);
    }
    std::ranges::sort(missing);
    Require(simulate(seats,missing)==Contents(2,{1000,1017,1034,1051}), "all partial crews");
  }
  for(int n=1;n<=12;++n) {
    std::vector<uint32_t> kinds;
    for(int i=0;i<n;++i) kinds.push_back(1+i%5);
    auto result=simulate(std::vector<Seat>(3,Seat{4,true}),kinds);
    for(const auto& a:result) for(const auto& b:result) {
      Require(std::abs(int(a.size())-int(b.size()))<=1,"uneven load");
      for(int k=1;k<=5;++k)
        Require(std::abs(std::ranges::count(a,k)-std::ranges::count(b,k))<=1,
                "uneven type");
    }
  }
  std::cout << "[OK] Proportional transport, 256 partial crews, arbitrary kinds, sizes, capacity and queue.\n";
}

void DriverChecks() {
  enum class Cursor { None, Capture, Enter, Attack, Repair, NoEnter };
  for (int bits = 0; bits < 8; ++bits) {
    const auto role = Role(bits & 1, bits & 2, bits & 4);
    Require((role == GarrisonRole::Driver) == ((bits & 6) == 2),
            "only engineers without a theft action may drive");
    if (role != GarrisonRole::Driver)
      Require((role == GarrisonRole::Occupier) == bool(bits & 1), "preserve occupiers");
  }
  Require(DriveCursor(Cursor::Capture), "Ares drive cursor");
  for (auto action : {Cursor::None, Cursor::Enter, Cursor::Attack, Cursor::Repair,
                      Cursor::NoEnter})
    Require(!DriveCursor(action), "no cargo, attack or repair fallback");

  auto plan = Assign(2, {{1,true}}, {{0,0,1,900}, {1,0,1,4}}, true);
  Require(plan.size() == 1 && plan.front().unit == 1, "one closest driver");
  Require(Assign(2, {}, {}, true).empty() &&
          Assign(2, {{1,true}}, {}, true).empty(), "no cars or unreachable cars");

  const std::vector<Seat> seats{{4,true}, {4,true}, {1,true}, {1,true}};
  plan = Assign(5, seats, {{0,2,1,1}, {0,3,1,160*160}, {1,2,1,4},
                           {2,0,1,1}, {2,1,1,25}, {3,0,1,9}, {4,0,1,16}}, true);
  std::array<int, 4> counts{};
  Require(plan.size() == 5, "cars and buildings assigned together");
  for (const auto& c : plan) {
    Require((c.unit < 2) == (c.seat >= 2), "never cross target roles");
    if (c.unit == 1) Require(c.seat == 2, "respect disconnected bank");
    ++counts[c.seat];
  }
  Require(counts == std::array<int,4>{2,1,1,1}, "drive once per car, spread buildings");
  std::cout << "[OK] Engineer driving: live roles, capture only, nearest, one per vehicle, "
               "disconnected banks, mixed garrison.\n";
}

void GarrisonChecks() {
  enum class Cursor { None, Attack, Enter, Capture, NoEnter };
  Require(GarrisonCursor(Cursor::Capture) && GarrisonCursor(Cursor::Enter) &&
          !GarrisonCursor(Cursor::Attack) && !GarrisonCursor(Cursor::NoEnter) &&
          !GarrisonCursor(Cursor::None), "occupation cursor vs transport cursor");
  using coast::Cell;
  auto square = [](Cell c) { return (c.x == 50 || c.x == 51) && (c.y == 49 || c.y == 50); };
  auto edges = GarrisonEdges({51,50}, 2, 2, square);
  Require(edges.size() == 12 && std::ranges::contains(edges,Cell{49,48}) &&
          std::ranges::none_of(edges,square), "use walkable perimeter, not blocked centre");
  const auto irregular = GarrisonEdges({51,50}, 2, 2, [&](Cell c) {
    return square(c) && c != Cell{51,50};
  });
  Require(std::ranges::contains(irregular,Cell{51,50}) &&
          !std::ranges::contains(irregular,Cell{52,51}), "L-shaped footprint");
  auto corner = GarrisonEdges({0,0},1,1,[](Cell p) { return p == Cell{0,0}; });
  Require(corner.size()==3 && GarrisonEdges({0,0},0,1,square).empty(), "map border");
  const auto order = Assign(3,{{5,true},{2,true},{4,false},{1,true}},
      {{0,0,1,1},{0,1,1,160*160},{1,0,1,4},{2,2,1,1}},true);
  Require(order.size()==3 && order[0].unit==1 && order[0].seat==0 &&
          order[1].unit==0 && order[1].seat==1 && order[2].seat==2,
          "reachable before fill, no distance cap or disconnected assignment");
  std::vector<Seat> houses(67, Seat{4,true});
  std::vector<Choice> links;
  for (int u = 0; u < 100; ++u)
    for (int j = 0; j < 67; ++j)
      if (u == 0 || j < 66)
        links.push_back({u,j,1,(u-j)*(u-j)});
  const auto spread = Assign(100, houses, std::move(links), true);
  Require(spread.size()==100, "assign spare soldiers after coverage");
  std::vector<int> occupied(67);
  for (int i = 0; i < std::ssize(spread); ++i) {
    const auto& c = spread[i];
    Require(c.seat < 66 || c.unit == 0, "respect disconnected banks");
    if (i < 67) Require(!occupied[c.seat], "cover all houses before filling");
    Require(++occupied[c.seat] <= 4, "garrison capacity");
  }
  std::cout << "[OK] Garrison Capture, blocked centre, diagonal access, map edge, 160-cell coverage, 100 soldiers/67 houses.\n";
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
    for (bool one_kind : {false,true}) {
      auto candidate = links;
      for (auto& c : candidate) c.kind = one_kind ? 1 : 1+c.unit%2;
      const auto matched = Assign(3,{{1,true},{1,true},{1,true}},candidate,false);
      Require(std::ssize(matched)==best, "maximum compatible boarding");
      int used_units = 0, used_seats = 0;
      for (auto c : matched) {
        Require((mask & (1<<(3*c.unit+c.seat))) && !(used_units & (1<<c.unit)) &&
                !(used_seats & (1<<c.seat)), "eligible and unique boarding");
        used_units |= 1<<c.unit;
        used_seats |= 1<<c.seat;
      }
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
  std::cout << "[OK] 1024 transport compatibility checks and 512 garrison graphs.\n";
}

void MineralRecovery() {
  constexpr auto cell = [](int x, int y) { return y*512+x; };
  constexpr int miner = cell(100, 100);
  constexpr int a = cell(51, 98), b = cell(100, 198), c = cell(126, 100);
  OreSurvey survey;
  int reads = 0;
  auto sample = [&](int key) {
    ++reads;
    return key == a || key == b || key == c;
  };
  survey.Step(1, sample);
  Require(reads == 0, "no background scan");
  survey.Start();
  OreSearch first, second;
  Require(first.Nearest(survey, miner, [](int) { return true; }) ==
          OreSearch::kPending, "incomplete survey is not failure");
  for (int frame = 0; frame < 64; ++frame) {
    const int before = reads;
    survey.Step(frame, sample);
    survey.Start();
    survey.Step(frame, sample);
    Require(reads-before == OreSurvey::kPage, "one shared page per frame");
  }
  Require(survey.Ready() && reads == 262144 && survey.keys.size() == 3, "wide scan");
  Require(first.Nearest(survey, miner, [](int key){return key != c;}) == a,
          "inaccessible closer patch is skipped");
  Require(second.Nearest(survey, miner, [](int){return true;}) == c,
          "different movement zone, closest ore beyond old radius");
  survey.Reset();
  Require(survey.keys.empty() && !survey.Ready(), "map reset");
  survey.Start();
  for (int i = 0; !survey.Ready(); ++i)
    survey.Step(i, [](int k) {return k == OreSurvey::kCells-1;});
  OreSearch edge;
  Require(edge.Nearest(survey, 0, [](int){return true;}) == 262143,
          "far corner reachable");
  survey.Reset();
  survey.Start();
  for (int i = 0; !survey.Ready(); ++i) survey.Step(i, [](int){return false;});
  OreSearch empty;
  Require(empty.Nearest(survey, miner, [](int){return true;}) == OreSearch::kNone,
          "no ore only after survey");

  for (int i = 0; i < 360; ++i) survey.keys.push_back(i);
  OreSearch stale;
  int checks = 0;
  auto accept = [&](int key) { ++checks; return key == 0; };
  Require(stale.Nearest(survey, 511, accept) == OreSearch::kPending &&
          checks == OreSearch::kProbes, "native query budget");
  auto changed = [](int key) { return key == 100; };
  int chosen = OreSearch::kPending;
  for (int i = 0; i < 12 && chosen == OreSearch::kPending; ++i)
    chosen = stale.Nearest(survey, 511, changed);
  Require(chosen == 100, "depleted candidate revalidated");

  Miner idle;
  idle.Observe(1, miner, true, false);
  idle.Observe(16, miner, true, false);
  Require(idle.Observe(241, miner, true, false) == Miner::Try,
          "empty, stalled harvest after depletion");
  idle.search.waiting = true;
  idle.TakeOver();
  Require(!idle.search.waiting && idle.Observe(900, miner, true, false) == Miner::Wait,
          "manual takeover during survey");
  idle.TakeOver(true);
  idle.Observe(915, miner, true, false);
  idle.search.waiting = true;
  Require(idle.Observe(1140, miner, true, true) == Miner::Wait && !idle.search.waiting,
          "cargo acquired during survey");
  idle.search.waiting = true;
  Require(idle.Observe(1155, miner+1, true, false) == Miner::Wait && !idle.search.waiting,
          "normal movement cancels search");
  idle.search.waiting = true;
  Require(idle.Observe(1170, miner+1, false, false) == Miner::Wait && !idle.search.waiting,
          "selection or other job cancels search");
  std::cout << "[OK] Ore survey: 64 shared pages, bounded queries, exhaustion, "
               "different zones, manual takeover and map reset.\n";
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
}

int main() {
  SaleChecks();
  TransportChecks();
  DriverChecks();
  GarrisonChecks();
  BoardingChecks();
  States();
  MineralRecovery();
  Repair();
  LookupStress();
}
