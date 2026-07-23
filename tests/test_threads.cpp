#include <catch2/catch_test_macros.hpp>
#include "bench/synthgen.hpp"
#include "core/snapshot.hpp"
#include "solver/solve.hpp"
using namespace tus;

namespace {
void require_boards_identical(const Boards& a, const Boards& b) {
    REQUIRE(a.by_ev.size() == b.by_ev.size());
    for (size_t i = 0; i < a.by_ev.size(); ++i) {
        REQUIRE(a.by_ev[i].listing_ids == b.by_ev[i].listing_ids);
        REQUIRE(a.by_ev[i].key == b.by_ev[i].key);
    }
    REQUIRE(a.by_roi.size() == b.by_roi.size());
    for (size_t i = 0; i < a.by_roi.size(); ++i) {
        REQUIRE(a.by_roi[i].listing_ids == b.by_roi[i].listing_ids);
        REQUIRE(a.by_roi[i].key == b.by_roi[i].key);
    }
    REQUIRE(a.stats.capped == b.stats.capped);
}
} // namespace

TEST_CASE("multithreaded split search matches single-threaded results (seed-fuzzed)") {
    for (uint64_t seed = 1; seed <= 10; ++seed) {
        SynthParams p;
        p.seed = seed;
        p.collections = 3;
        p.skins_per_col = 3;
        p.listings_per_skin = 4;
        Snapshot s = load_snapshot_from_string(synth_snapshot_json(p).dump());

        Options opt1;
        opt1.top_k = 10;
        opt1.max_collections = 2;
        opt1.n_slots = 4;
        opt1.threads = 1;

        Options opt4 = opt1;
        opt4.threads = 4;

        Boards b1 = solve(s, opt1);
        Boards b4 = solve(s, opt4);
        require_boards_identical(b1, b4);
    }
}

TEST_CASE("multithreaded split search matches single-threaded results when boards overflow top_k "
          "(threads=1,4,8)") {
    SynthParams p;
    p.seed = 42;
    p.collections = 4;
    p.skins_per_col = 3;
    p.listings_per_skin = 5;
    Snapshot s = load_snapshot_from_string(synth_snapshot_json(p).dump());

    Options base;
    base.top_k = 3; // small board forces floor interaction / overflow
    base.max_collections = 3;
    base.n_slots = 4;

    Options opt1 = base; opt1.threads = 1;
    Options opt4 = base; opt4.threads = 4;
    Options opt8 = base; opt8.threads = 8;

    Boards b1 = solve(s, opt1);
    Boards b4 = solve(s, opt4);
    Boards b8 = solve(s, opt8);

    // Sanity: this instance actually overflows the tiny top_k, so pruning
    // against the shared floor hints is genuinely exercised.
    REQUIRE(b1.stats.leaves > base.top_k);
    REQUIRE(b1.by_ev.size() == base.top_k);
    REQUIRE(b1.by_roi.size() == base.top_k);

    require_boards_identical(b1, b4);
    require_boards_identical(b1, b8);
}

TEST_CASE("multithreaded split search matches single-threaded results with the M5 DP bound "
          "enabled (seed-fuzzed)") {
    for (uint64_t seed = 1; seed <= 10; ++seed) {
        SynthParams p;
        p.seed = seed;
        p.collections = 3;
        p.skins_per_col = 3;
        p.listings_per_skin = 4;
        Snapshot s = load_snapshot_from_string(synth_snapshot_json(p).dump());

        Options opt1;
        opt1.top_k = 10;
        opt1.max_collections = 2;
        opt1.n_slots = 4;
        opt1.threads = 1;
        opt1.dp_buckets = 16;

        Options opt4 = opt1;
        opt4.threads = 4;

        Boards b1 = solve(s, opt1);
        Boards b4 = solve(s, opt4);
        require_boards_identical(b1, b4);
    }
}
