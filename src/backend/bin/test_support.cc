#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <unordered_set>
#include "backend/features/aircraft_recall.h"
#include "backend/features/cell_index.h"
#include "backend/features/live_index.h"
#include "backend/features/local_radar.h"
#include "backend/features/radar_map.h"
#include "backend/features/clearing_plan.h"
#include "backend/features/garrison_wait.h"
#include "backend/features/support_plan.h"
#include "backend/features/transport_wait.h"
#include "backend/features/sale_plan.h"
#include "backend/features/retreat_plan.h"

namespace {
using namespace yrtr::backend::features;
using namespace support;
void Require(bool ok, const char* test) {
  if (!ok) { std::cerr << "[FAIL] " << test << '\n'; std::exit(1); }
}

void RadarChecks() {
  using enum RadarState::Action;
  RadarState radar;
  Require(radar.Step(0,true,true,false) == None &&
          radar.Step(1,false,true,false) == None &&
          radar.Step(1,true,false,false) == None, "defer outside a ready game");
  Require(radar.Step(1,true,true,false) == Show &&
          radar.Step(1,true,true,true) == None &&
          radar.Step(1,true,true,false) == Show, "open radar on demand without replaying activation");
  Require(radar.Step(1,false,false,true) == None &&
          radar.Step(1,false,true,true) == Restore &&
          radar.Step(1,false,true,true) == None, "restore native power and radar rules exactly once");
  Require(radar.Step(1,true,true,true) == None && radar.Step(2,true,true,true) == None &&
          radar.Step(2,false,true,true) == Restore, "switch player without closing a valid radar");
  Require(radar.Step(2,true,true,false) == Show && radar.Step(3,false,true,true) == None,
          "do not release into another session");
  Require(radar.Step(3,true,true,false) == Show && radar.Step(0,false,false,false) == None &&
          radar.Step(4,false,true,true) == None, "leave and restart with the saved switch off");
  std::cout << "[OK] Local radar activation, recovery, player change, preference and native restore.\n";
}

void RadarMinimapChecks() {
  using minimap::Dot;
  using minimap::View;
  constexpr int cell = 256, limit = 512 * cell;
  constexpr uint32_t color = 0xf820;
  const View view{1,7,100,200,64,80,12,24,0.5f};
  Require(view.Valid() && view.Project(6*cell,18*cell,color) == Dot{0,0,color} &&
          view.Project(150*cell-1,34*cell,color) == Dot{63,79,color},
          "first and last pixels with isometric offsets and fractional scale");
  Require(!view.Project(6*cell-1,18*cell+1,color) && !view.Project(6*cell-1,18*cell-1,color) &&
          !view.Project(134*cell,18*cell,color) && !view.Project(86*cell,98*cell,color),
          "clip negative fractions and exclusive right and bottom edges before truncation");
  const Dot first{11,13,color};
  Require(view.Project(30*cell,20*cell,color) == first &&
          view.Project(30*cell+1,20*cell,color) == first,
          "subpixel motion stays on one radar pixel");
  auto shifted = view;
  shifted.dx = -2;
  shifted.dy = -4;
  Require(shifted.Project(30*cell,20*cell,color) == Dot{4,27,color}, "signed map offsets");
  shifted.scale = 1.25f;
  Require(shifted.Project(30*cell,20*cell,color) == Dot{10,67,color}, "fractional zoom truncates");
  const View world{1,7,100,200,1024,1024,0,0,1};
  Require(world.Project(limit-1,limit-1,0) == Dot{0,1023,0} &&
          !world.Project(limit,0,color) && !world.Project(limit,limit,color) &&
          !world.Project(0,-1,color) && !world.Project(-1,0,color),
          "world boundaries and black house color");
  auto invalid = [&](auto member, auto value) {
    auto next = view;
    next.*member = value;
    Require(!next.Valid() && !next.Project(30*cell,20*cell,color), "invalid radar view rejected");
  };
  invalid(&View::epoch,0u);
  invalid(&View::house,0u);
  invalid(&View::surface,uintptr_t{0});
  invalid(&View::terrain,uintptr_t{0});
  invalid(&View::terrain,view.surface);
  for (auto side : {&View::width,&View::height})
    for (int n : {-1,0,1025}) invalid(side,n);
  for (auto offset : {&View::dx,&View::dy})
    for (int n : {-1025,1025}) invalid(offset,n);
  for (float scale : {-1.f,0.f,257.f,std::numeric_limits<float>::infinity(),
                      std::numeric_limits<float>::quiet_NaN()})
    invalid(&View::scale,scale);

  struct Unit {
    bool IsAlive;
    int Health;
    bool InLimbo, IsSinking, IsCrashing, Transporter, BeingWarpedOut, WarpingOut;
  };
  for (int bits=0; bits<256; ++bits) {
    const Unit unit{!(bits&1), (bits&2) ? 0 : 1, bool(bits&4), bool(bits&8),
                    bool(bits&16), bool(bits&32), bool(bits&64), bool(bits&128)};
    Require(minimap::Present(unit) == (bits==0), "only live, present, untransported units");
  }
  for (int bits=0; bits<32; ++bits) {
    const bool supplement = minimap::Supplement(bits&1,bits&2,bits&4,bits&8,bits&16);
    Require(supplement == ((bits&7) != 0 || (bits&24)==16),
            "hidden units and untracked obscured units supplement native radar");
  }

  minimap::Layer layer;
  std::vector<Dot> dirty;
  int refreshes = 0;
  auto refresh = [&] { ++refreshes; };
  auto update = [&](const View& next, int frame, std::vector<Dot> dots, bool rebuild) {
    const int before = refreshes;
    dirty.clear();
    auto collect = [&](const View&, std::vector<Dot>& marks) { marks = dots; };
    layer.Update(next,frame,collect,refresh,[&](Dot dot) { dirty.push_back(dot); });
    Require(refreshes == before + int(rebuild) && layer.view == next &&
            layer.frame == frame, "radar frame and refresh scope");
  };
  layer.Hide(refresh);
  Require(!refreshes, "disabled radar needs no refresh");
  update(view,10,{first},true);
  Require(dirty == std::vector<Dot>{first}, "initial show marks the first dot");
  for (int frame : {10,11,90,5000}) {
    update(view,frame,{first},false);
    Require(dirty.empty(), "pause, normal speed and fast forward preserve stable pixels");
  }
  const Dot moved{46,51,color}, other{46,51,0x7e0};
  update(view,5001,{moved},false);
  Require(dirty == std::vector<Dot>{first,moved},
          "movement restores the old pixel and dirties the new pixel");
  update(view,5001,{moved,other},false);
  Require(layer.dots == std::vector<Dot>{other} && dirty == layer.dots,
          "one pixel uses the last house color and is marked once");
  update(view,5002,{other},false);
  Require(dirty.empty() && layer.dots == std::vector<Dot>{other},
          "removing a covered unit preserves the visible pixel");
  update(view,5002,{other,other,moved},false);
  Require(layer.dots == std::vector<Dot>{moved} && dirty == layer.dots,
          "overlapping units change the visible color once");
  update(view,5002,{other,other},false);
  Require(layer.dots == std::vector<Dot>{other} && dirty == layer.dots,
          "removing the top unit reveals the survivor");
  update(view,5003,{},false);
  Require(layer.dots.empty() && dirty == std::vector<Dot>{other},
          "last disappearing unit restores terrain");
  update(view,5004,{first},false);
  update(view,15,{first},true);
  Require(dirty == std::vector<Dot>{first}, "frame rewind rebuilds even unchanged marks");
  auto change = [&](auto member) {
    auto next = layer.view;
    ++(next.*member);
    update(next,16,{moved},true);
    Require(dirty == std::vector<Dot>{moved}, "never invalidate stale coordinates on a new view");
  };
  change(&View::house);
  change(&View::epoch);
  change(&View::surface);
  change(&View::terrain);
  change(&View::width);
  change(&View::height);
  change(&View::dx);
  change(&View::dy);
  change(&View::scale);
  const int before = refreshes;
  layer.Hide(refresh);
  layer.Hide(refresh);
  Require(refreshes == before+1 && layer.view == View{} && layer.frame == -1 && layer.dots.empty(),
          "turning off twice clears once and forgets all marks");
  update(view,1,{},true);
  Require(dirty.empty(), "fresh activation cannot replay old dots");
  const Dot black{0,0,0}, edge{63,79,0};
  update(view,2,{black,edge,black,{-1,0,3},{64,0,3},{0,80,3}},false);
  Require(layer.dots == std::vector<Dot>{black,edge} && dirty == layer.dots,
          "zero is a visible color and invalid positions never reach the surface");
  update(view,3,{edge,black},false);
  Require(dirty.empty() && layer.dots == std::vector<Dot>{edge,black},
          "reordering distinct dots does not invalidate unchanged pixels");
  update(view,4,{edge,first,black},false);
  Require(dirty == std::vector<Dot>{first}, "only the new coordinate is marked");
  std::vector<Dot> many;
  for (int i = 0; i < 2048; ++i)
    many.push_back({i % 64, i / 64, uint32_t(i)});
  update(view,5,many,false);
  Require(layer.dots == many && dirty.size() == many.size(),
          "black origin persists, one edge disappears and a covered dot changes color");
  const auto old = many[625];
  many[625] = moved;
  update(view,6,many,false);
  Require(dirty == std::vector<Dot>{old,moved} && layer.dots == many,
          "one moving unit among 2048 marks only its previous and current pixels");
  std::ranges::reverse(many);
  update(view,7,many,false);
  Require(dirty.empty(), "the set of pixels survives reversed object traversal");
  update(view,8,{},false);
  Require(dirty == many && layer.dots.empty(), "bulk removal restores all pixels once");
  std::cout << "[OK] Radar minimap projection, visibility, movement, overlap, frame and surface resets.\n";
  std::cout << "[OK] Radar pixels: last color wins, clipping, reordering, two changes among 2048.\n";
}

void LiveIndexChecks() {
  struct Type {};
  struct Model : Type {};
  struct List {
    Model** Items;
    int Count, Capacity;
    bool IsInitialized;
  };
  Model a, b, c;
  Model* objects[]{&a,&b,&c};
  Model* replacement[]{&a,&a,&b};
  List live{objects,3,3,true};
  const Type* base = &c;
  Require(LiveContains(live,&c) && LiveContains(live,base),
          "both exact and base type references match live slots");
  objects[2] = &b;
  Require(!LiveContains(live,&c) && !LiveContains(live,base),
          "a cached slot must be checked even when the count and address are unchanged");
  objects[1] = &c;
  Require(LiveContains(live,&c) && LiveContains(live,base),
          "reordered types remain visible");
  live.Count = 1;
  Require(!LiveContains(live,&c), "shorter list rejects an old slot");
  live = {replacement,3,3,true};
  Require(!LiveContains(live,&c) && LiveContains(live,&b),
          "replacement arrays cannot borrow stale matches");
  for (const auto invalid : {List{nullptr,3,3,true}, List{objects,0,3,true},
                             List{objects,-1,3,true}, List{objects,3,2,true},
                             List{objects,3,3,false}, List{objects,65537,65537,true}})
    Require(!LiveContains(invalid,&a), "invalid array metadata rejected before lookup");
  Require(!LiveContains(live,static_cast<const Model*>(nullptr)), "null type is never live");
  std::vector<Model*> full(65536);
  full.back() = &b;
  live = {full.data(),65536,65536,true};
  Require(LiveContains(live,&b) && LiveContains(live,&b), "last legal slot can be cached");
  full.back() = nullptr;
  Require(!LiveContains(live,&b), "removal invalidates the last slot");
  std::vector<Model> types(4096);
  live.Count = 4096;
  for (int i = 0; i < live.Count; ++i) full[i] = &types[i];
  for (auto& t : types) Require(LiveContains(live,&t), "table collisions never drop a live type");
  for (int i = 1; i < live.Count; i += 2) full[i] = nullptr;
  for (int i = 0; i < live.Count; ++i)
    Require(LiveContains(live,&types[i]) == !(i & 1), "slot replacements after cache eviction");
  std::cout << "[OK] Hidden render and radar indexes: reorder, replacement, eviction and bounds.\n";
}

void AircraftChecks() {
  struct House {
    int id;
    unsigned allies = 0;
    bool Type = true, Defeated = false, observer = false, neutral = false, local = false;
    bool IsObserver() const { return observer; }
    bool IsNeutral() const { return neutral; }
    bool IsControlledByCurrentPlayer() const { return local; }
    bool IsAlliedWith(const House* other) const { return allies & (1u << other->id); }
  };
  House original{0}, current{1}, owner{2};
  Require(!IsRecallEnemy(&current, &current, &original) &&
          !IsRecallEnemy(&original, &current, &original) &&
          !IsRecallEnemy(&original, &original, &original), "local and original planes are protected");
  for (unsigned mask = 0; mask < 512; ++mask) {
    current.allies = (mask & 1) ? 4 : 0;
    original.allies = (mask & 2) ? 4 : 0;
    owner.allies = (mask >> 2) & 3;
    owner.neutral = mask & 16;
    owner.observer = mask & 32;
    owner.local = mask & 64;
    owner.Defeated = mask & 128;
    owner.Type = !(mask & 256);
    Require(IsRecallEnemy(&owner,&current,&original) == (mask == 0), "hostile to both players");
    Require(IsRecallEnemy(&owner,&original,&original) == ((mask & ~9u) == 0),
            "original player without takeover");
  }
  std::cout << "[OK] Enemy aircraft only, neutral transports, asymmetric alliances and takeover.\n";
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

void MovingTransportChecks() {
  using Wait = TransportWait;
  enum class M { None, Guard, Attack, Move, QMove, AttackMove, Patrol };
  for (auto m : {M::Move, M::QMove, M::AttackMove, M::Patrol})
    Require(TransportMoving(m,M::None,false,false) && TransportMoving(M::Guard,m,false,false),
            "current and queued travel missions");
  Require(!TransportMoving(M::Guard,M::None,false,false) &&
          !TransportMoving(M::Attack,M::Guard,false,false) &&
          TransportMoving(M::None,M::None,true,false) &&
          TransportMoving(M::Guard,M::None,false,true), "stationary, moving and airborne");

  Require(Wait::Passenger(false,false,true) && Wait::Passenger(false,true,true) &&
          !Wait::Passenger(true,false,true) && !Wait::Passenger(false,true,false),
          "movable troop carrier may board a landing craft unless serving passengers");
  Wait waiting;
  waiting.owner = 7;
  waiting.frame = 100;
  waiting.carriers.emplace(1, Wait::Carrier{101,10,20,0,100});
  waiting.riders.emplace(3, Wait::Rider{203});
  Require(waiting.Valid(7,100) && !waiting.Valid(8,101) && !waiting.Valid(7,99) &&
          !Wait{}.Valid(7,100), "ownership, frame rewind and inactive waits");
  waiting.started = 100;
  auto patrol = waiting;
  patrol.frame = patrol.started + Wait::max_wait - Wait::interval;
  Require(patrol.Valid(7,100 + Wait::max_wait) && !patrol.Valid(7,101 + Wait::max_wait),
          "patrol and hovering cannot extend a request indefinitely");
  auto& carrier = waiting.carriers.at(1);
  auto& rider = waiting.riders.at(3);
  const Seat preloaded{3,false,1,{11}};
  const int arrival = 100 + Wait::interval * 100;
  for (int now=100; now<=arrival; now+=Wait::interval) {
    Require(carrier.Observe(now,now,20,0) && waiting.Valid(7,now), "keep original long route");
    Require(Assign(1,{preloaded},{},false).empty() && !rider.EnRoute(now,false,false),
            "temporarily rejected entrance sends no order");
  }
  const int landing = arrival + Wait::interval;
  Require(carrier.Observe(landing,arrival,20,1) && carrier.moved==landing &&
          !carrier.Observe(landing-1,arrival,20,1), "vertical movement and frame rollback");
  const int last = landing + Wait::after_stop;
  Require(carrier.Observe(last,arrival,20,1) && !carrier.Observe(last+1,arrival,20,1),
          "stationary carrier expires after the grace period");
  const auto accepted = Assign(1,{preloaded},{{0,0,2,5,22}},false);
  Require(accepted.size()==1 && accepted[0].unit==0, "board when entrance becomes available");
  rider.Sent(1,last);
  const int receipt = last + Wait::receipt_delay;
  Wait::Tickets seats_held{{2,{102,11,100}}, {3,{103,12,100}}, {4,{104,11,101}}};
  Wait::Forget(seats_held, 100, std::unordered_set<int>{});
  Require(seats_held.size()==2 && seats_held.contains(2) && seats_held.contains(3),
          "static and moving orders preserved across groups without future receipts");
  Wait::Forget(seats_held, 101, std::unordered_set<int>{103});
  Require(seats_held.size()==1 && seats_held.contains(2), "cancel one passenger reservation");
  Wait::Forget(seats_held, 101 + Wait::max_wait, std::unordered_set<int>{});
  Require(seats_held.empty(), "no stale reservations");
  auto repeated = rider;
  repeated.reservation_only = true;
  Seat single{1,true};
  Require(repeated.EnRoute(last,true,true) && Wait::Reserve(single,1,22) &&
          Assign(2,{single},{{0,0,1,0,22},{1,0,1,1,33}},false).empty(),
          "a repeated hotkey cannot offer a reserved seat to the new selection");
  Require(rider.EnRoute(last,false,false) && rider.EnRoute(receipt-1,false,false) &&
          !rider.EnRoute(receipt,false,false), "no same-frame repeat and retry after rejection");
  for (int state=0; state<3; ++state) {
    const bool reserved = rider.EnRoute(state ? receipt : last,state==1,state==2);
    auto seat = preloaded;
    Require(reserved && Wait::Reserve(seat,accepted[0].size,accepted[0].kind) &&
            seat.space==1 && seat.used==3 && seat.aboard==std::vector<uint32_t>{11,22},
            "issued, entering and pending orders reserve volume beside existing cargo");
    const auto next = Assign(2,{seat},{{0,0,2,1,33},{1,0,1,3,44}},false);
    Require(next.size()==1 && next[0].unit==1 && !Wait::Reserve(seat,2,33) &&
            !Wait::Reserve(seat,0,33) && Wait::Reserve(seat,1,44) && !seat.space &&
            seat.used==4 && seat.aboard.size()==3 && !Wait::Reserve(seat,1,55) &&
            Assign(1,{seat},{{0,0,1,1,55}},false).empty(), "no excess reservations or overfill");
  }
  Seat empty{1,true};
  Require(Wait::Reserve(empty,1,0) && !empty.empty && !empty.space, "first reserved passenger");
  waiting.carriers.clear();
  Require(!waiting.Valid(7,last), "invalid carrier releases wait");

  enum class Code { OTHER, MEGAMISSION, MEGAMISSION_F, IDLE, SCATTER, DEPLOY, DETONATE };
  struct Address { struct { int m_ID; } Whom; };
  struct Event {
    Code Type;
    struct { Address MegaMission, MegaMission_F, Target; } Data;
  };
  Event event{};
  event.Data.MegaMission.Whom.m_ID = 101;
  event.Data.MegaMission_F.Whom.m_ID = 102;
  event.Data.Target.Whom.m_ID = 203;
  Require(!TransportOrder(event), "unrelated event payload ignored");
  Wait initial;
  initial.owner = 7;
  initial.frame = 100;
  initial.carriers = {{1,{101,5,6,0,100}}, {2,{102,7,8,0,100}}};
  initial.riders = {{3,{203,1,100}}, {4,{204,2,100}}, {5,{205}}};
  for (auto code : {Code::IDLE, Code::SCATTER, Code::DEPLOY, Code::DETONATE}) {
    auto group = initial;
    event.Type = code;
    group.TakeOver(std::unordered_set<int>{TransportOrder(event)});
    Require(group.carriers.size()==2 && group.riders.size()==2 && !group.riders.contains(3),
            "stop, scatter, deploy and detonate release only the commanded rider");
  }
  auto group = initial;
  group.TakeOver(std::unordered_set<int>{1,3,999});
  Require(group.carriers.size()==2 && group.riders.size()==3,
          "unrelated selection does not match unit keys as event IDs");
  clearing::Outgoing outgoing;
  std::array<int,128> ticks{};
  std::array<Event,128> events{};
  auto scan = [&](int tail, bool baseline) {
    std::unordered_set<int> orders;
    outgoing.Read(tail,ticks,baseline,[&](int slot) {
      if (int id = TransportOrder(events[slot])) orders.insert(id);
    });
    group.TakeOver(orders);
  };
  event.Type = Code::MEGAMISSION_F;
  events[126] = event;
  scan(127,true);
  scan(127,false);
  Require(group.carriers.size()==2 && group.riders.size()==3, "ignore old order slots");
  event.Type = Code::MEGAMISSION;
  events[127] = event;
  scan(0,false);
  Require(group.carriers.size()==1 && group.carriers.contains(2) &&
          !group.riders.contains(3) && group.riders.contains(4) && group.riders.contains(5),
          "new attack-move across queue wrap cancels only the rerouted vehicle and its rider");
  ++ticks[126];
  scan(0,false);
  Require(!group.Active() && group.carriers.empty() && !group.riders.contains(4),
          "reused formation order slot takes over remaining carrier");
  initial.riders.clear();
  Require(!initial.Valid(7,101), "no waiting after last rider disappears");
  std::cout << "[OK] Moving transport, stop grace, reservations, capacity, command takeover and reset.\n";
}

void MovingGarrisonChecks() {
  using Wait = GarrisonWait;
  using Orders = std::unordered_set<int>;
  const Wait::Identity soldier{101,11,GarrisonRole::Occupier};
  const Wait::Identity driver{102,12,GarrisonRole::Driver};
  Require(soldier != Wait::Identity{103,11,soldier.role} &&
          soldier != Wait::Identity{101,12,soldier.role} &&
          soldier != Wait::Identity{101,11,driver.role}, "changed event, type or role invalidates identity");
  Wait group;
  Require(group.Empty(), "no initial garrison requests");
  group.pending.emplace(1, Wait::Request{soldier,100,100});
  group.pending.emplace(2, Wait::Request{driver,100,100});
  auto& request = group.pending.at(1);
  const int landing = 100 + 50 * TransportWait::interval;
  for (int now = 100; now <= landing; now += TransportWait::interval)
    Require(request.Observe(now,true), "keep waiting throughout travel or parachuting");
  const int grace = landing + TransportWait::after_stop;
  auto landed = request;
  Require(landed.last_motion == landing && !landed.Observe(landing-1,true) &&
          landed.Observe(grace,false) && !landed.Observe(grace+1,false),
          "reject rewind and allow a bounded stop or landing delay");
  const int deadline = 100 + TransportWait::max_wait;
  Require(request.Observe(deadline,true) && !request.Observe(deadline+1,true),
          "continued motion cannot extend the original request deadline");
  auto cancelled = group;
  cancelled.Cancel(1);
  Require(!cancelled.Empty() && cancelled.pending.size()==1 && cancelled.pending.contains(2),
          "cancel one pending infantryman without losing the engineer");
  group.Sent(1,soldier,31,301,deadline);
  const auto& receipt = group.receipts.at(1);
  Require(!group.pending.contains(1) && group.pending.contains(2) && receipt.source == soldier &&
          receipt.target == 31 && receipt.target_event == 301 && receipt.issued == deadline,
          "accepted garrison order transfers just one request to a target receipt");
  const int acknowledgement = deadline + TransportWait::receipt_delay;
  Require(!receipt.Holds(deadline-1,true,true) && receipt.Holds(deadline,false,false) &&
          receipt.Holds(acknowledgement-1,false,false) && !receipt.Holds(acknowledgement,false,false) &&
          receipt.Holds(acknowledgement,true,false) && receipt.Holds(acknowledgement,false,true),
          "queued and entering soldiers reserve beyond the acknowledgement window");
  auto timeout = group;
  timeout.Prune(deadline,Orders{});
  Require(timeout.pending.contains(2) && timeout.receipts.contains(1), "inclusive request deadline");
  timeout.Prune(deadline+1,Orders{});
  Require(timeout.pending.empty() && !timeout.Empty(), "receipt has its own lifetime");
  timeout.Prune(deadline+TransportWait::max_wait,Orders{});
  Require(timeout.receipts.contains(1), "inclusive reservation deadline");
  timeout.Prune(deadline+TransportWait::max_wait+1,Orders{});
  Require(timeout.Empty(), "expired reservations release capacity");
  auto rewind = group;
  rewind.Prune(99,Orders{});
  Require(rewind.Empty(), "discard future requests and receipts on frame reset");
  auto takeover = group;
  takeover.Prune(deadline,Orders{1,2,301});
  Require(takeover.pending.contains(2) && takeover.receipts.contains(1),
          "unit IDs and target event IDs are not source commands");
  takeover.Prune(deadline,Orders{driver.event});
  Require(takeover.pending.empty() && takeover.receipts.contains(1),
          "new movement overrides only the commanded pending unit");
  takeover.Prune(deadline,Orders{soldier.event});
  Require(takeover.Empty(), "stop releases an in-flight reservation");
  group.Sent(1,soldier,32,302,deadline);
  Require(group.receipts.size()==1 && group.receipts.at(1).target==32 &&
          group.receipts.at(1).target_event==302, "retarget without double reservation");
  group.Cancel(1);
  group.Cancel(2);
  Require(group.Empty(), "explicit cancellation clears pending and sent orders");

  Seat house{3,true}, car{1,true};
  Wait::Reserve(house,0);
  Wait::Reserve(house,-1);
  Require(house.space==3 && house.empty, "ignore invalid reservation counts");
  Wait::Reserve(house,2);
  const auto spread = Assign(1,{house,{2,true}},{{0,0,1,1},{0,1,1,9}},true);
  Require(!house.empty && house.space==1 && spread.size()==1 && spread[0].seat==1,
          "new arrivals prefer an empty house over one with soldiers en route");
  Require(Assign(2,{house},{{0,0,1,1},{1,0,1,2}},true).size()==1,
          "only unreserved building capacity remains available");
  Wait::Reserve(car,1);
  Wait::Reserve(house,2);
  Require(!car.empty && car.space==0 && house.space==0 &&
          Assign(2,{house,car},{{0,0,1,1},{1,1,1,1}},true).empty(),
          "no duplicate driver or negative building capacity");
  std::cout << "[OK] Moving garrison, landing grace, command takeover, reservations and expiry.\n";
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
  RadarChecks();
  RadarMinimapChecks();
  LiveIndexChecks();
  AircraftChecks();
  SaleChecks();
  TransportChecks();
  MovingTransportChecks();
  MovingGarrisonChecks();
  DriverChecks();
  GarrisonChecks();
  BoardingChecks();
  States();
  MineralRecovery();
  Repair();
  LookupStress();
}
