#pragma once
#include <cstdint>
#include <string>
#include <nlohmann/json.hpp>

namespace tus {
struct SynthParams {
    uint64_t seed = 42;
    int collections = 4;
    int skins_per_col = 3;
    int listings_per_skin = 5;
    int outcomes_per_col = 2;
    // Blueprint mode (schema v2): mode="blueprint" adds meta.mode/slots/
    // max_distinct + per-input candidate_bands; mode="solve" (default) emits
    // byte-identical v1 JSON to before this field existed.
    std::string mode = "solve";
    int bands_per_skin = 3;
    int slots = 10;
    int max_distinct = 3;
};
nlohmann::json synth_snapshot_json(const SynthParams& p);
} // namespace tus
