#pragma once
#include <algorithm>
#include "core/types.hpp"

namespace tus {

// Engine parity: engine/floatmath.py. Zero/negative range contributes 0.0.
inline double normalized(const Skin& s, double f) {
    const double rng = s.max_float - s.min_float;
    return rng > 0.0 ? (f - s.min_float) / rng : 0.0;
}

inline double output_float(double avg_norm, double out_min, double out_max) {
    const double out = out_min + avg_norm * (out_max - out_min);
    return std::clamp(out, out_min, out_max);
}

// Bands are [lo, hi): first band whose hi exceeds f. f>=0.45 -> BS.
inline constexpr double kBandHi[kNumConds] = {0.07, 0.15, 0.38, 0.45, 1.0};

inline Cond condition_of(double f) {
    for (int i = 0; i < kNumConds - 1; ++i)
        if (f < kBandHi[i]) return static_cast<Cond>(i);
    return Cond::BS;
}

} // namespace tus
