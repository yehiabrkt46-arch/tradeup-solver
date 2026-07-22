#pragma once
#include <vector>
#include "core/types.hpp"

namespace tus {

// Piecewise-constant EV as a function of avg normalized float (nd in [0,1])
// for a FIXED split. Segment i covers [lo_[i], lo_[i+1]); last extends to 1.0.
class EvSteps {
  public:
    double ev_at(double nd) const;             // EV of the segment containing nd
    double max_in(double lo, double hi) const; // max segment EV intersecting [lo,hi]
    std::vector<double> lo_;                   // ascending, lo_[0] == 0.0
    std::vector<double> ev_;                   // same size
};

EvSteps build_evsteps(const Snapshot& s,
                      const std::vector<std::pair<ColId, int>>& split);

} // namespace tus
