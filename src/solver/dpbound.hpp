#pragma once
#include <cstdint>
#include <limits>
#include <vector>
#include "solver/evsteps.hpp"

namespace tus {

// See dpbound.cpp for the full admissibility argument. Values >= kDpInf mean
// "unreachable" (never a real cost); kDpInf is chosen small enough that
// summing two finite (real-cost) values or a finite value with itself can
// never overflow int64_t, yet large enough that no realistic price sum
// approaches it.
inline constexpr int64_t kDpInf = std::numeric_limits<int64_t>::max() / 4;

// bucket(s) = clamp(floor(s/delta), 0, B-1). delta must be > 0.
int dp_bucket_of(double s, double delta, int B);

// Suffix DP cube for ONE pool. D[i][k][b] is a LOWER BOUND on the min total
// price of choosing k items from items[i..n) whose true norm-sum maps to
// bucket b (or an adjacent over-covered bucket -- see dpbound.cpp). Stored as
// a full (n+1) x (need+1) x B cube because callers (bnb.cpp's dfs) query an
// arbitrary current index i, not just i=0.
struct DpCube {
    int n = 0;
    int need = 0;
    int B = 0;
    double delta = 0.0;
    std::vector<int64_t> data; // size (n+1)*(need+1)*B, flattened [i][k][b]

    int64_t at(int i, int k, int b) const;
    int64_t& at(int i, int k, int b);
};

DpCube build_dp_cube(const std::vector<int64_t>& price, const std::vector<double>& norm,
                     int need, int B, double delta);

// D[i][k][.] as a fresh B-length vector (a "row").
std::vector<int64_t> dp_row(const DpCube& cube, int i, int k);

// Same as dp_row but writes into a caller-owned buffer (resized to cube.B if
// needed) instead of allocating a fresh vector every call. Used on the hot
// per-node dfs path (see bnb.cpp) where dp_row's per-call heap allocation was
// a measurable share of the M5 always-on slowdown; dp_row itself is kept for
// the once-per-split suffix_S setup and existing tests, and just forwards to
// this.
void dp_row_into(const DpCube& cube, int i, int k, std::vector<int64_t>& out);

// A single-cost "pseudo row": `cost` (a valid lower bound regardless of
// norm-sum, e.g. a cheapest-k price) written into every bucket whose range
// intersects [lo, hi], +inf elsewhere. Used for pools that didn't get a full
// DP cube (dp_state_cap fallback) so they still compose with real DP rows via
// minplus_conv_optimistic -- this is exactly the M2 bound's
// [need*sfx_min_norm, need*sfx_max_norm] / cheapest-k-cost pair, reshaped into
// DP-row form.
std::vector<int64_t> dp_pseudo_row(int64_t cost, double lo, double hi, double delta, int B);

// Scratch-buffer version of dp_pseudo_row (see dp_row_into's comment).
void dp_pseudo_row_into(int64_t cost, double lo, double hi, double delta, int B,
                        std::vector<int64_t>& out);

// Optimistic (widen-both-buckets) min-plus convolution of two B-length rows
// over the bucket axis. See dpbound.cpp for why writing into both b1+b2 and
// b1+b2+1 (clamped to B-1) keeps the result an admissible (possibly loose)
// lower bound.
std::vector<int64_t> minplus_conv_optimistic(const std::vector<int64_t>& a,
                                              const std::vector<int64_t>& b, int B);

// Scratch-buffer version of minplus_conv_optimistic (see dp_row_into's
// comment). `out` must not alias `a` or `b`.
void minplus_conv_optimistic_into(const std::vector<int64_t>& a, const std::vector<int64_t>& b,
                                  int B, std::vector<int64_t>& out);

struct DpBoundResult {
    double profit_ub;
    double roi_ub;
};

// Combined-bound query at a search node. C is the (already convolved) bucket
// array representing the lower-bound cost of completing every not-yet-filled
// pool for each possible remaining-norm-sum bucket; norm_sum is the EXACT
// partial normalized-float sum accumulated so far; cost is the EXACT partial
// price accumulated so far. total_slots is the split's slot count (for
// dividing to nd). steps is the split's EvSteps.
//
// Returns +infinity for a bound whose max is taken over zero finite buckets
// (should never happen for a reachable node -- every pool has enough items
// left by construction -- but +infinity is the safe default: it can never
// cause a spurious prune, only fail to add pruning power).
DpBoundResult dp_bound_at(const std::vector<int64_t>& C, double norm_sum, double delta,
                         int total_slots, int64_t cost, const EvSteps& steps);

} // namespace tus
