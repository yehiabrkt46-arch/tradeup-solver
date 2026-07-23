#pragma once
#include <algorithm>
#include <limits>
#include <vector>
#include "kernel/eval.hpp"

namespace tus {

struct Row {
    double key = 0.0;                         // profit_cents (EV board) or roi (ROI board)
    EvalResult result;
    std::vector<int64_t> listing_ids;         // sorted ascending
    std::vector<std::pair<ColId, int>> split; // (collection, count)
};

// Better = higher key; ties broken by lexicographically smaller listing_ids
// so results are identical regardless of visit order (determinism guarantee).
inline bool row_better(const Row& a, const Row& b) {
    if (a.key != b.key) return a.key > b.key;
    return a.listing_ids < b.listing_ids;
}

// K is small (<= a few hundred): linear worst-tracking is fine for M3.
class TopK {
  public:
    explicit TopK(size_t k) : k_(k) {}

    // Worst kept key when full, else -inf. B&B prunes against this.
    double floor() const {
        return rows_.size() < k_ ? -std::numeric_limits<double>::infinity()
                                 : rows_[worst_].key;
    }

    void offer(Row r) {
        // Same combo may be offered more than once (e.g. warm-start's pre-seeded
        // leaf is later rediscovered by the split's own search). Dedupe by
        // listing_ids so it never occupies two slots on the board.
        for (auto& existing : rows_) {
            if (existing.listing_ids == r.listing_ids) {
                if (row_better(r, existing)) {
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
        if (!row_better(r, rows_[worst_])) return;
        rows_[worst_] = std::move(r);
        recompute_worst();
    }

    std::vector<Row> sorted_desc() const {
        std::vector<Row> out = rows_;
        std::sort(out.begin(), out.end(), row_better);
        return out;
    }

  private:
    void recompute_worst() {
        worst_ = 0;
        for (size_t i = 1; i < rows_.size(); ++i)
            if (row_better(rows_[worst_], rows_[i])) worst_ = i;
    }

    size_t k_;
    size_t worst_ = 0;
    std::vector<Row> rows_;
};

} // namespace tus
