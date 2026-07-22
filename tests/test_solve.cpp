#include <catch2/catch_test_macros.hpp>
#include "core/snapshot.hpp"
#include "solver/solve.hpp"
using namespace tus;

TEST_CASE("solve over tiny fixture (n=2) returns coherent boards") {
    Snapshot s = load_snapshot("tests/fixtures/tiny_snapshot.json");
    Options opt;
    opt.top_k = 5;
    opt.max_collections = 2;
    opt.n_slots = 2; // tiny fixture cannot fill 10
    Boards b = solve(s, opt);
    REQUIRE(!b.by_ev.empty());
    REQUIRE(!b.by_roi.empty());
    for (size_t i = 1; i < b.by_ev.size(); ++i)
        REQUIRE(b.by_ev[i - 1].key >= b.by_ev[i].key);
    for (size_t i = 1; i < b.by_roi.size(); ++i)
        REQUIRE(b.by_roi[i - 1].key >= b.by_roi[i].key);
    REQUIRE(b.stats.nodes > 0);
    REQUIRE_FALSE(b.stats.capped);
    REQUIRE(b.splits_total == 3);
}

TEST_CASE("repeat runs identical (determinism)") {
    Snapshot s = load_snapshot("tests/fixtures/tiny_snapshot.json");
    Options opt;
    opt.top_k = 5;
    opt.max_collections = 2;
    opt.n_slots = 2;
    Boards a = solve(s, opt), b = solve(s, opt);
    REQUIRE(a.by_ev.size() == b.by_ev.size());
    for (size_t i = 0; i < a.by_ev.size(); ++i)
        REQUIRE(a.by_ev[i].listing_ids == b.by_ev[i].listing_ids);
}
