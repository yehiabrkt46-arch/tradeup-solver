#pragma once
#include <atomic>
#include "solver/brute.hpp" // Split
#include "solver/topk.hpp"

namespace tus {

struct SolveStats {
    uint64_t nodes = 0;
    uint64_t leaves = 0;
    uint64_t pruned = 0;
    uint64_t dp_pruned = 0; // subset of `pruned` caused specifically by the DP-grid bound (M5)
    bool capped = false; // honesty guard: node_budget was hit -> NOT exact
};

// Exact search over one split. node_budget 0 = unlimited (fully exact).
//
// ev_hint/roi_hint are optional shared monotone-rising floor hints (see
// solve.cpp): the prune check uses max(board.floor(), hint) as the effective
// floor. Pass nullptr (default) for the single-board / no-sharing case.
//
// dp_buckets > 0 enables the M5 DP-grid completion bound as a second-line
// check after the M2 bound fails to prune (see dpbound.hpp/.cpp for the
// admissibility argument). dp_state_cap bounds total per-split DP memory
// (n*(need+1)*B int64 per pool, summed); pools that don't fit fall back to
// an M2-style pseudo-row so the combined bound still mixes DP and non-DP
// pools correctly.
//
// dp_trigger gates WHEN the (expensive, O(B^2)-per-node) DP check runs: only
// when the M2 bound is already "close" to a board floor on the metric that
// kept the node alive -- see the near_margin() comment in bnb.cpp for the
// exact condition and why gating can never affect exactness (it only ever
// SKIPS a prune opportunity; skipping can never discard a true top-K row,
// only under-prune). dp_trigger=0 never triggers (equivalent to dp_buckets=0
// at the per-node level, though DP cubes/suffix rows are still built up
// front); a very large dp_trigger (e.g. 1e9) always triggers (the pre-gating
// "always-on" M5 behavior).
void bnb_solve_split(const Snapshot& s, const Split& split, TopK& ev_board,
                     TopK& roi_board, SolveStats& stats, uint64_t node_budget = 0,
                     std::atomic<double>* ev_hint = nullptr,
                     std::atomic<double>* roi_hint = nullptr,
                     int dp_buckets = 0, int64_t dp_state_cap = 64000000,
                     double dp_trigger = 0.25);

} // namespace tus
