#pragma once
#include "solver/brute.hpp" // Split
#include "solver/topk.hpp"

namespace tus {

struct SolveStats {
    uint64_t nodes = 0;
    uint64_t leaves = 0;
    uint64_t pruned = 0;
    bool capped = false; // honesty guard: node_budget was hit -> NOT exact
};

// Exact search over one split. node_budget 0 = unlimited (fully exact).
void bnb_solve_split(const Snapshot& s, const Split& split, TopK& ev_board,
                     TopK& roi_board, SolveStats& stats, uint64_t node_budget = 0);

} // namespace tus
