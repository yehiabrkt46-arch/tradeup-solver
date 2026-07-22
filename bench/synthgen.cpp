#include "bench/synthgen.hpp"
#include <random>

namespace tus {

nlohmann::json synth_snapshot_json(const SynthParams& p) {
    std::mt19937_64 rng(p.seed);
    auto uni = [&](double a, double b) {
        return std::uniform_real_distribution<double>(a, b)(rng);
    };
    auto int_in = [&](int a, int b) { return std::uniform_int_distribution<int>(a, b)(rng); };
    nlohmann::json cols = nlohmann::json::array(), ins = nlohmann::json::array(),
                   outs = nlohmann::json::array(), lists = nlohmann::json::array();
    static const char* kCondNames[] = {"Factory New", "Minimal Wear", "Field-Tested",
                                       "Well-Worn", "Battle-Scarred"};
    int sid = 0;
    int64_t lid = 1000;
    for (int c = 0; c < p.collections; ++c) {
        cols.push_back({{"id", c}, {"name", "Synth Col " + std::to_string(c)}});
        for (int k = 0; k < p.skins_per_col; ++k) {
            const double lo = uni(0.0, 0.15), hi = uni(0.55, 1.0);
            ins.push_back({{"id", sid}, {"name", "In " + std::to_string(sid)},
                           {"collection_id", c}, {"min_float", lo}, {"max_float", hi}});
            for (int l = 0; l < p.listings_per_skin; ++l) {
                const double f = uni(lo, hi);
                // price loosely anti-correlated with float (lower float dearer)
                const int64_t price =
                    50 + static_cast<int64_t>(uni(0.0, 5000.0) * (1.6 - (f - lo) / (hi - lo)));
                lists.push_back({{"id", lid++}, {"skin_id", sid}, {"float_value", f},
                                 {"price_cents", price}});
            }
            ++sid;
        }
        for (int o = 0; o < p.outcomes_per_col; ++o) {
            const double lo = uni(0.0, 0.1), hi = uni(0.6, 1.0);
            nlohmann::json values;
            int64_t v = int_in(20000, 900000); // FN value; decays by wear
            for (int b = 0; b < 5; ++b) {
                if (uni(0.0, 1.0) < 0.9) values[kCondNames[b]] = v;
                v = static_cast<int64_t>(static_cast<double>(v) * uni(0.35, 0.8));
                if (v < 1) v = 1;
            }
            outs.push_back({{"id", 100000 + sid}, {"name", "Out " + std::to_string(sid)},
                            {"collection_id", c}, {"min_float", lo}, {"max_float", hi},
                            {"values", values}});
            ++sid;
        }
    }
    return {{"meta", {{"schema_version", 1}, {"source", "synthetic"},
                      {"exported_at", "2026-01-01T00:00:00Z"}, {"seed", p.seed}}},
            {"collections", cols}, {"inputs", ins}, {"outcomes", outs}, {"listings", lists}};
}

} // namespace tus
