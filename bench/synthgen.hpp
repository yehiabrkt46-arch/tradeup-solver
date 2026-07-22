#pragma once
#include <cstdint>
#include <nlohmann/json.hpp>

namespace tus {
struct SynthParams {
    uint64_t seed = 42;
    int collections = 4;
    int skins_per_col = 3;
    int listings_per_skin = 5;
    int outcomes_per_col = 2;
};
nlohmann::json synth_snapshot_json(const SynthParams& p);
} // namespace tus
