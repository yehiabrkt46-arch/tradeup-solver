#include <catch2/catch_test_macros.hpp>
#include "core/snapshot.hpp"
#include "solver/bnb.hpp"
#include "solver/brute.hpp"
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
