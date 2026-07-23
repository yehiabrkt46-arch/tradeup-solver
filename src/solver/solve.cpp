#include "solver/solve.hpp"
#include <algorithm>
#include "kernel/eval.hpp"

namespace tus {

void warm_start(const Snapshot& s, const std::vector<Split>& splits, TopK& ev_board,
                TopK& roi_board) {
    for (const auto& split : splits) {
        std::vector<const Listing*> combo;
        bool feasible = true;
        for (const auto& [col, cnt] : split.parts) {
            auto it = s.listings_by_col.find(col);
            if (it == s.listings_by_col.end() ||
                static_cast<int>(it->second.size()) < cnt) { feasible = false; break; }
            auto oit = s.outcomes_by_col.find(col);
            if (oit == s.outcomes_by_col.end() || oit->second.empty()) { feasible = false; break; }
            std::vector<const Listing*> pool = it->second;
            std::sort(pool.begin(), pool.end(), [](const Listing* a, const Listing* b) {
                return a->price_cents != b->price_cents ? a->price_cents < b->price_cents
                                                        : a->id < b->id;
            });
            for (int i = 0; i < cnt; ++i) combo.push_back(pool[static_cast<size_t>(i)]);
        }
        if (!feasible) continue;

        auto r = evaluate(s, combo);
        if (!r) continue;
        Row row;
        row.result = *r;
        row.split = split.parts;
        for (const Listing* l : combo) row.listing_ids.push_back(l->id);
        std::sort(row.listing_ids.begin(), row.listing_ids.end());
        Row ev_row = row;
        ev_row.key = r->profit_cents;
        ev_board.offer(std::move(ev_row));
        row.key = r->roi;
        roi_board.offer(std::move(row));
    }
}

Boards solve(const Snapshot& s, const Options& opt) {
    Boards b;
    TopK ev_board(opt.top_k), roi_board(opt.top_k);
    auto splits = enumerate_splits(s, opt.n_slots, opt.max_collections);
    b.splits_total = splits.size();
    if (opt.warm_start_enabled) {
        warm_start(s, splits, ev_board, roi_board);
    }
    for (size_t i = 0; i < splits.size(); ++i) {
        SolveStats st;
        bnb_solve_split(s, splits[i], ev_board, roi_board, st, opt.node_budget_per_split);
        b.stats.nodes += st.nodes;
        b.stats.leaves += st.leaves;
        b.stats.pruned += st.pruned;
        if (st.capped) {
            b.stats.capped = true;
            b.capped_splits.push_back(i);
        }
    }
    b.by_ev = ev_board.sorted_desc();
    b.by_roi = roi_board.sorted_desc();
    return b;
}

} // namespace tus
