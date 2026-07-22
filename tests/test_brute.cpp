#include <catch2/catch_test_macros.hpp>
#include "core/snapshot.hpp"
#include "solver/brute.hpp"
using namespace tus;

TEST_CASE("brute enumerates all 2-slot combos of one collection") {
    Snapshot s = load_snapshot("tests/fixtures/tiny_snapshot.json");
    Split split{{{1, 2}}}; // col 1 pool: listings 1003,1004,1005 -> C(3,2)=3 combos
    TopK ev_board(10), roi_board(10);
    brute_solve_split(s, split, ev_board, roi_board);
    auto rows = ev_board.sorted_desc();
    REQUIRE(rows.size() == 3);
    for (size_t i = 1; i < rows.size(); ++i)
        REQUIRE(rows[i - 1].key >= rows[i].key);
    REQUIRE(rows[0].listing_ids != rows[1].listing_ids);
}

TEST_CASE("brute handles two-collection split") {
    Snapshot s = load_snapshot("tests/fixtures/tiny_snapshot.json");
    Split split{{{0, 1}, {1, 1}}}; // 3 x 3 = 9 combos
    TopK ev_board(20), roi_board(20);
    brute_solve_split(s, split, ev_board, roi_board);
    REQUIRE(ev_board.sorted_desc().size() == 9);
}

TEST_CASE("infeasible split yields empty boards") {
    Snapshot s = load_snapshot("tests/fixtures/tiny_snapshot.json");
    Split split{{{0, 9}}}; // col 0 has only 3 listings
    TopK ev_board(10), roi_board(10);
    brute_solve_split(s, split, ev_board, roi_board);
    REQUIRE(ev_board.sorted_desc().empty());
}
