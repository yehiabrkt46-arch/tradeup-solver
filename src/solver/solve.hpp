#pragma once
#include "solver/bnb.hpp"
#include "solver/splits.hpp"

namespace tus {

struct Options {
    size_t top_k = 200;
    int max_collections = 3;
    int n_slots = kSlots;
    uint64_t node_budget_per_split = 0; // 0 = unlimited (fully exact)
    bool warm_start_enabled = true;     // seed boards with cheapest leaf per split first
    int threads = 1;                    // split-level worker count (see solve.cpp)
    int dp_buckets = 0;                 // 0 = off; M5 DP-grid completion bound bucket count
    int64_t dp_state_cap = 64000000;    // per-split memory guard for DP cubes (see bnb.hpp)
    double dp_trigger = 0.25;           // M5: per-node margin gate for the DP check (see bnb.hpp)
};

struct Boards {
    std::vector<Row> by_ev;
    std::vector<Row> by_roi;
    SolveStats stats;                  // aggregated over all splits
    size_t splits_total = 0;
    std::vector<size_t> capped_splits; // enumeration-order indices (honesty guard)
};

// Offer the cheapest feasible combo of every split to both boards before any
// search runs, raising the floors so pruning starts against realistic bounds.
// Skips infeasible splits exactly like bnb_solve_split does (missing
// collection, too few listings, empty outcomes). Never changes final results.
void warm_start(const Snapshot& s, const std::vector<Split>& splits, TopK& ev_board,
                TopK& roi_board);

Boards solve(const Snapshot& s, const Options& opt);

} // namespace tus
