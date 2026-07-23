// ADMISSIBILITY ARGUMENT (bucketed DP completion bound)
// ------------------------------------------------------
// Fix B buckets over the normalized-float SUM (not average), width
// delta = max_possible_norm_sum / B (max_possible_norm_sum = total_slots*1.0,
// since every norm is in [0,1]). bucket(s) = clamp(floor(s/delta), 0, B-1).
//
// Per pool, D[i][k][b] is built by the standard suffix subset-cost DP
// (choose k of items[i..n)) with ONE twist: instead of tracking the exact
// norm-sum as a real number (which would need unbounded state), every partial
// sum is rounded down into a bucket index, and whenever a "take item i" step
// would place a running sum whose bucket is ambiguous -- because the SOURCE
// bucket b' only says the prior sum was SOMEWHERE in [b'*delta, (b'+1)*delta)
// -- the true new sum after adding norm[i] lands somewhere in
//   [b'*delta + norm[i], (b'+1)*delta + norm[i])
// which spans at most two bucket indices (an interval of width `delta`
// straddles at most two buckets of width `delta`). We write the candidate
// cost into BOTH of those buckets with min(). This is the "optimistic
// over-cover": a state becomes reachable (cost-wise) in a bucket that the
// specific witness subset's true sum may or may not actually fall into, but
// crucially the bucket the witness's true sum DOES fall into is always one
// of the two we wrote to. So:
//
//   INVARIANT: for every real k-subset S of items[i..n) with cost c(S) and
//   true norm-sum s(S), D[i][k][bucket(s(S))] <= c(S).
//
// Proof by induction on n-i (suffix length). Base: i=n, only S={} (k=0),
// s=0, c=0, and D[n][0][bucket(0)] = 0 by construction. Step: any k-subset S
// of items[i..n) either skips item i (S is also a subset of items[i+1..n);
// by induction D[i+1][k][bucket(s(S))] <= c(S), and the "skip" copy carries
// that value forward to D[i][k][bucket(s(S))] unchanged) or takes item i
// (S = {i} union T, T a (k-1)-subset of items[i+1..n); by induction
// D[i+1][k-1][bucket(s(T))] <= c(T); our recurrence enumerates the source
// bucket b' = bucket(s(T)) and writes price[i]+D[i+1][k-1][b'] (<= price[i]+
// c(T) = c(S)) into bucket(b'*delta+norm[i]) and bucket((b'+1)*delta+norm[i]);
// since s(T) in [b'*delta,(b'+1)*delta), s(S) = s(T)+norm[i] lies in
// [b'*delta+norm[i], (b'+1)*delta+norm[i]), so bucket(s(S)) is exactly one of
// those two written buckets). QED.
//
// Consequences used by bnb.cpp:
//   * D never UNDER-states a real subset's cost at its own true bucket, so
//     using D[.][.][bucket] as a cost lower bound for anything landing in
//     that bucket is always safe (admissible) -- the bound may be LOOSE
//     (other, unrelated/costlier subsets may also have been min()'d into the
//     same bucket, or a subset may show up in an adjacent bucket instead of
//     its own), but never over-tight. Loose is safe; tight-when-it-shouldn't-
//     be is the only correctness bug to guard against, and the invariant
//     above rules that out structurally (every write is a real, achievable
//     cost, never fabricated).
//   * min over ALL buckets b of D[i][k][b] equals the true min-cost k-subset
//     of items[i..n): "<=" from the invariant applied to the min-cost subset,
//     ">=" because every value ever stored in the cube is literally
//     price[i]+... telescoped from real prices along a real recursion path,
//     i.e. the cost of some real k-subset, which cannot be less than the true
//     minimum. (Tested directly in test_dpbound.cpp.)
//
// Cross-pool combination (minplus_conv_optimistic) is the same argument one
// level up: bucket b1 from pool P's row represents a true sum in
// [b1*delta, (b1+1)*delta), bucket b2 from pool Q's row represents a true sum
// in [b2*delta, (b2+1)*delta); their sum lies in
// [(b1+b2)*delta, (b1+b2+2)*delta) -- an interval spanning exactly buckets
// {b1+b2, b1+b2+1} -- so writing the combined cost into both (clamped to
// B-1) preserves the same "true bucket is always covered" invariant.
//
// The final per-node query (dp_bound_at) widens by one more bucket on
// purpose ([norm_sum + b*delta, norm_sum + (b+2)*delta)) because C[b] may
// itself already be a convolution result whose witness's true bucket is b or
// b-1 (never higher) -- using [b*delta, (b+2)*delta) as the candidate
// completion-norm range is a conservative superset in all cases, so
// steps.max_in over that range is still a valid EV upper bound. Widening
// further than strictly necessary only ever makes the bound LOOSER (fewer
// prunes), never incorrect.
#include "solver/dpbound.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace tus {

int dp_bucket_of(double s, double delta, int B) {
    if (delta <= 0.0) return 0;
    int b = static_cast<int>(std::floor(s / delta));
    if (b < 0) b = 0;
    if (b > B - 1) b = B - 1;
    return b;
}

int64_t DpCube::at(int i, int k, int b) const {
    return data[static_cast<size_t>((static_cast<int64_t>(i) * (need + 1) + k)) *
               static_cast<size_t>(B) + static_cast<size_t>(b)];
}

int64_t& DpCube::at(int i, int k, int b) {
    return data[static_cast<size_t>((static_cast<int64_t>(i) * (need + 1) + k)) *
               static_cast<size_t>(B) + static_cast<size_t>(b)];
}

DpCube build_dp_cube(const std::vector<int64_t>& price, const std::vector<double>& norm,
                     int need, int B, double delta) {
    const int n = static_cast<int>(price.size());
    DpCube cube;
    cube.n = n;
    cube.need = need;
    cube.B = B;
    cube.delta = delta;
    cube.data.assign(static_cast<size_t>(n + 1) * static_cast<size_t>(need + 1) *
                         static_cast<size_t>(B),
                     kDpInf);
    cube.at(n, 0, dp_bucket_of(0.0, delta, B)) = 0;

    for (int i = n - 1; i >= 0; --i) {
        // skip: carry D[i+1][k][.] forward unchanged.
        for (int k = 0; k <= need; ++k)
            for (int b = 0; b < B; ++b) cube.at(i, k, b) = cube.at(i + 1, k, b);
        // take item i: fold every finite source bucket of D[i+1][k-1][.] into
        // the (up to) two buckets its post-take true sum range overlaps.
        const int64_t pi = price[static_cast<size_t>(i)];
        const double ni = norm[static_cast<size_t>(i)];
        for (int k = 1; k <= need; ++k) {
            for (int bp = 0; bp < B; ++bp) {
                const int64_t src = cube.at(i + 1, k - 1, bp);
                if (src >= kDpInf) continue;
                const int64_t cand = pi + src;
                const double lo = bp * delta + ni;
                const double hi = (bp + 1) * delta + ni;
                const int b_lo = dp_bucket_of(lo, delta, B);
                const int b_hi = dp_bucket_of(hi, delta, B);
                int64_t& d_lo = cube.at(i, k, b_lo);
                if (cand < d_lo) d_lo = cand;
                int64_t& d_hi = cube.at(i, k, b_hi);
                if (cand < d_hi) d_hi = cand;
            }
        }
    }
    return cube;
}

void dp_row_into(const DpCube& cube, int i, int k, std::vector<int64_t>& out) {
    out.resize(static_cast<size_t>(cube.B));
    for (int b = 0; b < cube.B; ++b) out[static_cast<size_t>(b)] = cube.at(i, k, b);
}

std::vector<int64_t> dp_row(const DpCube& cube, int i, int k) {
    std::vector<int64_t> row;
    dp_row_into(cube, i, k, row);
    return row;
}

void dp_pseudo_row_into(int64_t cost, double lo, double hi, double delta, int B,
                        std::vector<int64_t>& out) {
    out.assign(static_cast<size_t>(B), kDpInf);
    if (lo > hi) std::swap(lo, hi);
    const int b_lo = dp_bucket_of(lo, delta, B);
    const int b_hi = dp_bucket_of(hi, delta, B);
    for (int b = b_lo; b <= b_hi; ++b)
        if (cost < out[static_cast<size_t>(b)]) out[static_cast<size_t>(b)] = cost;
}

std::vector<int64_t> dp_pseudo_row(int64_t cost, double lo, double hi, double delta, int B) {
    std::vector<int64_t> row;
    dp_pseudo_row_into(cost, lo, hi, delta, B, row);
    return row;
}

void minplus_conv_optimistic_into(const std::vector<int64_t>& a, const std::vector<int64_t>& b,
                                  int B, std::vector<int64_t>& out) {
    out.assign(static_cast<size_t>(B), kDpInf);
    for (int b1 = 0; b1 < B; ++b1) {
        const int64_t av = a[static_cast<size_t>(b1)];
        if (av >= kDpInf) continue;
        for (int b2 = 0; b2 < B; ++b2) {
            const int64_t bv = b[static_cast<size_t>(b2)];
            if (bv >= kDpInf) continue;
            const int64_t cand = av + bv;
            int idx1 = b1 + b2;
            if (idx1 > B - 1) idx1 = B - 1;
            int idx2 = b1 + b2 + 1;
            if (idx2 > B - 1) idx2 = B - 1;
            int64_t& o1 = out[static_cast<size_t>(idx1)];
            if (cand < o1) o1 = cand;
            int64_t& o2 = out[static_cast<size_t>(idx2)];
            if (cand < o2) o2 = cand;
        }
    }
}

std::vector<int64_t> minplus_conv_optimistic(const std::vector<int64_t>& a,
                                              const std::vector<int64_t>& b, int B) {
    std::vector<int64_t> out;
    minplus_conv_optimistic_into(a, b, B, out);
    return out;
}

DpBoundResult dp_bound_at(const std::vector<int64_t>& C, double norm_sum, double delta,
                         int total_slots, int64_t cost, const EvSteps& steps) {
    double best_profit = std::numeric_limits<double>::infinity();
    double best_roi = std::numeric_limits<double>::infinity();
    bool any = false;
    for (size_t b = 0; b < C.size(); ++b) {
        if (C[b] >= kDpInf) continue;
        if (!any) {
            best_profit = -std::numeric_limits<double>::infinity();
            best_roi = -std::numeric_limits<double>::infinity();
            any = true;
        }
        const double total_cost = static_cast<double>(cost + C[b]);
        const double bd = static_cast<double>(b) * delta;
        const double nd_lo = std::clamp((norm_sum + bd) / total_slots, 0.0, 1.0);
        const double nd_hi = std::clamp((norm_sum + bd + 2.0 * delta) / total_slots, 0.0, 1.0);
        const double ev = steps.max_in(nd_lo, nd_hi);
        best_profit = std::max(best_profit, ev - total_cost);
        best_roi = std::max(best_roi, ev / total_cost - 1.0);
    }
    return {best_profit, best_roi};
}

} // namespace tus
