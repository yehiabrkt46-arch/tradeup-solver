#include <catch2/catch_test_macros.hpp>
#include "bench/synthgen.hpp"
#include "core/snapshot.hpp"
#include "solver/blueprint.hpp"
using namespace tus;

namespace {
void require_boards_identical(const BpBoards& a, const BpBoards& b) {
    REQUIRE(a.by_floor_profit.size() == b.by_floor_profit.size());
    for (size_t i = 0; i < a.by_floor_profit.size(); ++i) {
        REQUIRE(a.by_floor_profit[i].composition == b.by_floor_profit[i].composition);
        REQUIRE(a.by_floor_profit[i].key == b.by_floor_profit[i].key);
    }
    REQUIRE(a.by_floor_roi.size() == b.by_floor_roi.size());
    for (size_t i = 0; i < a.by_floor_roi.size(); ++i) {
        REQUIRE(a.by_floor_roi[i].composition == b.by_floor_roi[i].composition);
        REQUIRE(a.by_floor_roi[i].key == b.by_floor_roi[i].key);
    }
    REQUIRE(a.stats.compositions == b.stats.compositions);
    REQUIRE(a.stats.fills == b.stats.fills);
    REQUIRE(a.stats.capped == b.stats.capped);
}
} // namespace

TEST_CASE("blueprint_solve threads=1 matches threads=4 (seed-fuzzed)") {
    for (uint64_t seed = 1; seed <= 20; ++seed) {
        SynthParams p;
        p.seed = seed;
        p.mode = "blueprint";
        p.collections = 3;
        p.skins_per_col = 3;
        p.bands_per_skin = 3;
        p.outcomes_per_col = 2;
        p.max_distinct = 3;
        p.slots = 6;
        Snapshot s = load_snapshot_from_string(synth_snapshot_json(p).dump());

        BpOptions opt1;
        opt1.top_k = 25;
        opt1.threads = 1;
        BpOptions opt4 = opt1;
        opt4.threads = 4;

        BpBoards b1 = blueprint_solve(s, opt1);
        BpBoards b4 = blueprint_solve(s, opt4);
        require_boards_identical(b1, b4);
    }
}

TEST_CASE("blueprint_solve threads=1 matches threads=4,8 with a tiny top_k (overflow exercised)") {
    SynthParams p;
    p.seed = 999;
    p.mode = "blueprint";
    p.collections = 4;
    p.skins_per_col = 3;
    p.bands_per_skin = 4;
    p.outcomes_per_col = 2;
    p.max_distinct = 3;
    p.slots = 8;
    Snapshot s = load_snapshot_from_string(synth_snapshot_json(p).dump());

    BpOptions opt1; opt1.top_k = 3; opt1.threads = 1;
    BpOptions opt4 = opt1; opt4.threads = 4;
    BpOptions opt8 = opt1; opt8.threads = 8;

    BpBoards b1 = blueprint_solve(s, opt1);
    BpBoards b4 = blueprint_solve(s, opt4);
    BpBoards b8 = blueprint_solve(s, opt8);

    REQUIRE(b1.stats.fills > opt1.top_k);
    REQUIRE(b1.by_floor_profit.size() == opt1.top_k);
    REQUIRE(b1.by_floor_roi.size() == opt1.top_k);

    require_boards_identical(b1, b4);
    require_boards_identical(b1, b8);
}

TEST_CASE("blueprint_solve node budget honesty: capped flag set, per-partition budget is "
          "thread-order independent") {
    SynthParams p;
    p.seed = 5;
    p.mode = "blueprint";
    p.collections = 3;
    p.skins_per_col = 3;
    p.bands_per_skin = 3;
    p.outcomes_per_col = 2;
    p.max_distinct = 3;
    p.slots = 6;
    Snapshot s = load_snapshot_from_string(synth_snapshot_json(p).dump());

    BpOptions uncapped;
    uncapped.top_k = 200;
    uncapped.threads = 1;
    BpBoards full = blueprint_solve(s, uncapped);
    REQUIRE_FALSE(full.stats.capped);
    REQUIRE(full.stats.fills > 0);

    BpOptions capped1 = uncapped;
    capped1.node_budget = 2; // far below any partition's full fill count
    BpOptions capped4 = capped1;
    capped4.threads = 4;

    BpBoards c1 = blueprint_solve(s, capped1);
    BpBoards c4 = blueprint_solve(s, capped4);
    REQUIRE(c1.stats.capped);
    REQUIRE(c4.stats.capped);
    // Per-partition budgets are thread-order independent: capping the same
    // work the same way regardless of how many threads process it.
    require_boards_identical(c1, c4);
}
