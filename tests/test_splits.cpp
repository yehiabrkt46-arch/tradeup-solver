#include <catch2/catch_test_macros.hpp>
#include <set>
#include "core/snapshot.hpp"
#include "solver/splits.hpp"
using namespace tus;

TEST_CASE("enumerates all feasible splits of tiny fixture, n=2, max_col=2") {
    Snapshot s = load_snapshot("tests/fixtures/tiny_snapshot.json");
    auto splits = enumerate_splits(s, 2, 2);
    // cols 0,1 each have 3 listings + outcomes: {0:2}, {1:2}, {0:1,1:1}
    REQUIRE(splits.size() == 3);
    std::set<std::vector<std::pair<ColId, int>>> seen;
    for (auto& sp : splits) seen.insert(sp.parts);
    REQUIRE(seen.size() == 3);
}

TEST_CASE("pool-size feasibility filters counts") {
    Snapshot s = load_snapshot("tests/fixtures/tiny_snapshot.json");
    auto splits = enumerate_splits(s, 10, 1); // pools only have 3 listings
    REQUIRE(splits.empty());
}

TEST_CASE("deterministic order") {
    Snapshot s = load_snapshot("tests/fixtures/tiny_snapshot.json");
    auto a = enumerate_splits(s, 2, 2);
    auto b = enumerate_splits(s, 2, 2);
    REQUIRE(a.size() == b.size());
    for (size_t i = 0; i < a.size(); ++i) REQUIRE(a[i].parts == b[i].parts);
}
