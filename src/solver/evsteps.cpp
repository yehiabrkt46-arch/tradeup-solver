#include "solver/evsteps.hpp"
#include <algorithm>
#include "kernel/floatmath.hpp"

namespace tus {

double EvSteps::ev_at(double nd) const {
    nd = std::clamp(nd, 0.0, 1.0);
    const auto it = std::upper_bound(lo_.begin(), lo_.end(), nd);
    return ev_[static_cast<size_t>(it - lo_.begin()) - 1];
}

double EvSteps::max_in(double lo, double hi) const {
    lo = std::clamp(lo, 0.0, 1.0);
    hi = std::clamp(hi, 0.0, 1.0);
    const auto a = std::upper_bound(lo_.begin(), lo_.end(), lo) - lo_.begin() - 1;
    const auto b = std::upper_bound(lo_.begin(), lo_.end(), hi) - lo_.begin() - 1;
    double m = ev_[static_cast<size_t>(a)];
    for (auto i = a + 1; i <= b; ++i) m = std::max(m, ev_[static_cast<size_t>(i)]);
    return m;
}

EvSteps build_evsteps(const Snapshot& s,
                      const std::vector<std::pair<ColId, int>>& split) {
    std::vector<double> brks{0.0};
    int total = 0;
    for (const auto& [col, cnt] : split) total += cnt;
    for (const auto& [col, cnt] : split) {
        (void)cnt;
        for (const Outcome* o : s.outcomes_by_col.at(col)) {
            const double rng = o->max_float - o->min_float;
            if (rng <= 0.0) continue;
            for (int b = 0; b < kNumConds - 1; ++b) {
                const double nd = (kBandHi[b] - o->min_float) / rng;
                if (nd > 0.0 && nd < 1.0) brks.push_back(nd);
            }
        }
    }
    std::sort(brks.begin(), brks.end());
    brks.erase(std::unique(brks.begin(), brks.end()), brks.end());

    EvSteps steps;
    steps.lo_ = brks;
    steps.ev_.reserve(brks.size());
    for (size_t bi = 0; bi < brks.size(); ++bi) {
        // Sample each segment at its MIDPOINT: sampling exactly at a breakpoint is
        // FP-fragile (output_float may reconstruct a float one ulp below the wear
        // boundary the breakpoint was solved for, yielding the wrong band for the
        // whole segment and a non-admissible EV bound). The midpoint is interior by
        // half the segment width, so band classification is robust.
        const double hi = (bi + 1 < brks.size()) ? brks[bi + 1] : 1.0;
        const double nd = 0.5 * (brks[bi] + hi);
        double ev = 0.0;
        for (const auto& [col, cnt] : split) {
            const auto& outs = s.outcomes_by_col.at(col);
            const double per = (static_cast<double>(cnt) / total) / outs.size();
            for (const Outcome* o : outs) {
                const double f = output_float(nd, o->min_float, o->max_float);
                const int64_t v = o->value_cents[static_cast<int>(condition_of(f))];
                ev += per * static_cast<double>(v == kNoValue ? 0 : v);
            }
        }
        steps.ev_.push_back(ev);
    }
    return steps;
}

} // namespace tus
