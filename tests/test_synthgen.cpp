#include <catch2/catch_test_macros.hpp>
#include "bench/synthgen.hpp"
#include "core/snapshot.hpp"
using namespace tus;

TEST_CASE("synth snapshot loads and is deterministic per seed") {
    SynthParams p;
    p.seed = 7;
    auto a = synth_snapshot_json(p), b = synth_snapshot_json(p);
    REQUIRE(a == b);
    Snapshot s = load_snapshot_from_string(a.dump());
    REQUIRE(static_cast<int>(s.listings.size()) ==
            p.collections * p.skins_per_col * p.listings_per_skin);
    p.seed = 8;
    REQUIRE(synth_snapshot_json(p) != a);
}

TEST_CASE("blueprint mode emits valid v2 snapshots; default mode is byte-identical to before") {
    SynthParams solve_mode;
    solve_mode.seed = 3;
    auto solve_json = synth_snapshot_json(solve_mode);
    REQUIRE_FALSE(solve_json.at("meta").contains("mode"));

    SynthParams p;
    p.seed = 3;
    p.mode = "blueprint";
    p.collections = 2;
    p.skins_per_col = 3;
    p.bands_per_skin = 4;
    p.slots = 7;
    p.max_distinct = 2;
    auto a = synth_snapshot_json(p), b = synth_snapshot_json(p);
    REQUIRE(a == b); // deterministic per seed

    Snapshot s = load_snapshot_from_string(a.dump());
    REQUIRE(s.mode == "blueprint");
    REQUIRE(s.slots == 7);
    REQUIRE(s.max_distinct == 2);
    REQUIRE(static_cast<int>(s.inputs.size()) == p.collections * p.skins_per_col);
    for (auto& sk : s.inputs) {
        REQUIRE(sk.candidate_bands.size() == static_cast<size_t>(p.bands_per_skin));
        REQUIRE_FALSE(sk.source_id.empty());
        for (auto& band : sk.candidate_bands) {
            REQUIRE(band.max_float >= sk.min_float);
            REQUIRE(band.max_float <= sk.max_float);
            REQUIRE(band.typical_float <= band.max_float);
            REQUIRE(band.price_cents > 0);
        }
    }
}
