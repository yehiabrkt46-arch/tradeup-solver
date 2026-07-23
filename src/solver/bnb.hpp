#pragma once
#include <atomic>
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
//
// ev_hint/roi_hint are optional shared monotone-rising floor hints (see
// solve.cpp): the prune check uses max(board.floor(), hint) as the effective
// floor. Pass nullptr (default) for the single-board / no-sharing case.
void bnb_solve_split(const Snapshot& s, const Split& split, TopK& ev_board,
                     TopK& roi_board, SolveStats& stats, uint64_t node_budget = 0,
                     std::atomic<double>* ev_hint = nullptr,
                     std::atomic<double>* roi_hint = nullptr);

} // namespace tus
