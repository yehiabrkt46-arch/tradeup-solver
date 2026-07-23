#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include "bench/synthgen.hpp"
#include "core/snapshot.hpp"
#include "solver/solve.hpp"
#include "solver/splits.hpp"
using namespace tus;

namespace {
// Same ordering as bnb.cpp's Pool construction: price ascending, id tie-break.
std::vector<int64_t> expected_cheapest_ids(const Snapshot& s,
                                           const std::vector<std::pair<ColId, int>>& parts) {
    std::vector<int64_t> ids;
    for (const auto& [col, cnt] : parts) {
        auto it = s.listings_by_col.find(col);
        REQUIRE(it != s.listings_by_col.end());
        std::vector<const Listing*> pool = it->second;
        std::sort(pool.begin(), pool.end(), [](const Listing* a, const Listing* b) {
            return a->price_cents != b->price_cents ? a->price_cents < b->price_cents
                                                     : a->id < b->id;
        });
        REQUIRE(static_cast<int>(pool.size()) >= cnt);
        for (int i = 0; i < cnt; ++i) ids.push_back(pool[static_cast<size_t>(i)]->id);
    }
    std::sort(ids.begin(), ids.end());
    return ids;
}
} // namespace

TEST_CASE("warm_start seeds both boards with the cheapest leaf of every feasible split") {
    SynthParams p;
    p.seed = 7;
    p.collections = 3;
    p.skins_per_col = 3;
    p.listings_per_skin = 4;
    Snapshot s = load_snapshot_from_string(synth_snapshot_json(p).dump());
    auto splits = enumerate_splits(s, 4, 2);
    REQUIRE(!splits.empty());

    TopK ev_board(50), roi_board(50);
    warm_start(s, splits, ev_board, roi_board);

    auto ev_rows = ev_board.sorted_desc();
    auto roi_rows = roi_board.sorted_desc();
    REQUIRE(!ev_rows.empty());
    REQUIRE(!roi_rows.empty());

    for (const auto& row : ev_rows) REQUIRE(row.listing_ids == expected_cheapest_ids(s, row.split));
    for (const auto& row : roi_rows) REQUIRE(row.listing_ids == expected_cheapest_ids(s, row.split));
}

TEST_CASE("warm start does not change final solve results (equivalence across seeds)") {
    for (uint64_t seed = 1; seed <= 10; ++seed) {
        SynthParams p;
        p.seed = seed;
        p.collections = 3;
        p.skins_per_col = 3;
        p.listings_per_skin = 4;
        Snapshot s = load_snapshot_from_string(synth_snapshot_json(p).dump());

        Options opt_warm;
        opt_warm.top_k = 10;
        opt_warm.max_collections = 2;
        opt_warm.n_slots = 4;
        opt_warm.warm_start_enabled = true;

        Options opt_cold = opt_warm;
        opt_cold.warm_start_enabled = false;

        Boards bw = solve(s, opt_warm);
        Boards bc = solve(s, opt_cold);

        REQUIRE(bw.by_ev.size() == bc.by_ev.size());
        for (size_t i = 0; i < bw.by_ev.size(); ++i) {
            REQUIRE(bw.by_ev[i].listing_ids == bc.by_ev[i].listing_ids);
            REQUIRE(bw.by_ev[i].key == bc.by_ev[i].key);
        }

        REQUIRE(bw.by_roi.size() == bc.by_roi.size());
        for (size_t i = 0; i < bw.by_roi.size(); ++i) {
            REQUIRE(bw.by_roi[i].listing_ids == bc.by_roi[i].listing_ids);
            REQUIRE(bw.by_roi[i].key == bc.by_roi[i].key);
        }
    }
}
