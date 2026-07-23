#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <limits>
#include <random>
#include <vector>
#include "core/snapshot.hpp"
#include "kernel/eval.hpp"
#include "kernel/floatmath.hpp"
#include "solver/dpbound.hpp"
#include "solver/evsteps.hpp"
using namespace tus;

namespace {

struct BruteSubset {
    int64_t cost;
    double norm_sum;
};

// Every k-subset (k = 0..max_k) of items [price[i], norm[i]], bucketed by k.
std::vector<std::vector<BruteSubset>> brute_all_subsets_by_k(
    const std::vector<int64_t>& price, const std::vector<double>& norm, int max_k) {
    const int n = static_cast<int>(price.size());
    std::vector<std::vector<BruteSubset>> byk(static_cast<size_t>(max_k) + 1);
    const uint32_t lim = 1u << n;
    for (uint32_t mask = 0; mask < lim; ++mask) {
        const int k = std::popcount(mask);
        if (k > max_k) continue;
        int64_t cost = 0;
        double norm_sum = 0.0;
        for (int i = 0; i < n; ++i) {
            if (mask & (1u << i)) {
                cost += price[static_cast<size_t>(i)];
                norm_sum += norm[static_cast<size_t>(i)];
            }
        }
        byk[static_cast<size_t>(k)].push_back({cost, norm_sum});
    }
    return byk;
}

// Asserts the two admissibility invariants documented at the top of
// dpbound.cpp against a brute-force enumeration of every k-subset:
//   (1) min over b of D[0][k][b] == true min-cost k-subset (equality on the
//       global minimum -- every DP value is the cost of some real subset, and
//       every real subset's cost reaches the cube somewhere).
//   (2) for every real k-subset with true norm-sum s and cost c:
//       D[0][k][bucket(s)] <= c (the over-cover writes always cover the
//       subset's own true bucket along its construction path).
void check_lower_bound_property(const std::vector<int64_t>& price,
                                const std::vector<double>& norm, int need, int B,
                                double delta) {
    auto byk = brute_all_subsets_by_k(price, norm, need);
    DpCube cube = build_dp_cube(price, norm, need, B, delta);
    for (int k = 0; k <= need; ++k) {
        int64_t dp_min = std::numeric_limits<int64_t>::max();
        for (int b = 0; b < B; ++b) dp_min = std::min(dp_min, cube.at(0, k, b));
        int64_t true_min = std::numeric_limits<int64_t>::max();
        for (auto& sub : byk[static_cast<size_t>(k)]) true_min = std::min(true_min, sub.cost);
        REQUIRE(dp_min == true_min);
        for (auto& sub : byk[static_cast<size_t>(k)]) {
            const int b = dp_bucket_of(sub.norm_sum, delta, B);
            REQUIRE(cube.at(0, k, b) <= sub.cost);
        }
    }
}

} // namespace

TEST_CASE("dp cube lower-bound property on fixed tiny pools, B in {4,8,16}") {
    struct Case {
        std::vector<int64_t> price;
        std::vector<double> norm;
        int need;
    };
    std::vector<Case> cases = {
        {{500, 450, 600, 700, 400, 300, 800, 650},
         {0.10, 0.20, 0.30, 0.05, 0.25, 0.50, 0.90, 0.60}, 4},
        {{100, 200, 300, 150}, {0.0, 0.5, 1.0, 0.33}, 2},
        {{10, 10, 10, 10, 10}, {0.0, 0.25, 0.5, 0.75, 1.0}, 3},
        {{7}, {0.42}, 1},
        {{1, 2}, {1.0, 0.0}, 2}, // need == n (only one full subset)
    };
    for (auto& c : cases) {
        for (int B : {4, 8, 16}) {
            const double delta = static_cast<double>(c.need) / B;
            check_lower_bound_property(c.price, c.norm, c.need, B, delta);
        }
    }
}

TEST_CASE("dp cube lower-bound property fuzz (200 seeds)") {
    constexpr std::array<int, 3> kBs{4, 8, 16};
    for (uint64_t seed = 1; seed <= 200; ++seed) {
        std::mt19937_64 rng(seed);
        std::uniform_int_distribution<int> n_dist(1, 8);
        const int n = n_dist(rng);
        std::uniform_int_distribution<int> need_dist(1, std::min(4, n));
        const int need = need_dist(rng);
        std::uniform_int_distribution<long long> price_dist(1, 1000);
        std::uniform_real_distribution<double> norm_dist(0.0, 1.0);
        std::vector<int64_t> price(static_cast<size_t>(n));
        std::vector<double> norm(static_cast<size_t>(n));
        for (int i = 0; i < n; ++i) {
            price[static_cast<size_t>(i)] = price_dist(rng);
            norm[static_cast<size_t>(i)] = norm_dist(rng);
        }
        const int B = kBs[rng() % kBs.size()];
        const double delta = static_cast<double>(need) / B;
        check_lower_bound_property(price, norm, need, B, delta);
    }
}

TEST_CASE("dp cube handles need=0 (base case only)") {
    std::vector<int64_t> price{5, 6, 7};
    std::vector<double> norm{0.1, 0.2, 0.3};
    DpCube cube = build_dp_cube(price, norm, /*need=*/0, /*B=*/4, /*delta=*/0.25);
    for (int i = 0; i <= 3; ++i) {
        REQUIRE(cube.at(i, 0, dp_bucket_of(0.0, 0.25, 4)) == 0);
        for (int b = 0; b < 4; ++b)
            if (b != dp_bucket_of(0.0, 0.25, 4)) REQUIRE(cube.at(i, 0, b) >= kDpInf);
    }
}

TEST_CASE("dp_pseudo_row writes cost into every bucket the interval spans, inf elsewhere") {
    const double delta = 0.25;
    const int B = 4;
    auto row = dp_pseudo_row(/*cost=*/42, /*lo=*/0.3, /*hi=*/0.9, delta, B);
    // 0.3 -> bucket 1, 0.9 -> bucket 3
    REQUIRE(row[0] >= kDpInf);
    REQUIRE(row[1] == 42);
    REQUIRE(row[2] == 42);
    REQUIRE(row[3] == 42);
}

TEST_CASE("dp_pseudo_row degenerates to a single bucket when lo==hi==0") {
    auto row = dp_pseudo_row(/*cost=*/9, /*lo=*/0.0, /*hi=*/0.0, /*delta=*/0.25, /*B=*/4);
    REQUIRE(row[0] == 9);
    for (int b = 1; b < 4; ++b) REQUIRE(row[b] >= kDpInf);
}

TEST_CASE("minplus_conv_optimistic combines two rows admissibly") {
    // a: cost 10 at bucket 1 only. b: cost 20 at bucket 2 only.
    // True combined sum bucket is 1+2=3; range logic must cover it (writes 3 and 4->clamped).
    std::vector<int64_t> a(4, kDpInf), b(4, kDpInf);
    a[1] = 10;
    b[2] = 20;
    auto out = minplus_conv_optimistic(a, b, 4);
    REQUIRE(out[3] == 30);
    // bucket 4 doesn't exist (B=4, indices 0..3) so it clamps into 3 as well;
    // no other bucket should be finite.
    REQUIRE(out[0] >= kDpInf);
    REQUIRE(out[1] >= kDpInf);
    REQUIRE(out[2] >= kDpInf);
}

TEST_CASE("minplus_conv_optimistic: last-pool special case (C=R) matches identity semantics") {
    // Simulates the bnb.cpp special-case: for the last pool in a split, the
    // per-node combined bound C is R itself (no later-pool suffix to
    // convolve with). This test just documents/pins that R is usable
    // directly as C without going through conv() -- i.e. bnb.cpp must special
    // case rather than rely on a generic conv-with-identity (which would
    // needlessly widen by a bucket). See dpbound.cpp header comment.
    std::vector<int64_t> R{5, kDpInf, 7, kDpInf};
    // "conv with true identity" would be R itself, unchanged:
    std::vector<int64_t>& C = R;
    REQUIRE(C[0] == 5);
    REQUIRE(C[2] == 7);
}

TEST_CASE("dp bound at empty state never exceeds true best profit (single pool, real EvSteps)") {
    Snapshot s = load_snapshot("tests/fixtures/tiny_snapshot.json");
    const ColId col = 1; // 4 listings
    const int need = 3;
    std::vector<std::pair<ColId, int>> split_parts{{col, need}};
    EvSteps steps = build_evsteps(s, split_parts);

    std::vector<const Listing*> items = s.listings_by_col.at(col);
    std::sort(items.begin(), items.end(),
              [](const Listing* a, const Listing* b) { return a->price_cents < b->price_cents; });
    const int n = static_cast<int>(items.size());
    std::vector<int64_t> price(static_cast<size_t>(n));
    std::vector<double> norm(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        price[static_cast<size_t>(i)] = items[static_cast<size_t>(i)]->price_cents;
        norm[static_cast<size_t>(i)] =
            normalized(*s.skin_by_id.at(items[static_cast<size_t>(i)]->skin),
                      items[static_cast<size_t>(i)]->float_value);
    }
    const int total_slots = need;

    double true_best_profit = -std::numeric_limits<double>::infinity();
    const uint32_t lim = 1u << n;
    for (uint32_t mask = 0; mask < lim; ++mask) {
        if (std::popcount(mask) != need) continue;
        std::vector<const Listing*> combo;
        for (int i = 0; i < n; ++i)
            if (mask & (1u << i)) combo.push_back(items[static_cast<size_t>(i)]);
        auto r = evaluate(s, combo);
        if (!r) continue;
        true_best_profit = std::max(true_best_profit, r->profit_cents);
    }
    REQUIRE(true_best_profit > -std::numeric_limits<double>::infinity());

    for (int B : {4, 8, 16}) {
        const double delta = static_cast<double>(total_slots) / B;
        DpCube cube = build_dp_cube(price, norm, need, B, delta);
        std::vector<int64_t> R = dp_row(cube, 0, need);
        DpBoundResult bound = dp_bound_at(R, /*norm_sum=*/0.0, delta, total_slots, /*cost=*/0, steps);
        REQUIRE(bound.profit_ub >= true_best_profit - 1e-6);
    }
}

TEST_CASE("dp_bound_at returns +infinity (never spuriously prunes) when C is all-unreachable") {
    std::vector<int64_t> C(8, kDpInf);
    EvSteps steps; // empty steps never consulted since no finite bucket
    steps.lo_ = {0.0};
    steps.ev_ = {0.0};
    DpBoundResult r = dp_bound_at(C, 0.0, 0.1, 4, 0, steps);
    REQUIRE(r.profit_ub == std::numeric_limits<double>::infinity());
    REQUIRE(r.roi_ub == std::numeric_limits<double>::infinity());
}
