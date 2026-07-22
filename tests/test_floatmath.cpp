#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include "kernel/floatmath.hpp"
using namespace tus;
using Catch::Approx;

TEST_CASE("normalized maps within range") {
    Skin s{0, "x", 0, 0.06, 0.80};
    REQUIRE(normalized(s, 0.06) == Approx(0.0));
    REQUIRE(normalized(s, 0.80) == Approx(1.0));
    REQUIRE(normalized(s, 0.43) == Approx((0.43 - 0.06) / 0.74));
}

TEST_CASE("normalized zero-range contributes 0 (engine parity)") {
    Skin s{0, "x", 0, 0.5, 0.5};
    REQUIRE(normalized(s, 0.5) == Approx(0.0));
}

TEST_CASE("output_float maps and clamps") {
    REQUIRE(output_float(0.5, 0.0, 0.5) == Approx(0.25));
    REQUIRE(output_float(0.0, 0.1, 0.6) == Approx(0.1));
    REQUIRE(output_float(1.0, 0.1, 0.6) == Approx(0.6));
    REQUIRE(output_float(1.0000001, 0.1, 0.6) == Approx(0.6)); // clamp guards fp drift
}

TEST_CASE("condition bands are [lo, hi)") {
    REQUIRE(condition_of(0.0) == Cond::FN);
    REQUIRE(condition_of(0.0699999) == Cond::FN);
    REQUIRE(condition_of(0.07) == Cond::MW);   // boundary belongs to upper band
    REQUIRE(condition_of(0.15) == Cond::FT);
    REQUIRE(condition_of(0.38) == Cond::WW);
    REQUIRE(condition_of(0.45) == Cond::BS);
    REQUIRE(condition_of(1.0) == Cond::BS);
}
