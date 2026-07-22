#pragma once
#include "core/types.hpp"
#include "solver/topk.hpp"

namespace tus {

struct Split {
    std::vector<std::pair<ColId, int>> parts; // (collection, count), counts sum to n
};

// Exhaustive reference: every combination of `count` listings per collection.
// Small instances only (tests + verify mode). Offers every combo to both boards.
void brute_solve_split(const Snapshot& s, const Split& split,
                       TopK& ev_board, TopK& roi_board);

} // namespace tus
