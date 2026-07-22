#include <catch2/catch_test_macros.hpp>
#include <limits>
#include "solver/topk.hpp"
using namespace tus;

static Row mk(double key, int64_t id0) {
    Row r;
    r.key = key;
    r.listing_ids = {id0};
    return r;
}

TEST_CASE("keeps k best by key, floor reflects worst kept") {
    TopK t(3);
    REQUIRE(t.floor() == -std::numeric_limits<double>::infinity());
    t.offer(mk(10, 1)); t.offer(mk(30, 2)); t.offer(mk(20, 3));
    REQUIRE(t.floor() == 10.0);
    t.offer(mk(25, 4)); // evicts 10
    REQUIRE(t.floor() == 20.0);
    t.offer(mk(5, 5)); // below floor, rejected
    auto rows = t.sorted_desc();
    REQUIRE(rows.size() == 3);
    REQUIRE(rows[0].key == 30.0);
    REQUIRE(rows[1].key == 25.0);
    REQUIRE(rows[2].key == 20.0);
}

TEST_CASE("deterministic tie-break by listing ids") {
    TopK t(1);
    t.offer(mk(10, 7));
    t.offer(mk(10, 3)); // equal key: lexicographically smaller id set wins
    auto rows = t.sorted_desc();
    REQUIRE(rows[0].listing_ids[0] == 3);
}
