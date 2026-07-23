#include "kernel/bpeval.hpp"
#include <map>
#include "kernel/floatmath.hpp"

namespace tus {

namespace {

// Mirrors kernel/eval.hpp::evaluate() exactly: a single trade-up-wide average
// normalized float feeds every output's float via output_float(); probability
// mass per collection is (count-in-that-collection / total) split evenly
// across that collection's outcomes.
BpScenario compute_scenario(const Snapshot& s, std::span<const BpFillInput> inputs,
                            bool use_typical) {
    BpScenario r;
    double norm_sum = 0.0;
    int64_t total_count = 0;
    std::map<ColId, int> per_col; // ordered: deterministic iteration

    for (const auto& in : inputs) {
        const Skin& sk = *s.skin_by_id.at(in.skin);
        const double f = use_typical ? in.band.typical_float : in.band.max_float;
        norm_sum += static_cast<double>(in.count) * normalized(sk, f);
        r.cost_cents += static_cast<int64_t>(in.count) * in.band.price_cents;
        per_col[sk.collection] += in.count;
        total_count += in.count;
    }
    const double total = static_cast<double>(total_count);
    r.avg_norm = total > 0.0 ? norm_sum / total : 0.0;

    for (const auto& [col, cnt] : per_col) {
        auto it = s.outcomes_by_col.find(col);
        if (it == s.outcomes_by_col.end() || it->second.empty()) continue; // caller pre-checked
        const double per_outcome = (static_cast<double>(cnt) / total) / static_cast<double>(it->second.size());
        for (const Outcome* o : it->second) {
            const double f = output_float(r.avg_norm, o->min_float, o->max_float);
            const int64_t v = o->value_cents[static_cast<int>(condition_of(f))];
            r.ev_cents += per_outcome * static_cast<double>(v == kNoValue ? 0 : v);
        }
    }
    r.profit_cents = r.ev_cents - static_cast<double>(r.cost_cents);
    r.roi = r.cost_cents != 0 ? r.profit_cents / static_cast<double>(r.cost_cents) : 0.0;
    return r;
}

} // namespace

std::optional<BpEvalResult> evaluate_blueprint(const Snapshot& s,
                                               std::span<const BpFillInput> inputs) {
    if (inputs.empty()) return std::nullopt;
    for (const auto& in : inputs) {
        auto sit = s.skin_by_id.find(in.skin);
        if (sit == s.skin_by_id.end()) return std::nullopt;
        auto oit = s.outcomes_by_col.find(sit->second->collection);
        if (oit == s.outcomes_by_col.end() || oit->second.empty()) return std::nullopt;
        if (in.count <= 0) return std::nullopt;
    }
    BpEvalResult out;
    out.floor = compute_scenario(s, inputs, false);
    out.upside = compute_scenario(s, inputs, true);
    return out;
}

} // namespace tus
