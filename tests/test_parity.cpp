#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <fstream>
#include <unordered_map>
#include <nlohmann/json.hpp>
#include "core/snapshot.hpp"
#include "kernel/eval.hpp"
using namespace tus;
using Catch::Approx;

TEST_CASE("golden parity vs Python engine (200 cases)") {
    std::ifstream f("tests/fixtures/golden_kernel.json");
    REQUIRE(f.good());
    nlohmann::json j;
    f >> j;
    Snapshot s = load_snapshot_from_string(j.at("snapshot").dump());
    std::unordered_map<int64_t, const Listing*> by_id;
    for (const auto& l : s.listings) by_id[l.id] = &l;

    int checked = 0;
    for (const auto& c : j.at("cases")) {
        std::vector<const Listing*> combo;
        for (const auto& id : c.at("listing_ids")) combo.push_back(by_id.at(id.get<int64_t>()));
        auto r = evaluate(s, combo);
        REQUIRE(r.has_value());
        const auto& e = c.at("expected");
        CHECK(r->cost_cents == e.at("cost_cents").get<int64_t>());     // exact
        CHECK(r->avg_norm == Approx(e.at("avg_norm").get<double>()).epsilon(1e-9));
        CHECK(r->ev_cents == Approx(e.at("ev_cents").get<double>()).epsilon(1e-9));
        CHECK(r->profit_cents == Approx(e.at("profit_cents").get<double>()).epsilon(1e-9));
        CHECK(r->roi == Approx(e.at("roi").get<double>()).epsilon(1e-9));
        ++checked;
    }
    REQUIRE(checked == 200);
}
