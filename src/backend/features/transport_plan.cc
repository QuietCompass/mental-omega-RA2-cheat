#include "backend/features/support_plan.h"

#include <array>
#include <deque>
#include <map>

namespace yrtr::backend::features::support {
namespace {

// One unit of flow is one passenger of a fixed size. Compare criteria in
// order, so even a long walk cannot silently override a better composition.
using Cost = std::array<int64_t, 4>;  // selection share, kind balance, fill, distance

// Marginal cost of increasing n*n/weight. Equal carriers converge on equal
// counts; a carrier with twice the capacity can take twice the same kind.
int64_t Marginal(int64_t n, int64_t weight, int step = 1) {
  return (2*n + step) * 1'000'000 / weight;
}

struct Link { int from, index; };
class Matching {
 public:
  int Node() {
    graph_.emplace_back();
    return static_cast<int>(graph_.size()) - 1;
  }
  Link Connect(int from, int to, Cost cost = {}) {
    const int i = static_cast<int>(graph_[from].size());
    const int j = static_cast<int>(graph_[to].size());
    graph_[from].push_back({to,j,true,cost});
    for (auto& part : cost) part = -part;
    graph_[to].push_back({from,i,false,cost});
    return {from,i};
  }
  bool Used(Link link) const { return !graph_[link.from][link.index].open; }

  // Reverse arcs let a later, more constrained passenger take an earlier
  // passenger's place. Nothing is sent to the game until matching is done.
  void Solve(int source, int sink, int limit) {
    std::vector<Cost> best(graph_.size());
    std::vector<Link> via(graph_.size());
    std::vector<char> queued(graph_.size());
    std::deque<int> queue;
    while (limit-- > 0) {
      std::ranges::fill(via, Link{-1,-1});
      queue.push_back(source);
      while (!queue.empty()) {
        const int u = queue.front();
        queue.pop_front();
        queued[u] = false;
        for (int i = 0; i < std::ssize(graph_[u]); ++i) {
          const auto& edge = graph_[u][i];
          const int v = edge.to;
          if (!edge.open || v == source) continue;
          Cost price = best[u];
          for (size_t j = 0; j < price.size(); ++j) price[j] += edge.cost[j];
          if (via[v].from >= 0 && price >= best[v]) continue;
          best[v] = price;
          via[v] = {u,i};
          if (!queued[v] && v != sink) {
            queued[v] = true;
            queue.push_back(v);
          }
        }
      }
      if (via[sink].from < 0) break;
      for (int v = sink; v != source;) {
        const auto [u,i] = via[v];
        auto& edge = graph_[u][i];
        edge.open = false;
        graph_[v][edge.reverse].open = true;
        v = u;
      }
    }
  }
 private:
  struct Edge { int to, reverse; bool open; Cost cost; };
  std::vector<std::vector<Edge>> graph_;
};

struct Batch {
  int demand = 0, quota = 0;
  std::vector<Choice> links;
};

void LoadBatch(int size, const Batch& batch, int limit, std::vector<Seat>& seats,
               std::vector<char>& taken, std::vector<Choice>& orders) {
  if (!limit) return;
  Matching match;
  const int source = match.Node(), sink = match.Node();
  struct Kind { int node = -1, count = 0, existing = 0; bool shared = true; };
  struct Carrier { int node = -1, count = 0; };
  struct Bin {
    int count = 0, existing = 0, node = -1, slots = 0, assigned = 0;
    Kind* kind = nullptr;
  };
  struct Pair { const Choice* item; Bin* bin; Link link{-1,-1}; };
  std::map<uint32_t, Kind> kinds;
  std::map<std::pair<int,uint32_t>, Bin> bins;
  std::vector<Carrier> carriers(seats.size());
  std::vector<int> people(taken.size(), -1);
  std::vector<Pair> pairs;
  pairs.reserve(batch.links.size());
  for (const auto& c : batch.links) {
    const auto& seat = seats[c.seat];
    if (taken[c.unit] || seat.space < size) continue;
    auto& kind = kinds[c.kind];
    if (kind.node == -1) kind.node = match.Node();
    if (people[c.unit] == -1) {
      people[c.unit] = 0;
      ++kind.count;
    }
    auto& carrier = carriers[c.seat];
    if (carrier.node == -1) carrier.node = match.Node();
    ++carrier.count;
    auto& bin = bins[{c.seat,c.kind}];
    if (!bin.kind) {
      bin.kind = &kind;
      bin.existing = static_cast<int>(std::ranges::count(seat.aboard, c.kind));
      kind.existing += bin.existing;
    }
    ++bin.count;
    pairs.push_back({&c,&bin});
  }
  // BoardSelected contributes exactly one edge per compatible pair. If all
  // members of a kind have the same destinations, solve for counts instead
  // of expanding every passenger. Bind actual members by distance below.
  for (const auto& [key,bin] : bins)
    if (bin.count != bin.kind->count) bin.kind->shared = false;
  for (const auto& [id,kind] : kinds) {
    for (int i=0; i<std::min(kind.count,limit); ++i)
      match.Connect(source,kind.node,{Marginal(kind.existing+i,kind.count),0,0,0});
  }
  for (auto& pair : pairs) {
    const auto& c = *pair.item;
    auto& bin = *pair.bin;
    const auto& kind = *bin.kind;
    const auto& seat = seats[c.seat];
    if (!kind.shared) {
      // Different native Enter results require an individual unit edge.
      int& person = people[c.unit];
      if (!person) {
        person = match.Node();
        match.Connect(kind.node, person);
      }
      if (bin.node < 0) bin.node = match.Node();
      pair.link = match.Connect(person,bin.node,{0,0,0,c.distance});
    }
    if (bin.slots >= std::min(seat.space/size,limit)) continue;
    // Spread each kind first. A partially occupied carrier can still lack
    // this bulky kind even when its total occupied volume is already higher.
    // The first member costs zero so distinct kinds also spread by fill.
    const auto balance = Marginal(bin.existing + bin.slots, seat.space + seat.used, 0);
    ++bin.slots;
    const int dest = carriers[c.seat].node;
    if (kind.shared)
      pair.link = match.Connect(kind.node,dest,{0,balance,0,c.distance});
    else
      match.Connect(bin.node,dest,{0,balance,0,0});
  }
  for (int j=0; j<std::ssize(seats); ++j) {
    const auto& seat = seats[j];
    const int slots = std::min({carriers[j].count,seat.space/size,limit});
    for (int i=0; i<slots; ++i)
      match.Connect(carriers[j].node,sink,
                    {0,0,Marginal(seat.used+i*size,seat.space+seat.used,size),0});
  }
  match.Solve(source,sink,limit);
  for (const auto& p : pairs)
    if (p.bin->kind->shared && p.link.from >= 0 && match.Used(p.link))
      ++p.bin->assigned;
  for (const auto& pair : pairs) {
    const auto& c = *pair.item;
    if (taken[c.unit]) continue;
    if (pair.bin->kind->shared) {
      if (!pair.bin->assigned) continue;
      --pair.bin->assigned;
    } else if (!match.Used(pair.link)) continue;
    auto& seat = seats[c.seat];
    seat.space -= size;
    seat.used += size;
    seat.aboard.push_back(c.kind);
    taken[c.unit] = true;
    orders.push_back(c);
  }
}

}  // namespace

std::vector<Choice> PlanTransport(int units, std::vector<Seat> seats,
                                  std::vector<Choice> choices, int limit) {
  if (units <= 0 || limit <= 0 || choices.empty()) return {};
  std::map<int,Batch,std::greater<int>> batches;
  std::vector<char> seen(units), usable(seats.size());
  int64_t free = 0;
  for (const auto& c : choices) {
    if (c.unit < 0 || c.unit >= units || c.seat < 0 || c.seat >= std::ssize(seats) ||
        c.size <= 0 || c.size > seats[c.seat].space) continue;
    auto& batch = batches[c.size];
    batch.links.push_back(c);
    if (!seen[c.unit]) { seen[c.unit] = true; ++batch.demand; }
    if (!usable[c.seat]) { usable[c.seat] = true; free += seats[c.seat].space; }
  }

  // Reserve a proportional share for each passenger size before placing
  // bulky units. An unused reservation can be reclaimed in the final pass.
  for (int n=0; n<limit && free>0; ++n) {
    auto best = batches.end();
    for (auto it=batches.begin(); it!=batches.end(); ++it) {
      const auto& b = it->second;
      if (it->first > free || b.quota >= b.demand) continue;
      if (best == batches.end() || Marginal(b.quota,b.demand) <
          Marginal(best->second.quota,best->second.demand)) best = it;
    }
    if (best == batches.end()) break;
    free -= best->first;
    ++best->second.quota;
  }
  for (auto& [size,batch] : batches)
    std::ranges::stable_sort(batch.links, {}, &Choice::distance);
  std::vector<Choice> orders;
  std::vector<char> taken(units);
  for (const auto& [size,batch] : batches)
    LoadBatch(size,batch,batch.quota,seats,taken,orders);
  for (const auto& [size,batch] : batches) {
    const int remaining = limit - static_cast<int>(orders.size());
    if (!remaining) break;
    if (batch.quota < batch.demand)
      LoadBatch(size,batch,remaining,seats,taken,orders);
  }
  return orders;
}
}  // namespace yrtr::backend::features::support
