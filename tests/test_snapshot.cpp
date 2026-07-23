#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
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

TEST_CASE("v1 snapshots with no meta.mode load exactly as before (zero regression)") {
    Snapshot s = load_snapshot(kFixture);
    REQUIRE(s.mode.empty());
    REQUIRE(s.slots == kSlots);
    REQUIRE(s.max_distinct == 3);
    for (auto& sk : s.inputs) {
        REQUIRE(sk.candidate_bands.empty());
        REQUIRE(sk.source_id.empty());
    }
}

TEST_CASE("blueprint mode (schema v2): meta fields, candidate_bands, listings optional") {
    Snapshot s = load_snapshot_from_string(R"({
      "meta": {"schema_version": 1, "source": "synthetic", "mode": "blueprint", "slots": 6, "max_distinct": 2},
      "collections": [{"id": 0, "name": "c"}],
      "inputs": [{"id": 0, "name": "s", "collection_id": 0, "min_float": 0.0, "max_float": 1.0,
                 "source_id": "mhn_123",
                 "candidate_bands": [
                   {"max_float": 0.2, "price_cents": 500, "evidence_n": 12, "typical_float": 0.1},
                   {"max_float": 0.5, "price_cents": 200, "evidence_n": 30, "typical_float": 0.35}
                 ]}],
      "outcomes": [{"id": 100, "name": "o", "collection_id": 0, "min_float": 0.0, "max_float": 0.7,
                   "values": {"Factory New": 1000}}]
    })"); // no "listings" key at all
    REQUIRE(s.mode == "blueprint");
    REQUIRE(s.slots == 6);
    REQUIRE(s.max_distinct == 2);
    REQUIRE(s.listings.empty());
    REQUIRE(s.inputs[0].source_id == "mhn_123");
    REQUIRE(s.inputs[0].candidate_bands.size() == 2);
    REQUIRE(s.inputs[0].candidate_bands[1].max_float == Catch::Approx(0.5));
}

TEST_CASE("blueprint mode defaults: meta.slots/max_distinct absent -> 10/3") {
    Snapshot s = load_snapshot_from_string(R"({
      "meta": {"schema_version": 1, "source": "synthetic", "mode": "blueprint"},
      "collections": [], "inputs": [], "outcomes": [], "listings": []
    })");
    REQUIRE(s.mode == "blueprint");
    REQUIRE(s.slots == 10);
    REQUIRE(s.max_distinct == 3);
}

TEST_CASE("rejects bad candidate_bands") {
    // max_float outside skin range
    REQUIRE_THROWS(load_snapshot_from_string(R"({
      "meta": {"schema_version": 1, "source": "synthetic", "mode": "blueprint"},
      "collections": [{"id": 0, "name": "c"}],
      "inputs": [{"id": 0, "name": "s", "collection_id": 0, "min_float": 0.0, "max_float": 0.5,
                 "candidate_bands": [{"max_float": 0.9, "price_cents": 100, "evidence_n": 1, "typical_float": 0.1}]}],
      "outcomes": [], "listings": []
    })"));
    // typical_float > max_float
    REQUIRE_THROWS(load_snapshot_from_string(R"({
      "meta": {"schema_version": 1, "source": "synthetic", "mode": "blueprint"},
      "collections": [{"id": 0, "name": "c"}],
      "inputs": [{"id": 0, "name": "s", "collection_id": 0, "min_float": 0.0, "max_float": 1.0,
                 "candidate_bands": [{"max_float": 0.2, "price_cents": 100, "evidence_n": 1, "typical_float": 0.5}]}],
      "outcomes": [], "listings": []
    })"));
    // non-positive price_cents
    REQUIRE_THROWS(load_snapshot_from_string(R"({
      "meta": {"schema_version": 1, "source": "synthetic", "mode": "blueprint"},
      "collections": [{"id": 0, "name": "c"}],
      "inputs": [{"id": 0, "name": "s", "collection_id": 0, "min_float": 0.0, "max_float": 1.0,
                 "candidate_bands": [{"max_float": 0.2, "price_cents": 0, "evidence_n": 1, "typical_float": 0.1}]}],
      "outcomes": [], "listings": []
    })"));
    // negative evidence_n
    REQUIRE_THROWS(load_snapshot_from_string(R"({
      "meta": {"schema_version": 1, "source": "synthetic", "mode": "blueprint"},
      "collections": [{"id": 0, "name": "c"}],
      "inputs": [{"id": 0, "name": "s", "collection_id": 0, "min_float": 0.0, "max_float": 1.0,
                 "candidate_bands": [{"max_float": 0.2, "price_cents": 100, "evidence_n": -1, "typical_float": 0.1}]}],
      "outcomes": [], "listings": []
    })"));
    // meta.slots non-positive
    REQUIRE_THROWS(load_snapshot_from_string(R"({
      "meta": {"schema_version": 1, "source": "synthetic", "mode": "blueprint", "slots": 0},
      "collections": [], "inputs": [], "outcomes": [], "listings": []
    })"));
}
