#include <catch2/catch_test_macros.hpp>
#include <array>
#include "bench/synthgen.hpp"
#include "core/snapshot.hpp"
#include "solver/bnb.hpp"
#include "solver/brute.hpp"
#include "solver/splits.hpp"
using namespace tus;

namespace {
void require_boards_equal(TopK& a, TopK& b) {
    auto ra = a.sorted_desc(), rb = b.sorted_desc();
    REQUIRE(ra.size() == rb.size());
    for (size_t i = 0; i < ra.size(); ++i) {
        REQUIRE(ra[i].listing_ids == rb[i].listing_ids);
        REQUIRE(ra[i].key == rb[i].key);
    }
}
} // namespace

TEST_CASE("bnb equals brute force on tiny fixture, several splits") {
    Snapshot s = load_snapshot("tests/fixtures/tiny_snapshot.json");
    std::vector<Split> splits = {
        {{{0, 2}}}, {{{1, 2}}}, {{{0, 1}, {1, 1}}}, {{{0, 2}, {1, 1}}},
        {{{0, 3}, {1, 3}}},
    };
    for (const auto& sp : splits) {
        TopK bev(5), broi(5), xev(5), xroi(5);
        brute_solve_split(s, sp, bev, broi);
        SolveStats st;
        bnb_solve_split(s, sp, xev, xroi, st);
        require_boards_equal(bev, xev);
        require_boards_equal(broi, xroi);
    }
}

TEST_CASE("bnb stats sanity + node budget caps") {
    Snapshot s = load_snapshot("tests/fixtures/tiny_snapshot.json");
    Split sp{{{0, 2}, {1, 2}}};
    {
        TopK ev(1), roi(1);
        SolveStats st;
        bnb_solve_split(s, sp, ev, roi, st);
        REQUIRE(st.leaves > 0);
        REQUIRE(st.nodes >= st.leaves);
        REQUIRE_FALSE(st.capped);
    }
    {
        TopK ev(1), roi(1);
        SolveStats st;
        bnb_solve_split(s, sp, ev, roi, st, /*node_budget=*/2);
        REQUIRE(st.capped);
    }
}

TEST_CASE("bnb equals brute on 20 random small synthetic instances") {
    for (uint64_t seed = 1; seed <= 20; ++seed) {
        SynthParams p;
        p.seed = seed;
        p.collections = 2;
        p.skins_per_col = 2;
        p.listings_per_skin = 3; // pools of 6 — brute-forceable
        Snapshot s = load_snapshot_from_string(synth_snapshot_json(p).dump());
        auto splits = enumerate_splits(s, 4, 2); // 4-slot contracts
        REQUIRE(!splits.empty());
        for (const auto& sp : splits) {
            TopK bev(8), broi(8), xev(8), xroi(8); // fresh boards per split
            brute_solve_split(s, sp, bev, broi);
            SolveStats st;
            bnb_solve_split(s, sp, xev, xroi, st);
            require_boards_equal(bev, xev);
            require_boards_equal(broi, xroi);
        }
    }
}

// --- M5: DP-grid completion bound equivalence ------------------------------
// The DP bound is a second-line prune only ever applied after the M2 bound
// already failed to prune; if it is admissible, turning it on can never
// change which combos end up on the boards, only how many nodes get visited.
// These tests re-run the exactness oracle (brute force) with dp_buckets on,
// across several B values, and separately pin DP-on == DP-off.

TEST_CASE("bnb with DP bound (B=16) equals brute force on tiny fixture, several splits") {
    Snapshot s = load_snapshot("tests/fixtures/tiny_snapshot.json");
    std::vector<Split> splits = {
        {{{0, 2}}}, {{{1, 2}}}, {{{0, 1}, {1, 1}}}, {{{0, 2}, {1, 1}}},
        {{{0, 3}, {1, 3}}},
    };
    for (const auto& sp : splits) {
        TopK bev(5), broi(5), xev(5), xroi(5);
        brute_solve_split(s, sp, bev, broi);
        SolveStats st;
        bnb_solve_split(s, sp, xev, xroi, st, /*node_budget=*/0, nullptr, nullptr,
                        /*dp_buckets=*/16);
        require_boards_equal(bev, xev);
        require_boards_equal(broi, xroi);
    }
}

TEST_CASE("bnb with DP bound, small B (4 and 8) still equals brute force, several splits") {
    Snapshot s = load_snapshot("tests/fixtures/tiny_snapshot.json");
    std::vector<Split> splits = {
        {{{0, 2}}}, {{{1, 2}}}, {{{0, 1}, {1, 1}}}, {{{0, 2}, {1, 1}}},
        {{{0, 3}, {1, 3}}},
    };
    for (int B : {4, 8}) {
        for (const auto& sp : splits) {
            TopK bev(5), broi(5), xev(5), xroi(5);
            brute_solve_split(s, sp, bev, broi);
            SolveStats st;
            bnb_solve_split(s, sp, xev, xroi, st, /*node_budget=*/0, nullptr, nullptr,
                            /*dp_buckets=*/B);
            require_boards_equal(bev, xev);
            require_boards_equal(broi, xroi);
        }
    }
}

TEST_CASE("bnb DP bound equals brute force on 20 random small synthetic instances "
          "(B in {4,8,16,32})") {
    for (uint64_t seed = 1; seed <= 20; ++seed) {
        SynthParams p;
        p.seed = seed;
        p.collections = 2;
        p.skins_per_col = 2;
        p.listings_per_skin = 3;
        Snapshot s = load_snapshot_from_string(synth_snapshot_json(p).dump());
        auto splits = enumerate_splits(s, 4, 2);
        REQUIRE(!splits.empty());
        const int B = std::array<int, 4>{4, 8, 16, 32}[seed % 4];
        for (const auto& sp : splits) {
            TopK bev(8), broi(8), xev(8), xroi(8);
            brute_solve_split(s, sp, bev, broi);
            SolveStats st;
            bnb_solve_split(s, sp, xev, xroi, st, /*node_budget=*/0, nullptr, nullptr,
                            /*dp_buckets=*/B);
            require_boards_equal(bev, xev);
            require_boards_equal(broi, xroi);
        }
    }
}

TEST_CASE("bnb DP-on vs DP-off produce identical boards (20 fuzz seeds)") {
    for (uint64_t seed = 1; seed <= 20; ++seed) {
        SynthParams p;
        p.seed = 1000 + seed;
        p.collections = 3;
        p.skins_per_col = 3;
        p.listings_per_skin = 5;
        Snapshot s = load_snapshot_from_string(synth_snapshot_json(p).dump());
        auto splits = enumerate_splits(s, 4, 2);
        REQUIRE(!splits.empty());
        for (const auto& sp : splits) {
            TopK off_ev(6), off_roi(6), on_ev(6), on_roi(6);
            SolveStats st_off, st_on;
            bnb_solve_split(s, sp, off_ev, off_roi, st_off);
            bnb_solve_split(s, sp, on_ev, on_roi, st_on, /*node_budget=*/0, nullptr, nullptr,
                            /*dp_buckets=*/16);
            require_boards_equal(off_ev, on_ev);
            require_boards_equal(off_roi, on_roi);
        }
    }
}

// --- M5: dp_trigger margin gate equivalence --------------------------------
// dp_trigger only decides WHETHER the (already-admissible) DP check runs at a
// given node -- never whether a row is admitted onto a board. So for any
// dp_trigger value, boards must match both brute force and the DP-off boards.
// dp_trigger=0 should never fire the gate (0 DP prunes, node-for-node
// identical to dp_buckets=0); a huge dp_trigger should fire on every node the
// M2 bound didn't already prune, byte-for-byte the pre-gating always-on M5
// behavior (dp_pruned count matches the ungated call exactly).

TEST_CASE("bnb dp_trigger=0 never gates the DP check: boards AND dp_pruned==0, "
          "identical to dp_buckets=0 (20 fuzz seeds)") {
    for (uint64_t seed = 1; seed <= 20; ++seed) {
        SynthParams p;
        p.seed = 2000 + seed;
        p.collections = 3;
        p.skins_per_col = 3;
        p.listings_per_skin = 5;
        Snapshot s = load_snapshot_from_string(synth_snapshot_json(p).dump());
        auto splits = enumerate_splits(s, 4, 2);
        REQUIRE(!splits.empty());
        for (const auto& sp : splits) {
            TopK off_ev(6), off_roi(6), gated_ev(6), gated_roi(6);
            SolveStats st_off, st_gated;
            bnb_solve_split(s, sp, off_ev, off_roi, st_off);
            bnb_solve_split(s, sp, gated_ev, gated_roi, st_gated, /*node_budget=*/0, nullptr,
                            nullptr, /*dp_buckets=*/16, /*dp_state_cap=*/64000000,
                            /*dp_trigger=*/0.0);
            require_boards_equal(off_ev, gated_ev);
            require_boards_equal(off_roi, gated_roi);
            REQUIRE(st_gated.dp_pruned == 0);
        }
    }
}

TEST_CASE("bnb dp_trigger=1e9 (always gates the DP check) still equals brute force -- "
          "i.e. is exact at the 'always attempt the DP check' extreme, same as the "
          "pre-gating always-on M5 behavior pinned by the B=16/B in {4,8,16,32} tests "
          "above (20 fuzz seeds)") {
    for (uint64_t seed = 1; seed <= 20; ++seed) {
        SynthParams p;
        p.seed = 3000 + seed;
        p.collections = 3;
        p.skins_per_col = 3;
        p.listings_per_skin = 5;
        Snapshot s = load_snapshot_from_string(synth_snapshot_json(p).dump());
        auto splits = enumerate_splits(s, 4, 2);
        REQUIRE(!splits.empty());
        for (const auto& sp : splits) {
            TopK bev(6), broi(6), xev(6), xroi(6);
            brute_solve_split(s, sp, bev, broi);
            SolveStats st;
            bnb_solve_split(s, sp, xev, xroi, st, /*node_budget=*/0, nullptr, nullptr,
                            /*dp_buckets=*/16, /*dp_state_cap=*/64000000, /*dp_trigger=*/1e9);
            require_boards_equal(bev, xev);
            require_boards_equal(broi, xroi);
        }
    }
}

TEST_CASE("bnb DP bound with a tiny dp_state_cap (forces mixed DP/non-DP pool fallback) "
          "still equals brute force") {
    // 3 pools of n=6 each (max_collections=3, 6 slots), B=16: a pool's state
    // count is n*(need+1)*B = 96*(need+1). Asymmetric compositions like
    // (4,1,1) yield states {480, 192, 192}; cap=300 affords exactly one
    // need=1 pool (192 <= 300) but neither the need=4 pool (480) nor a
    // second need=1 pool (192 > 300-192=108) -- i.e. a GENUINE mix of one
    // DP-covered pool and >=1 pool on the M2-style pseudo-row fallback for
    // at least one split in this enumeration.
    SynthParams p;
    p.seed = 77;
    p.collections = 3;
    p.skins_per_col = 2;
    p.listings_per_skin = 3;
    Snapshot s = load_snapshot_from_string(synth_snapshot_json(p).dump());
    auto splits = enumerate_splits(s, 6, 3);
    REQUIRE(!splits.empty());
    bool saw_multi_pool_split = false;
    for (const auto& sp : splits) {
        if (sp.parts.size() < 2) continue;
        saw_multi_pool_split = true;
        TopK bev(10), broi(10), xev(10), xroi(10);
        brute_solve_split(s, sp, bev, broi);
        SolveStats st;
        bnb_solve_split(s, sp, xev, xroi, st, /*node_budget=*/0, nullptr, nullptr,
                        /*dp_buckets=*/16, /*dp_state_cap=*/300);
        require_boards_equal(bev, xev);
        require_boards_equal(broi, xroi);
    }
    REQUIRE(saw_multi_pool_split);
}
