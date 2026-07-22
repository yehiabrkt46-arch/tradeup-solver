#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include "core/snapshot.hpp"
#include "kernel/eval.hpp"
#include "kernel/floatmath.hpp"
using namespace tus;
using Catch::Approx;

TEST_CASE("evaluate matches hand computation on tiny fixture") {
    Snapshot s = load_snapshot("tests/fixtures/tiny_snapshot.json");
    std::vector<const Listing*> combo;
    for (const auto& l : s.listings) combo.push_back(&l);

    auto r = evaluate(s, combo);
    REQUIRE(r.has_value());
    REQUIRE(r->cost_cents == 2950); // 500+450+600+700+400+300
    // norms: skin0 [0,1]: 0.10, 0.20 ; skin1 [0.06,0.8]: (0.30-0.06)/0.74
    // skin2 [0,0.5]: 0.05/0.5=0.10, 0.25/0.5=0.50 ; skin3 [0.1,0.9]: (0.5-0.1)/0.8=0.50
    const double avg = (0.10 + 0.20 + (0.30 - 0.06) / 0.74 + 0.10 + 0.50 + 0.50) / 6.0;
    REQUIRE(r->avg_norm == Approx(avg));
    // Col A: p=3/6 over 1 outcome; Col B: p=3/6 over 2 outcomes (0.25 each)
    const double fA = output_float(avg, 0.00, 0.70);
    const double fH = output_float(avg, 0.05, 0.65);
    const double fL = output_float(avg, 0.00, 1.00);
    auto val = [&](SkinId id, double f) -> int64_t {
        for (auto& o : s.outcomes)
            if (o.id == id) {
                int64_t v = o.value_cents[(int)condition_of(f)];
                return v == kNoValue ? 0 : v;
            }
        return -999;
    };
    const double ev = 0.5 * val(100, fA) + 0.25 * val(101, fH) + 0.25 * val(102, fL);
    REQUIRE(r->ev_cents == Approx(ev));
    REQUIRE(r->profit_cents == Approx(ev - 2950));
    REQUIRE(r->roi == Approx((ev - 2950) / 2950.0));
}

TEST_CASE("invalid when an input collection has no outcomes") {
    Snapshot s = load_snapshot_from_string(R"({
      "meta": {"schema_version": 1, "source": "synthetic"},
      "collections": [{"id": 0, "name": "c"}],
      "inputs": [{"id": 0, "name": "s", "collection_id": 0, "min_float": 0.0, "max_float": 1.0}],
      "outcomes": [],
      "listings": [{"id": 1, "skin_id": 0, "float_value": 0.5, "price_cents": 100}]
    })");
    std::vector<const Listing*> combo{&s.listings[0]};
    REQUIRE_FALSE(evaluate(s, combo).has_value());
}

TEST_CASE("missing condition value contributes zero") {
    Snapshot s = load_snapshot("tests/fixtures/tiny_snapshot.json");
    // two Col B listings with norm 0.5 each: ids 1004 (0.25 on [0,0.5]), 1005 (0.5 on [0.1,0.9])
    const Listing *a = nullptr, *b = nullptr;
    for (auto& l : s.listings) {
        if (l.id == 1004) a = &l;
        if (l.id == 1005) b = &l;
    }
    std::vector<const Listing*> combo{a, b};
    auto r = evaluate(s, combo);
    REQUIRE(r.has_value());
    REQUIRE(r->avg_norm == Approx(0.5));
    // B Out Hi: f = 0.05+0.6*0.5 = 0.35 -> FT (40000). B Out Lo: f=0.5 -> BS (2000).
    REQUIRE(r->ev_cents == Approx(0.5 * 40000 + 0.5 * 2000));
}
