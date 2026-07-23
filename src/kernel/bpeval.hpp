#pragma once
#include <optional>
#include <span>
#include <vector>
#include "core/types.hpp"

namespace tus {

// One distinct skin in a blueprint composition: `count` copies bought at
// `band` (one of that skin's candidate_bands).
struct BpFillInput {
    SkinId skin;
    int count;
    Band band;
};

struct BpScenario {
    int64_t cost_cents = 0;
    double avg_norm = 0.0;
    double ev_cents = 0.0;
    double profit_cents = 0.0;
    double roi = 0.0;
};

struct BpEvalResult {
    BpScenario floor;   // every input lands at its band's max_float (adverse cap)
    BpScenario upside;  // every input lands at its band's typical_float (report-only)
};

// Evaluate one blueprint composition x fill (counts sum to any n>=1; production
// contracts use meta.slots). Cost is identical between floor/upside (same
// band price either way); only the realized float -- and thus EV -- differs.
// Odds math (per-collection probability weighting) is identical to
// kernel/eval.hpp::evaluate(): nullopt when any input's collection has no
// outcomes (engine: invalid trade-up).
std::optional<BpEvalResult> evaluate_blueprint(const Snapshot& s,
                                               std::span<const BpFillInput> inputs);

} // namespace tus
