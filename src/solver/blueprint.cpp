#include "solver/blueprint.hpp"
#include <algorithm>
#include <atomic>
#include <functional>
#include <memory>
#include <thread>
#include "kernel/bpeval.hpp"

namespace tus {

namespace {

// Per-partition search state. A "partition" is the subtree of all
// compositions whose smallest-id member skin is a fixed elig[j]; each
// partition is independent (disjoint composition signatures) so it owns a
// private node-budget counter (mirrors Options::node_budget_per_split being
// per-split, not shared) -- capping is therefore fully deterministic
// regardless of thread count or scheduling.
struct PartitionResult {
    BpTopK floor_profit;
    BpTopK floor_roi;
    BpStats stats;
    explicit PartitionResult(size_t k) : floor_profit(k), floor_roi(k) {}
};

void explore_subset(const Snapshot& s, const std::vector<const Skin*>& subset, int slots,
                    uint64_t node_budget, PartitionResult& out, uint64_t& fills_this_partition) {
    const size_t m = subset.size();
    std::vector<int> counts(m);
    std::vector<int> band_idx(m);
    bool partition_capped = false;

    std::function<void(size_t)> pick_bands = [&](size_t bi) {
        if (partition_capped) return;
        if (bi == m) {
            if (node_budget != 0 && fills_this_partition >= node_budget) {
                partition_capped = true;
                out.stats.capped = true;
                return;
            }
            ++fills_this_partition;

            std::vector<BpFillInput> fills(m);
            std::vector<std::pair<SkinId, int>> comp_sig(m), band_sig(m);
            for (size_t i = 0; i < m; ++i) {
                fills[i] = BpFillInput{subset[i]->id, counts[i],
                                       subset[i]->candidate_bands[static_cast<size_t>(band_idx[i])]};
                comp_sig[i] = {subset[i]->id, counts[i]};
                band_sig[i] = {subset[i]->id, band_idx[i]};
            }
            auto res = evaluate_blueprint(s, fills);
            out.stats.fills += 1;
            if (!res) return;

            BpRow row;
            row.result = *res;
            row.composition = comp_sig; // already ascending: subset built in ascending id order
            row.bands = band_sig;
            BpRow row2 = row;
            row.key = res->floor.profit_cents;
            out.floor_profit.offer(std::move(row));
            row2.key = res->floor.roi;
            out.floor_roi.offer(std::move(row2));
            return;
        }
        for (size_t b = 0; b < subset[bi]->candidate_bands.size() && !partition_capped; ++b) {
            band_idx[bi] = static_cast<int>(b);
            pick_bands(bi + 1);
        }
    };

    std::function<void(size_t, int)> pick_counts = [&](size_t i, int left) {
        if (partition_capped) return;
        if (i + 1 == m) {
            if (left >= 1) {
                counts[i] = left;
                out.stats.compositions += 1;
                pick_bands(0);
            }
            return;
        }
        const int reserve_rest = static_cast<int>(m - i - 1);
        const int max_here = left - reserve_rest;
        for (int cc = 1; cc <= max_here && !partition_capped; ++cc) {
            counts[i] = cc;
            pick_counts(i + 1, left - cc);
        }
    };
    pick_counts(0, slots);
}

// Enumerates every subset (size 1..max_distinct) of `elig` whose smallest
// member is elig[j] -- i.e. this call owns the entire partition rooted at j.
void collect_subsets_from(const Snapshot& s, const std::vector<const Skin*>& elig, size_t j,
                          std::vector<const Skin*>& subset, int max_distinct, int slots,
                          uint64_t node_budget, PartitionResult& out, uint64_t& fills_this_partition) {
    subset.push_back(elig[j]);
    explore_subset(s, subset, slots, node_budget, out, fills_this_partition);
    if (subset.size() < static_cast<size_t>(max_distinct)) {
        for (size_t k = j + 1; k < elig.size(); ++k)
            collect_subsets_from(s, elig, k, subset, max_distinct, slots, node_budget, out,
                                 fills_this_partition);
    }
    subset.pop_back();
}

void run_partition(const Snapshot& s, const std::vector<const Skin*>& elig, size_t j,
                   int max_distinct, int slots, uint64_t node_budget, PartitionResult& out) {
    std::vector<const Skin*> subset;
    uint64_t fills_this_partition = 0;
    collect_subsets_from(s, elig, j, subset, max_distinct, slots, node_budget, out,
                         fills_this_partition);
}

void merge_into(BpTopK& dst, const BpTopK& src) {
    for (auto& r : src.sorted_desc()) dst.offer(r);
}

} // namespace

BpBoards blueprint_solve(const Snapshot& s, const BpOptions& opt) {
    BpBoards out;
    std::vector<const Skin*> elig;
    for (const auto& sk : s.inputs) {
        if (sk.candidate_bands.empty()) continue;
        auto it = s.outcomes_by_col.find(sk.collection);
        if (it == s.outcomes_by_col.end() || it->second.empty()) continue;
        elig.push_back(&sk);
    }
    std::sort(elig.begin(), elig.end(),
             [](const Skin* a, const Skin* b) { return a->id < b->id; });
    out.stats.eligible_skins = elig.size();

    const int slots = s.slots;
    const int max_distinct = s.max_distinct;
    if (elig.empty()) return out;
    const int nthreads = std::max(1, opt.threads);

    if (nthreads <= 1) {
        PartitionResult res(opt.top_k);
        for (size_t j = 0; j < elig.size(); ++j)
            run_partition(s, elig, j, max_distinct, slots, opt.node_budget, res);
        out.by_floor_profit = res.floor_profit.sorted_desc();
        out.by_floor_roi = res.floor_roi.sorted_desc();
        out.stats.compositions = res.stats.compositions;
        out.stats.fills = res.stats.fills;
        out.stats.capped = res.stats.capped;
        return out;
    }

    std::atomic<size_t> cursor(0);
    std::vector<std::unique_ptr<PartitionResult>> results;
    results.reserve(static_cast<size_t>(nthreads));
    for (int t = 0; t < nthreads; ++t) results.push_back(std::make_unique<PartitionResult>(opt.top_k));

    {
        std::vector<std::thread> workers;
        workers.reserve(static_cast<size_t>(nthreads));
        for (int t = 0; t < nthreads; ++t) {
            PartitionResult* res = results[static_cast<size_t>(t)].get();
            workers.emplace_back([&s, &elig, &cursor, max_distinct, slots, &opt, res]() {
                size_t j;
                while ((j = cursor.fetch_add(1, std::memory_order_relaxed)) < elig.size())
                    run_partition(s, elig, j, max_distinct, slots, opt.node_budget, *res);
            });
        }
        for (auto& th : workers) th.join();
    }

    BpTopK floor_profit(opt.top_k), floor_roi(opt.top_k);
    for (auto& res : results) {
        merge_into(floor_profit, res->floor_profit);
        merge_into(floor_roi, res->floor_roi);
        out.stats.compositions += res->stats.compositions;
        out.stats.fills += res->stats.fills;
        if (res->stats.capped) out.stats.capped = true;
    }
    out.by_floor_profit = floor_profit.sorted_desc();
    out.by_floor_roi = floor_roi.sorted_desc();
    return out;
}

} // namespace tus
