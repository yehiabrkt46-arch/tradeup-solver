#include <catch2/catch_test_macros.hpp>
#include "core/snapshot.hpp"
using namespace tus;

static const char* kFixture = "tests/fixtures/tiny_snapshot.json";

TEST_CASE("loads tiny snapshot") {
    Snapshot s = load_snapshot(kFixture);
    REQUIRE(s.schema_version == 1);
    REQUIRE(s.inputs.size() == 4);
    REQUIRE(s.outcomes.size() == 3);
    REQUIRE(s.listings.size() == 6);
    REQUIRE(s.listings[0].collection == 0); // derived from skin
    REQUIRE(s.listings[5].collection == 1);
    REQUIRE(s.outcomes[1].value_cents[(int)Cond::WW] == kNoValue);
    REQUIRE(s.outcomes[1].value_cents[(int)Cond::FN] == 150000);
    REQUIRE(s.outcomes_by_col.at(1).size() == 2);
    REQUIRE(s.listings_by_col.at(0).size() == 3);
    REQUIRE(s.skin_by_id.at(3)->name == "B Two");
}

TEST_CASE("rejects bad snapshots") {
    REQUIRE_THROWS(load_snapshot("tests/fixtures/does_not_exist.json"));
    // listing referencing unknown skin
    REQUIRE_THROWS(load_snapshot_from_string(R"({
      "meta": {"schema_version": 1, "source": "synthetic"},
      "collections": [], "inputs": [], "outcomes": [],
      "listings": [{"id": 1, "skin_id": 99, "float_value": 0.5, "price_cents": 100}]
    })"));
    // float outside skin range
    REQUIRE_THROWS(load_snapshot_from_string(R"({
      "meta": {"schema_version": 1, "source": "synthetic"},
      "collections": [{"id": 0, "name": "c"}],
      "inputs": [{"id": 0, "name": "s", "collection_id": 0, "min_float": 0.1, "max_float": 0.5}],
      "outcomes": [],
      "listings": [{"id": 1, "skin_id": 0, "float_value": 0.9, "price_cents": 100}]
    })"));
    // non-positive price
    REQUIRE_THROWS(load_snapshot_from_string(R"({
      "meta": {"schema_version": 1, "source": "synthetic"},
      "collections": [{"id": 0, "name": "c"}],
      "inputs": [{"id": 0, "name": "s", "collection_id": 0, "min_float": 0.0, "max_float": 1.0}],
      "outcomes": [],
      "listings": [{"id": 1, "skin_id": 0, "float_value": 0.5, "price_cents": 0}]
    })"));
}
