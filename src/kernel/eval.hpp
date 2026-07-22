#pragma once
#include <optional>
#include <span>
#include <vector>
#include "core/types.hpp"

namespace tus {

struct EvalResult {
    int64_t cost_cents = 0;
    double avg_norm = 0.0;
    double ev_cents = 0.0;
    double profit_cents = 0.0;
    double roi = 0.0;
};

// Evaluate a concrete combo (any n>=1 listings; production contracts use kSlots).
// nullopt when any input collection has no outcomes (engine: invalid trade-up).
std::optional<EvalResult> evaluate(const Snapshot& s, std::span<const Listing* const> combo);

} // namespace tus
