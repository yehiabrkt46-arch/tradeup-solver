#include "solver/brute.hpp"
#include <algorithm>
#include <functional>
#include "kernel/eval.hpp"

namespace tus {

namespace {
void offer_combo(const Snapshot& s, const Split& split,
                 const std::vector<const Listing*>& combo, TopK& ev_board, TopK& roi_board) {
    auto r = evaluate(s, combo);
    if (!r) return;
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
} // namespace

void brute_solve_split(const Snapshot& s, const Split& split,
                       TopK& ev_board, TopK& roi_board) {
    std::vector<const std::vector<const Listing*>*> pools;
    for (const auto& [col, cnt] : split.parts) {
        auto it = s.listings_by_col.find(col);
        if (it == s.listings_by_col.end() ||
            static_cast<int>(it->second.size()) < cnt) return;
        pools.push_back(&it->second);
    }
    std::vector<const Listing*> combo;
    // choose `cnt` per pool with ascending indices; taken = count chosen in current pool
    std::function<void(size_t, size_t, int)> rec = [&](size_t pool_i, size_t start, int taken) {
        if (pool_i == split.parts.size()) {
            offer_combo(s, split, combo, ev_board, roi_board);
            return;
        }
        const auto& pool = *pools[pool_i];
        const int need = split.parts[pool_i].second;
        if (taken == need) { rec(pool_i + 1, 0, 0); return; }
        for (size_t i = start; i < pool.size(); ++i) {
            if (pool.size() - i < static_cast<size_t>(need - taken)) break;
            combo.push_back(pool[i]);
            rec(pool_i, i + 1, taken + 1);
            combo.pop_back();
        }
    };
    rec(0, 0, 0);
}

} // namespace tus
