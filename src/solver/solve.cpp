#include "solver/solve.hpp"
#include <algorithm>
#include <atomic>
#include <limits>
#include <memory>
#include <thread>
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

namespace {

void merge_into(TopK& dst, const TopK& src) {
    for (auto& r : src.sorted_desc()) dst.offer(r);
}

} // namespace

Boards solve(const Snapshot& s, const Options& opt) {
    Boards b;
    auto splits = enumerate_splits(s, opt.n_slots, opt.max_collections);
    b.splits_total = splits.size();
    const int nthreads = std::max(1, opt.threads);

    if (nthreads <= 1) {
        // Sequential path: identical to the pre-M4-threading code. Hints point
        // at local atomics that only ever track this same board's own floor,
        // so max(board.floor(), hint) == board.floor() always — zero behavior
        // change vs before threading existed.
        TopK ev_board(opt.top_k), roi_board(opt.top_k);
        if (opt.warm_start_enabled) {
            warm_start(s, splits, ev_board, roi_board);
        }
        std::atomic<double> ev_hint(-std::numeric_limits<double>::infinity());
        std::atomic<double> roi_hint(-std::numeric_limits<double>::infinity());
        for (size_t i = 0; i < splits.size(); ++i) {
            SolveStats st;
            bnb_solve_split(s, splits[i], ev_board, roi_board, st,
                            opt.node_budget_per_split, &ev_hint, &roi_hint,
                            opt.dp_buckets, opt.dp_state_cap, opt.dp_trigger);
            b.stats.nodes += st.nodes;
            b.stats.leaves += st.leaves;
            b.stats.pruned += st.pruned;
            b.stats.dp_pruned += st.dp_pruned;
            if (st.capped) {
                b.stats.capped = true;
                b.capped_splits.push_back(i);
            }
        }
        b.by_ev = ev_board.sorted_desc();
        b.by_roi = roi_board.sorted_desc();
        return b;
    }

    // Multithreaded path. Warm start seeds a separate "seed board" pair (never
    // touched by workers) purely to establish initial shared floor hints; it
    // is merged into the final boards afterward alongside every worker's
    // private board. Each worker owns private ev/roi TopK boards (no locks on
    // offer) and claims splits via an atomic cursor. The only cross-thread
    // sharing is the two monotone-rising atomic floor hints (see cas_max_into
    // in bnb.cpp for the safety argument). Final board content — and thus
    // determinism — does not depend on thread count or merge order: TopK's
    // ordering is a total order on (key desc, listing_ids asc) and offer()
    // dedupes by listing_ids, so merging any collection of boards containing
    // the same universe of found rows in any order yields the same top-K.
    TopK seed_ev(opt.top_k), seed_roi(opt.top_k);
    if (opt.warm_start_enabled) {
        warm_start(s, splits, seed_ev, seed_roi);
    }
    std::atomic<double> ev_hint(seed_ev.floor());
    std::atomic<double> roi_hint(seed_roi.floor());
    std::atomic<size_t> cursor(0);

    struct WorkerResult {
        TopK ev_board;
        TopK roi_board;
        SolveStats stats;
        std::vector<size_t> capped_splits;
        explicit WorkerResult(size_t k) : ev_board(k), roi_board(k) {}
    };

    std::vector<std::unique_ptr<WorkerResult>> results;
    results.reserve(static_cast<size_t>(nthreads));
    for (int t = 0; t < nthreads; ++t) results.push_back(std::make_unique<WorkerResult>(opt.top_k));

    {
        std::vector<std::thread> workers;
        workers.reserve(static_cast<size_t>(nthreads));
        for (int t = 0; t < nthreads; ++t) {
            WorkerResult* wr = results[static_cast<size_t>(t)].get();
            workers.emplace_back([&s, &splits, &cursor, &ev_hint, &roi_hint, &opt, wr]() {
                size_t idx;
                while ((idx = cursor.fetch_add(1, std::memory_order_relaxed)) < splits.size()) {
                    SolveStats st;
                    bnb_solve_split(s, splits[idx], wr->ev_board, wr->roi_board, st,
                                    opt.node_budget_per_split, &ev_hint, &roi_hint,
                                    opt.dp_buckets, opt.dp_state_cap, opt.dp_trigger);
                    wr->stats.nodes += st.nodes;
                    wr->stats.leaves += st.leaves;
                    wr->stats.pruned += st.pruned;
                    wr->stats.dp_pruned += st.dp_pruned;
                    if (st.capped) {
                        wr->stats.capped = true;
                        wr->capped_splits.push_back(idx);
                    }
                }
            });
        }
        for (auto& th : workers) th.join();
    }

    TopK ev_board(opt.top_k), roi_board(opt.top_k);
    merge_into(ev_board, seed_ev);
    merge_into(roi_board, seed_roi);
    for (auto& wr : results) {
        merge_into(ev_board, wr->ev_board);
        merge_into(roi_board, wr->roi_board);
        b.stats.nodes += wr->stats.nodes;
        b.stats.leaves += wr->stats.leaves;
        b.stats.pruned += wr->stats.pruned;
        b.stats.dp_pruned += wr->stats.dp_pruned;
        if (wr->stats.capped) b.stats.capped = true;
        for (size_t idx : wr->capped_splits) b.capped_splits.push_back(idx);
    }
    std::sort(b.capped_splits.begin(), b.capped_splits.end());
    b.by_ev = ev_board.sorted_desc();
    b.by_roi = roi_board.sorted_desc();
    return b;
}

} // namespace tus
