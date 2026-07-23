#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include "core/snapshot.hpp"
#include "kernel/bpeval.hpp"
#include "kernel/floatmath.hpp"
using namespace tus;
using Catch::Approx;

namespace {
// Two collections, one input skin each with two candidate bands; one outcome
// per collection (float-blind values, mirrors tiny_snapshot.json's shape).
static const char* kBpFixture = R"({
  "meta": {"schema_version": 1, "source": "synthetic", "mode": "blueprint", "slots": 4, "max_distinct": 2},
  "collections": [{"id": 0, "name": "Col A"}, {"id": 1, "name": "Col B"}],
  "inputs": [
    {"id": 0, "name": "A One", "collection_id": 0, "min_float": 0.00, "max_float": 1.00,
     "source_id": "src_a",
     "candidate_bands": [
       {"max_float": 0.10, "price_cents": 900, "evidence_n": 10, "typical_float": 0.05},
       {"max_float": 0.30, "price_cents": 400, "evidence_n": 20, "typical_float": 0.20}
     ]},
    {"id": 1, "name": "B One", "collection_id": 1, "min_float": 0.00, "max_float": 0.50,
     "source_id": "src_b",
     "candidate_bands": [
       {"max_float": 0.20, "price_cents": 700, "evidence_n": 5, "typical_float": 0.10}
     ]}
  ],
  "outcomes": [
    {"id": 100, "name": "A Out", "collection_id": 0, "min_float": 0.00, "max_float": 0.70,
     "values": {"Factory New": 90000, "Minimal Wear": 60000, "Field-Tested": 30000, "Well-Worn": 20000, "Battle-Scarred": 10000}},
    {"id": 101, "name": "B Out", "collection_id": 1, "min_float": 0.05, "max_float": 0.65,
     "values": {"Factory New": 150000, "Minimal Wear": 80000, "Field-Tested": 40000}}
  ],
  "listings": []
})";
} // namespace

TEST_CASE("blueprint snapshot loads schema v2 fields") {
    Snapshot s = load_snapshot_from_string(kBpFixture);
    REQUIRE(s.mode == "blueprint");
    REQUIRE(s.slots == 4);
    REQUIRE(s.max_distinct == 2);
    REQUIRE(s.inputs[0].candidate_bands.size() == 2);
    REQUIRE(s.inputs[0].source_id == "src_a");
    REQUIRE(s.inputs[1].candidate_bands.size() == 1);
    REQUIRE(s.inputs[0].candidate_bands[0].price_cents == 900);
    REQUIRE(s.inputs[0].candidate_bands[1].typical_float == Approx(0.20));
}

TEST_CASE("evaluate_blueprint matches hand computation: 3 of skin0 (band1) + 1 of skin1 (band0)") {
    Snapshot s = load_snapshot_from_string(kBpFixture);
    const Band& b0 = s.inputs[0].candidate_bands[1]; // max 0.30, price 400, typical 0.20
    const Band& b1 = s.inputs[1].candidate_bands[0]; // max 0.20, price 700, typical 0.10
    std::vector<BpFillInput> fills = {{0, 3, b0}, {1, 1, b1}};

    auto r = evaluate_blueprint(s, fills);
    REQUIRE(r.has_value());

    // cost: 3*400 + 1*700 = 1900, identical for both scenarios
    REQUIRE(r->floor.cost_cents == 1900);
    REQUIRE(r->upside.cost_cents == 1900);

    // FLOOR: every input lands at its band's max_float.
    // skin0 norm (range [0,1]): 0.30 ; skin1 norm (range [0,0.5]): 0.20/0.5=0.40
    const double avg_floor = (3 * 0.30 + 1 * 0.40) / 4.0;
    REQUIRE(r->floor.avg_norm == Approx(avg_floor));
    // Col A: weight 3/4, 1 outcome; Col B: weight 1/4, 1 outcome
    const double fA = output_float(avg_floor, 0.00, 0.70);
    const double fB = output_float(avg_floor, 0.05, 0.65);
    auto value_at = [&](double min_f, double max_f, double f,
                        int64_t fn, int64_t mw, int64_t ft, int64_t ww, int64_t bs) -> int64_t {
        (void)min_f; (void)max_f;
        switch (condition_of(f)) {
            case Cond::FN: return fn;
            case Cond::MW: return mw;
            case Cond::FT: return ft;
            case Cond::WW: return ww;
            default: return bs;
        }
    };
    const int64_t valA = value_at(0.00, 0.70, fA, 90000, 60000, 30000, 20000, 10000);
    const int64_t valB = value_at(0.05, 0.65, fB, 150000, 80000, 40000, 0, 0);
    const double ev_floor = 0.75 * static_cast<double>(valA) + 0.25 * static_cast<double>(valB);
    REQUIRE(r->floor.ev_cents == Approx(ev_floor));
    REQUIRE(r->floor.profit_cents == Approx(ev_floor - 1900.0));
    REQUIRE(r->floor.roi == Approx((ev_floor - 1900.0) / 1900.0));

    // UPSIDE: every input lands at its band's typical_float.
    // skin0 norm: 0.20 ; skin1 norm: 0.10/0.5=0.20
    const double avg_upside = (3 * 0.20 + 1 * 0.20) / 4.0;
    REQUIRE(r->upside.avg_norm == Approx(avg_upside));
    const double gA = output_float(avg_upside, 0.00, 0.70);
    const double gB = output_float(avg_upside, 0.05, 0.65);
    const int64_t valA2 = value_at(0.00, 0.70, gA, 90000, 60000, 30000, 20000, 10000);
    const int64_t valB2 = value_at(0.05, 0.65, gB, 150000, 80000, 40000, 0, 0);
    const double ev_upside = 0.75 * static_cast<double>(valA2) + 0.25 * static_cast<double>(valB2);
    REQUIRE(r->upside.ev_cents == Approx(ev_upside));
    REQUIRE(r->upside.profit_cents == Approx(ev_upside - 1900.0));
    REQUIRE(r->upside.roi == Approx((ev_upside - 1900.0) / 1900.0));
}

TEST_CASE("evaluate_blueprint: single skin, all slots, exact integer-cent cost") {
    Snapshot s = load_snapshot_from_string(kBpFixture);
    const Band& b = s.inputs[0].candidate_bands[0]; // max 0.10, price 900
    std::vector<BpFillInput> fills = {{0, 4, b}};
    auto r = evaluate_blueprint(s, fills);
    REQUIRE(r.has_value());
    REQUIRE(r->floor.cost_cents == 3600); // 4*900
    // norm = 0.10 for all 4 -> avg 0.10 ; single collection, single outcome, weight 1.0
    REQUIRE(r->floor.avg_norm == Approx(0.10));
    const double fA = output_float(0.10, 0.00, 0.70);
    const int64_t val = condition_of(fA) == Cond::FN ? 90000 :
                        condition_of(fA) == Cond::MW ? 60000 :
                        condition_of(fA) == Cond::FT ? 30000 :
                        condition_of(fA) == Cond::WW ? 20000 : 10000;
    REQUIRE(r->floor.ev_cents == Approx(static_cast<double>(val)));
    REQUIRE(r->floor.profit_cents == Approx(static_cast<double>(val) - 3600.0));
}

TEST_CASE("evaluate_blueprint invalid when an input collection has no outcomes") {
    Snapshot s = load_snapshot_from_string(R"({
      "meta": {"schema_version": 1, "source": "synthetic", "mode": "blueprint"},
      "collections": [{"id": 0, "name": "c"}],
      "inputs": [{"id": 0, "name": "s", "collection_id": 0, "min_float": 0.0, "max_float": 1.0,
                 "candidate_bands": [{"max_float": 0.2, "price_cents": 100, "evidence_n": 1, "typical_float": 0.1}]}],
      "outcomes": [],
      "listings": []
    })");
    Band b = s.inputs[0].candidate_bands[0];
    std::vector<BpFillInput> fills = {{0, 1, b}};
    REQUIRE_FALSE(evaluate_blueprint(s, fills).has_value());
}

TEST_CASE("v1 snapshot regression: no candidate_bands, mode empty") {
    Snapshot s = load_snapshot("tests/fixtures/tiny_snapshot.json");
    REQUIRE(s.mode.empty());
    REQUIRE(s.slots == kSlots);
    REQUIRE(s.max_distinct == 3);
    for (auto& sk : s.inputs) REQUIRE(sk.candidate_bands.empty());
}
