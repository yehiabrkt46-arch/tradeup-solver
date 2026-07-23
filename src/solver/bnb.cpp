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
#include <cmath>
#include <numeric>
#include "kernel/eval.hpp"
#include "kernel/floatmath.hpp"
#include "solver/dpbound.hpp"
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

    // M5 DP-grid completion bound (see dpbound.hpp/.cpp). dp_B == 0 disables
    // it entirely (M2 bound only, byte-for-byte the pre-M5 behavior).
    int dp_B = 0;
    double dp_delta = 0.0;
    double dp_trigger = 0.25;                   // see near_margin() below
    std::vector<char> pool_has_dp;              // per pool: full DpCube built?
    std::vector<DpCube> pool_cube;               // valid only where pool_has_dp[p]
    // suffix_S[p] = combined bound (min-plus convolved) for pools p+1..end,
    // at their full `need` (i.e. committed to filling every later pool).
    // suffix_S[np-1] is never read: dfs special-cases the last pool as
    // C = R directly (no later pools => nothing to convolve with; see the
    // "last pool: S = identity element -> C[.] = R[.]" note in dfs()).
    std::vector<std::vector<int64_t>> suffix_S;
    // Reused per-node scratch buffers for the DP check (avoids a heap
    // allocation in dp_row/minplus_conv_optimistic on every single dfs node
    // that reaches the gate -- measured as a large share of the always-on
    // M5 slowdown; see near_margin()/dp_trigger above for the gate itself).
    std::vector<int64_t> dp_scratch_R;
    std::vector<int64_t> dp_scratch_C;
};

// Should the (expensive, O(B^2)-per-node) DP-grid check run at this node?
// Only meaningful once the M2 bound has already failed to prune (i.e. at
// least one of profit_ub >= ev_floor or roi_ub >= roi_floor holds -- that is
// what "not pruned" means). We only look at margin on the metric(s) that
// are ACTUALLY keeping the node alive (ub >= floor): a metric that already
// failed (ub < floor) has no bearing on whether DP might additionally push
// the other, still-passing metric below its floor, and folding it into an
// unconditional two-sided comparison would make dp_trigger=0 sometimes still
// trigger (whenever the failing metric's own margin happens to be negative
// enough), breaking the intended "0 = never, huge = always" contract.
//
// EXACTNESS: this function only decides whether to attempt an extra prune;
// returning false just means "run fewer prune attempts this node," which can
// never discard a true top-K row (see the dp_trigger doc comment on
// bnb_solve_split in bnb.hpp) -- it can only make the search do more
// (unnecessary) work, never produce a wrong answer.
bool near_margin(double profit_ub, double ev_floor, double roi_ub, double roi_floor,
                 double dp_trigger) {
    bool near = false;
    if (profit_ub >= ev_floor) {
        near = near || (profit_ub - ev_floor) < dp_trigger * std::max(1.0, std::fabs(ev_floor));
    }
    if (roi_ub >= roi_floor) {
        near = near || (roi_ub - roi_floor) < dp_trigger * std::max(0.01, std::fabs(roi_floor));
    }
    return near;
}

// Row for pool q at (idx=0, k=need) -- i.e. "commit to filling this pool
// entirely" -- used only when building suffix_S. Real DP row when the pool
// has a cube; otherwise the M2-style pseudo-row fallback (cheapest-k cost
// spread across every bucket its [need*sfx_min_norm, need*sfx_max_norm]
// interval touches).
std::vector<int64_t> full_need_row(const Ctx& c, size_t q) {
    const Pool& pq = c.pools[q];
    if (c.pool_has_dp[q]) return dp_row(c.pool_cube[q], 0, pq.need);
    return dp_pseudo_row(pq.cheapest_from(0, pq.need), pq.need * pq.sfx_min_norm[0],
                         pq.need * pq.sfx_max_norm[0], c.dp_delta, c.dp_B);
}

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

    // M5: second-line DP-grid completion bound. Only reached when M2 did NOT
    // prune. R is this pool's own bucketed row at the current (idx, k); C
    // folds in every later pool's precomputed suffix bound S[pool_i] via the
    // same optimistic (widen-both-buckets) min-plus convolution used to build
    // the D cubes themselves -- see dpbound.cpp for the admissibility proof.
    // Last pool: there is no later-pool suffix to convolve with (S would be
    // the identity element), so C = R directly rather than going through a
    // generic conv-with-identity call (which would needlessly widen by one
    // bucket for no reason -- see dpbound_test's pinned note on this).
    if (c.dp_B > 0 && near_margin(profit_ub, ev_floor, roi_ub, roi_floor, c.dp_trigger)) {
        std::vector<int64_t>& R = c.dp_scratch_R;
        if (c.pool_has_dp[pool_i]) {
            dp_row_into(c.pool_cube[pool_i], static_cast<int>(idx), remaining_here, R);
        } else {
            dp_pseudo_row_into(p.cheapest_from(idx, remaining_here),
                               remaining_here * p.sfx_min_norm[idx],
                               remaining_here * p.sfx_max_norm[idx], c.dp_delta, c.dp_B, R);
        }
        const std::vector<int64_t>* C = &R;
        if (pool_i + 1 != c.pools.size()) {
            minplus_conv_optimistic_into(R, c.suffix_S[pool_i], c.dp_B, c.dp_scratch_C);
            C = &c.dp_scratch_C;
        }
        const DpBoundResult dp = dp_bound_at(*C, norm_sum, c.dp_delta, c.total_slots, cost, c.steps);
        if (dp.profit_ub < ev_floor && dp.roi_ub < roi_floor) {
            ++c.stats.dp_pruned;
            ++c.stats.pruned;
            return;
        }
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
                     std::atomic<double>* ev_hint, std::atomic<double>* roi_hint,
                     int dp_buckets, int64_t dp_state_cap, double dp_trigger) {
    Ctx c{s, split, {}, {}, ev_board, roi_board, stats, node_budget};
    c.ev_hint = ev_hint;
    c.roi_hint = roi_hint;
    c.dp_trigger = dp_trigger;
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

    // M5: build the DP-grid completion bound machinery, once per split,
    // before any dfs() call touches it (read-only afterward -- safe to share
    // across threads exactly like the M2 later_cost/later_norm_* arrays).
    if (dp_buckets > 0 && np > 0) {
        c.dp_B = dp_buckets;
        // max_possible_norm_sum = total_slots * 1.0 (every norm in [0,1]).
        c.dp_delta = static_cast<double>(c.total_slots) / static_cast<double>(dp_buckets);
        c.pool_has_dp.assign(np, 0);
        c.pool_cube.resize(np);

        // Memory guard: states = n*(need+1)*B per pool, dp_state_cap total.
        // Greedily grant full DP cubes largest-first until the cap is spent;
        // the remaining pools fall back to the M2-style pseudo-row (still
        // combinable via minplus_conv_optimistic, see full_need_row above).
        std::vector<size_t> order(np);
        std::iota(order.begin(), order.end(), size_t{0});
        std::vector<int64_t> states(np);
        for (size_t p = 0; p < np; ++p) {
            states[p] = static_cast<int64_t>(c.pools[p].items.size()) *
                       (c.pools[p].need + 1) * dp_buckets;
        }
        std::sort(order.begin(), order.end(),
                 [&](size_t a, size_t b) { return states[a] > states[b]; });
        int64_t budget = dp_state_cap;
        for (size_t p : order) {
            if (states[p] <= budget) {
                const Pool& pool = c.pools[p];
                std::vector<int64_t> price(pool.items.size());
                for (size_t i = 0; i < pool.items.size(); ++i)
                    price[i] = pool.items[i]->price_cents;
                c.pool_cube[p] =
                    build_dp_cube(price, pool.norm, pool.need, dp_buckets, c.dp_delta);
                c.pool_has_dp[p] = 1;
                budget -= states[p];
            }
        }

        // suffix_S[p] = pools {p+1..np-1} combined at their full `need`.
        // suffix_S[np-1] is left empty and never read (dfs special-cases the
        // last pool as C = R directly).
        c.suffix_S.assign(np, {});
        if (np >= 2) {
            c.suffix_S[np - 2] = full_need_row(c, np - 1);
            for (size_t p = np - 2; p-- > 0;) {
                c.suffix_S[p] =
                    minplus_conv_optimistic(full_need_row(c, p + 1), c.suffix_S[p + 1], dp_buckets);
            }
        }
    }

    c.steps = build_evsteps(s, split.parts);
    c.combo.reserve(static_cast<size_t>(c.total_slots));
    dfs(c, 0, 0, 0, 0, 0.0);
}

} // namespace tus
