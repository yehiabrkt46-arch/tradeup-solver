#include "solver/solve.hpp"

namespace tus {

Boards solve(const Snapshot& s, const Options& opt) {
    Boards b;
    TopK ev_board(opt.top_k), roi_board(opt.top_k);
    auto splits = enumerate_splits(s, opt.n_slots, opt.max_collections);
    b.splits_total = splits.size();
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
