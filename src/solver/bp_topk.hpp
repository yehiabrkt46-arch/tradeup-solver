#pragma once
#include <algorithm>
#include <limits>
#include <utility>
#include <vector>
#include "kernel/bpeval.hpp"

namespace tus {

// Row identity/dedup key: the composition signature -- (skin_id, count) pairs,
// sorted ascending by skin_id. Mirrors TopK's listing_ids identity idea (see
// solver/topk.hpp) but at composition granularity: many band combos ("fills")
// share one composition, and we only ever keep the single best fill per
// composition (recipe_signature semantics from the engine spec).
struct BpRow {
    double key = 0.0; // floor.profit_cents (profit board) or floor.roi (ROI board)
    BpEvalResult result;
    std::vector<std::pair<SkinId, int>> composition; // (skin_id, count) asc by skin_id
    std::vector<std::pair<SkinId, int>> bands;        // (skin_id, band_index), same order
};

// Better = higher key; ties broken by lexicographically smaller composition
// signature, so results are identical regardless of visit/thread order.
inline bool bp_row_better(const BpRow& a, const BpRow& b) {
    if (a.key != b.key) return a.key > b.key;
    return a.composition < b.composition;
}

class BpTopK {
  public:
    explicit BpTopK(size_t k) : k_(k) {}

    double floor() const {
        return rows_.size() < k_ ? -std::numeric_limits<double>::infinity()
                                 : rows_[worst_].key;
    }

    void offer(BpRow r) {
        // Composition-level dedup: the same skin-multiset may be offered with
        // several different band combos (and, across threads/partitions,
        // re-offered during merge); keep only the best fill per composition.
        for (auto& existing : rows_) {
            if (existing.composition == r.composition) {
                if (bp_row_better(r, existing)) {
                    existing = std::move(r);
                    recompute_worst();
                }
                return;
            }
        }
        if (rows_.size() < k_) {
            rows_.push_back(std::move(r));
            recompute_worst();
            return;
        }
        if (!bp_row_better(r, rows_[worst_])) return;
        rows_[worst_] = std::move(r);
        recompute_worst();
    }

    std::vector<BpRow> sorted_desc() const {
        std::vector<BpRow> out = rows_;
        std::sort(out.begin(), out.end(), bp_row_better);
        return out;
    }

  private:
    void recompute_worst() {
        worst_ = 0;
        for (size_t i = 1; i < rows_.size(); ++i)
            if (bp_row_better(rows_[worst_], rows_[i])) worst_ = i;
    }

    size_t k_;
    size_t worst_ = 0;
    std::vector<BpRow> rows_;
};

} // namespace tus
