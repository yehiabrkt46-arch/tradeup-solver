#pragma once
#include "solver/bnb.hpp"
#include "solver/splits.hpp"

namespace tus {

struct Options {
    size_t top_k = 200;
    int max_collections = 3;
    int n_slots = kSlots;
    uint64_t node_budget_per_split = 0; // 0 = unlimited (fully exact)
};

struct Boards {
    std::vector<Row> by_ev;
    std::vector<Row> by_roi;
    SolveStats stats;                  // aggregated over all splits
    size_t splits_total = 0;
    std::vector<size_t> capped_splits; // enumeration-order indices (honesty guard)
};

Boards solve(const Snapshot& s, const Options& opt);

} // namespace tus
