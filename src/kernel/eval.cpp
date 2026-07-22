#include "kernel/eval.hpp"
#include <map>
#include "kernel/floatmath.hpp"

namespace tus {

std::optional<EvalResult> evaluate(const Snapshot& s, std::span<const Listing* const> combo) {
    if (combo.empty()) return std::nullopt;
    EvalResult r;
    double norm_sum = 0.0;
    std::map<ColId, int> per_col; // ordered: deterministic iteration
    for (const Listing* l : combo) {
        r.cost_cents += l->price_cents;
        norm_sum += normalized(*s.skin_by_id.at(l->skin), l->float_value);
        per_col[l->collection] += 1;
    }
    const double total = static_cast<double>(combo.size());
    r.avg_norm = norm_sum / total;

    for (const auto& [col, cnt] : per_col) {
        auto it = s.outcomes_by_col.find(col);
        if (it == s.outcomes_by_col.end() || it->second.empty()) return std::nullopt;
        const double per_outcome = (cnt / total) / static_cast<double>(it->second.size());
        for (const Outcome* o : it->second) {
            const double f = output_float(r.avg_norm, o->min_float, o->max_float);
            const int64_t v = o->value_cents[static_cast<int>(condition_of(f))];
            r.ev_cents += per_outcome * static_cast<double>(v == kNoValue ? 0 : v);
        }
    }
    r.profit_cents = r.ev_cents - static_cast<double>(r.cost_cents);
    r.roi = r.profit_cents / static_cast<double>(r.cost_cents);
    return r;
}

} // namespace tus
