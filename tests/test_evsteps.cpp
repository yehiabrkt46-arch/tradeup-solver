#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <algorithm>
#include "core/snapshot.hpp"
#include "kernel/floatmath.hpp"
#include "solver/evsteps.hpp"
using namespace tus;
using Catch::Approx;

namespace {
double pointwise(const Snapshot& s, const std::vector<std::pair<ColId, int>>& split, double nd) {
    double ev = 0.0;
    int total = 0;
    for (auto& [c, n] : split) total += n;
    for (const auto& [col, cnt] : split) {
        const auto& outs = s.outcomes_by_col.at(col);
        const double per = (static_cast<double>(cnt) / total) / outs.size();
        for (const Outcome* o : outs) {
            const double f = output_float(nd, o->min_float, o->max_float);
            const int64_t v = o->value_cents[(int)condition_of(f)];
            ev += per * (v == kNoValue ? 0 : v);
        }
    }
    return ev;
}
} // namespace

TEST_CASE("evsteps agrees with pointwise EV on a dense grid") {
    Snapshot s = load_snapshot("tests/fixtures/tiny_snapshot.json");
    std::vector<std::pair<ColId, int>> split{{0, 5}, {1, 5}};
    EvSteps steps = build_evsteps(s, split);
    for (int i = 0; i <= 1000; ++i) {
        const double nd = i / 1000.0;
        REQUIRE(steps.ev_at(nd) == Approx(pointwise(s, split, nd)).epsilon(1e-12));
    }
}

TEST_CASE("range max dominates pointwise over the range") {
    Snapshot s = load_snapshot("tests/fixtures/tiny_snapshot.json");
    std::vector<std::pair<ColId, int>> split{{0, 5}, {1, 5}};
    EvSteps steps = build_evsteps(s, split);
    double m = 0.0;
    for (int i = 300; i <= 700; ++i) m = std::max(m, steps.ev_at(i / 1000.0));
    REQUIRE(steps.max_in(0.3, 0.7) >= m - 1e-12);
    REQUIRE(steps.max_in(0.3, 0.7) == Approx(m).margin(1e-9));
    REQUIRE(steps.max_in(0.5, 0.5) == Approx(steps.ev_at(0.5)));
    REQUIRE(steps.max_in(-1.0, 2.0) == Approx(steps.max_in(0.0, 1.0)));
}
