#include <catch2/catch_test_macros.hpp>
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
