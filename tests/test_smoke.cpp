#include <catch2/catch_test_macros.hpp>
#include "core/types.hpp"

TEST_CASE("types compile and constants hold") {
    REQUIRE(tus::kSlots == 10);
    REQUIRE(tus::kNumConds == 5);
}
