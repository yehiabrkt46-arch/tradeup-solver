#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace tus {

using SkinId = int32_t;
using ColId = int32_t;

enum class Cond : int { FN = 0, MW, FT, WW, BS };
inline constexpr int kNumConds = 5;
inline constexpr int kSlots = 10;
// value_cents sentinel: no price evidence (vetoed/unpriced) -> contributes 0 to EV
inline constexpr int64_t kNoValue = -1;

struct Skin {
    SkinId id;
    std::string name;
    ColId collection;
    double min_float;
    double max_float;
};

struct Outcome {
    SkinId id;
    std::string name;
    ColId collection;
    double min_float;
    double max_float;
    std::array<int64_t, kNumConds> value_cents; // net cents per condition, kNoValue if missing
};

struct Listing {
    int64_t id;
    SkinId skin;
    ColId collection;
    double float_value;
    int64_t price_cents;
};

// NOTE: lookups hold pointers into the vectors below. Snapshot is move-only;
// after any mutation or move, call build_lookups() again before use.
struct Snapshot {
    int schema_version = 0;
    std::string source; // "real" | "synthetic"
    std::vector<Skin> inputs;
    std::vector<Outcome> outcomes;
    std::vector<Listing> listings;
    std::unordered_map<SkinId, const Skin*> skin_by_id;
    std::unordered_map<ColId, std::vector<const Outcome*>> outcomes_by_col;
    std::unordered_map<ColId, std::vector<const Listing*>> listings_by_col;

    Snapshot() = default;
    Snapshot(const Snapshot&) = delete;
    Snapshot& operator=(const Snapshot&) = delete;
    Snapshot(Snapshot&& other) noexcept = default;
    Snapshot& operator=(Snapshot&&) noexcept = default;

    void build_lookups();
};

} // namespace tus
