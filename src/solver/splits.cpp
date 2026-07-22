#include "solver/splits.hpp"
#include <algorithm>
#include <functional>

namespace tus {

std::vector<Split> enumerate_splits(const Snapshot& s, int n_slots, int max_collections) {
    std::vector<std::pair<ColId, int>> elig; // (col, pool_size), ascending col
    for (const auto& [col, pool] : s.listings_by_col) {
        auto oit = s.outcomes_by_col.find(col);
        if (oit != s.outcomes_by_col.end() && !oit->second.empty() && !pool.empty())
            elig.emplace_back(col, static_cast<int>(pool.size()));
    }
    std::sort(elig.begin(), elig.end());

    std::vector<Split> out;
    std::vector<std::pair<ColId, int>> subset; // (col, pool_size)
    std::function<void(size_t)> pick = [&](size_t start) {
        if (!subset.empty()) {
            std::vector<int> counts(subset.size());
            std::function<void(size_t, int)> comp = [&](size_t i, int left) {
                if (i + 1 == subset.size()) {
                    if (left >= 1 && left <= subset[i].second) {
                        counts[i] = left;
                        Split sp;
                        for (size_t k = 0; k < subset.size(); ++k)
                            sp.parts.emplace_back(subset[k].first, counts[k]);
                        out.push_back(std::move(sp));
                    }
                    return;
                }
                const int reserve_rest = static_cast<int>(subset.size() - i - 1);
                const int max_here = std::min(subset[i].second, left - reserve_rest);
                for (int cc = 1; cc <= max_here; ++cc) {
                    counts[i] = cc;
                    comp(i + 1, left - cc);
                }
            };
            comp(0, n_slots);
        }
        if (subset.size() == static_cast<size_t>(max_collections)) return;
        for (size_t j = start; j < elig.size(); ++j) {
            subset.push_back(elig[j]);
            pick(j + 1);
            subset.pop_back();
        }
    };
    pick(0);
    return out;
}

} // namespace tus
