#pragma once
#include <cstdint>
#include <vector>
#include "core/types.hpp"
#include "solver/bp_topk.hpp"

namespace tus {

struct BpOptions {
    size_t top_k = 200;
    // Per top-level partition (see blueprint.cpp: partitioned by the smallest
    // input-skin id in the composition), mirroring Options::node_budget_per_split.
    // 0 = unlimited (fully exact). Counts band-combo ("fill") evaluations.
    uint64_t node_budget = 0;
    int threads = 1;
};

struct BpStats {
    uint64_t eligible_skins = 0;
    uint64_t compositions = 0; // distinct (skin,count) compositions visited
    uint64_t fills = 0;        // composition x band-combo evaluations
    bool capped = false;       // honesty guard: node_budget was hit somewhere -> NOT exact
};

struct BpBoards {
    std::vector<BpRow> by_floor_profit;
    std::vector<BpRow> by_floor_roi;
    BpStats stats;
};

// Exact search over every composition of <= snapshot.max_distinct distinct
// input skins (positive counts summing to snapshot.slots; skins may span
// collections -- outcome probabilities weight by per-collection slot counts
// exactly like kernel/eval.hpp::evaluate()) x every combination of one
// candidate band per distinct skin. Dual top-K boards keyed by floor profit
// and floor ROI, deduped to the single best fill per composition.
BpBoards blueprint_solve(const Snapshot& s, const BpOptions& opt);

} // namespace tus
