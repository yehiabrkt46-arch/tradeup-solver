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
