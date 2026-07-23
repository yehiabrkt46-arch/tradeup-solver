// ADMISSIBILITY: cost_lb takes the k cheapest remaining items (price-sorted pool
// => next k in order); no completion is cheaper. nd bounds assume every open slot
// could take the best/worst remaining normalized float — a superset of achievable
// nd. ev_ub maximizes EV over that superset. Hence profit_ub/roi_ub are true upper
// bounds, and pruning only when BOTH boards cannot improve never discards a true
// top-K member. Exactness is proven empirically by brute-force equivalence tests.
// Pruning uses STRICT < against board floors: a bound exactly equal to a floor may
// still hide an equal-key leaf that wins the lexicographic tie-break.
#include "solver/bnb.hpp"
#include <algorithm>
#include "kernel/eval.hpp"
#include "kernel/floatmath.hpp"
#include "solver/evsteps.hpp"

namespace tus {

namespace {

struct Pool {
    std::vector<const Listing*> items;  // sorted by (price, id)
    std::vector<int64_t> price_prefix;  // price_prefix[i] = sum of first i prices
    std::vector<double> norm;           // normalized float per item
    std::vector<double> sfx_min_norm;   // suffix min of norm (size n+1)
    std::vector<double> sfx_max_norm;   // suffix max of norm (size n+1)
    int need = 0;

    int64_t cheapest_from(size_t i, int k) const { // sum of next k prices from i
        return price_prefix[i + static_cast<size_t>(k)] - price_prefix[i];
    }
};

struct Ctx {
    const Snapshot& s;
    const Split& split;
    std::vector<Pool> pools;
    EvSteps steps;
    TopK& ev_board;
    TopK& roi_board;
    SolveStats& stats;
    uint64_t node_budget;
    int total_slots = 0;
    std::vector<const Listing*> combo;
    std::vector<int64_t> later_cost;    // [p] = sum over q>p of pools[q] first-need cheapest
    std::vector<double> later_norm_min; // [p] = sum over q>p of need_q * min-norm(q)
    std::vector<double> later_norm_max;
    // Shared cross-worker floor hints (nullptr when not sharing). See CAS-max
    // comment near cas_max_into() below for the monotonicity safety argument.
    std::atomic<double>* ev_hint = nullptr;
    std::atomic<double>* roi_hint = nullptr;
};

// Raises target to val if val is higher, via a lock-free CAS-max loop. Safe to
// call from multiple threads concurrently; only ever raises the shared value
// (never lowers it), so a racing reader that loads a stale (lower) hint just
// prunes against a weaker-than-necessary floor for that one check — pruning
// with a floor that is too LOW can never discard a true top-K row, only
// under-prune (do a little extra work). It can never cause an incorrect
// result. val itself is always an actually-achieved board floor (a k-th-best
// key among rows already found), so it is always a safe lower bound on the
// eventual global top-K threshold once every worker's rows are merged.
void cas_max_into(std::atomic<double>& target, double val) {
    double cur = target.load(std::memory_order_relaxed);
    while (val > cur &&
           !target.compare_exchange_weak(cur, val, std::memory_order_relaxed,
                                          std::memory_order_relaxed)) {
        // cur is refreshed with the latest value on failure; retry.
    }
}

void offer_leaf(Ctx& c) {
    ++c.stats.leaves;
    auto r = evaluate(c.s, c.combo);
    if (!r) return;
    Row row;
    row.result = *r;
    row.split = c.split.parts;
    for (const Listing* l : c.combo) row.listing_ids.push_back(l->id);
    std::sort(row.listing_ids.begin(), row.listing_ids.end());
    Row ev_row = row;
    ev_row.key = r->profit_cents;
    c.ev_board.offer(std::move(ev_row));
    row.key = r->roi;
    c.roi_board.offer(std::move(row));
    if (c.ev_hint) cas_max_into(*c.ev_hint, c.ev_board.floor());
    if (c.roi_hint) cas_max_into(*c.roi_hint, c.roi_board.floor());
}

void dfs(Ctx& c, size_t pool_i, size_t idx, int taken, int64_t cost, double norm_sum) {
    if (c.node_budget && c.stats.nodes >= c.node_budget) {
        c.stats.capped = true;
        return;
    }
    ++c.stats.nodes;

    const Pool& p = c.pools[pool_i];
    const int remaining_here = p.need - taken;

    if (remaining_here == 0) {
        if (pool_i + 1 == c.pools.size()) {
            offer_leaf(c);
            return;
        }
        dfs(c, pool_i + 1, 0, 0, cost, norm_sum);
        return;
    }

    if (idx + static_cast<size_t>(remaining_here) > p.items.size()) return; // infeasible

    const int64_t cost_lb = cost + p.cheapest_from(idx, remaining_here) + c.later_cost[pool_i];
    const double nd_lo = (norm_sum + remaining_here * p.sfx_min_norm[idx] +
                          c.later_norm_min[pool_i]) / c.total_slots;
    const double nd_hi = (norm_sum + remaining_here * p.sfx_max_norm[idx] +
                          c.later_norm_max[pool_i]) / c.total_slots;
    const double ev_ub = c.steps.max_in(nd_lo, nd_hi);
    const double profit_ub = ev_ub - static_cast<double>(cost_lb);
    const double roi_ub = ev_ub / static_cast<double>(cost_lb) - 1.0;
    double ev_floor = c.ev_board.floor();
    if (c.ev_hint) ev_floor = std::max(ev_floor, c.ev_hint->load(std::memory_order_relaxed));
    double roi_floor = c.roi_board.floor();
    if (c.roi_hint) roi_floor = std::max(roi_floor, c.roi_hint->load(std::memory_order_relaxed));
    if (profit_ub < ev_floor && roi_ub < roi_floor) {
        ++c.stats.pruned;
        return;
    }

    // take items[idx]
    c.combo.push_back(p.items[idx]);
    dfs(c, pool_i, idx + 1, taken + 1, cost + p.items[idx]->price_cents, norm_sum + p.norm[idx]);
    c.combo.pop_back();
    // skip items[idx]
    dfs(c, pool_i, idx + 1, taken, cost, norm_sum);
}

} // namespace

void bnb_solve_split(const Snapshot& s, const Split& split, TopK& ev_board,
                     TopK& roi_board, SolveStats& stats, uint64_t node_budget,
                     std::atomic<double>* ev_hint, std::atomic<double>* roi_hint) {
    Ctx c{s, split, {}, {}, ev_board, roi_board, stats, node_budget};
    c.ev_hint = ev_hint;
    c.roi_hint = roi_hint;
    for (const auto& [col, cnt] : split.parts) {
        auto it = s.listings_by_col.find(col);
        if (it == s.listings_by_col.end() ||
            static_cast<int>(it->second.size()) < cnt) return; // infeasible split
        auto oit = s.outcomes_by_col.find(col);
        if (oit == s.outcomes_by_col.end() || oit->second.empty()) return; // invalid
        Pool p;
        p.items = it->second;
        std::sort(p.items.begin(), p.items.end(), [](const Listing* a, const Listing* b) {
            return a->price_cents != b->price_cents ? a->price_cents < b->price_cents
                                                    : a->id < b->id;
        });
        p.need = cnt;
        p.price_prefix.assign(p.items.size() + 1, 0);
        p.norm.resize(p.items.size());
        for (size_t i = 0; i < p.items.size(); ++i) {
            p.price_prefix[i + 1] = p.price_prefix[i] + p.items[i]->price_cents;
            p.norm[i] = normalized(*s.skin_by_id.at(p.items[i]->skin), p.items[i]->float_value);
        }
        p.sfx_min_norm.assign(p.items.size() + 1, 1.0);
        p.sfx_max_norm.assign(p.items.size() + 1, 0.0);
        for (size_t i = p.items.size(); i-- > 0;) {
            p.sfx_min_norm[i] = std::min(p.norm[i], p.sfx_min_norm[i + 1]);
            p.sfx_max_norm[i] = std::max(p.norm[i], p.sfx_max_norm[i + 1]);
        }
        c.total_slots += cnt;
        c.pools.push_back(std::move(p));
    }

    const size_t np = c.pools.size();
    c.later_cost.assign(np, 0);
    c.later_norm_min.assign(np, 0.0);
    c.later_norm_max.assign(np, 0.0);
    for (size_t p = np; p-- > 0;) {
        if (p + 1 < np) {
            const Pool& q = c.pools[p + 1];
            c.later_cost[p] = c.later_cost[p + 1] + q.cheapest_from(0, q.need);
            c.later_norm_min[p] = c.later_norm_min[p + 1] + q.need * q.sfx_min_norm[0];
            c.later_norm_max[p] = c.later_norm_max[p + 1] + q.need * q.sfx_max_norm[0];
        }
    }

    c.steps = build_evsteps(s, split.parts);
    c.combo.reserve(static_cast<size_t>(c.total_slots));
    dfs(c, 0, 0, 0, 0, 0.0);
}

} // namespace tus
