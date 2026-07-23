#include <algorithm>
#include <chrono>
#include <cstring>
#include <fstream>
#include <iostream>
#include <thread>
#include <nlohmann/json.hpp>
#include "bench/synthgen.hpp"
#include "core/snapshot.hpp"
#include "solver/blueprint.hpp"
#include "solver/brute.hpp"
#include "solver/solve.hpp"

using namespace tus;
using nlohmann::json;

namespace {

json row_json(const Row& r) {
    json parts = json::array();
    for (auto& [col, cnt] : r.split) parts.push_back({{"collection", col}, {"count", cnt}});
    return {{"listing_ids", r.listing_ids},
            {"split", parts},
            {"cost_cents", r.result.cost_cents},
            {"ev_cents", r.result.ev_cents},
            {"profit_cents", r.result.profit_cents},
            {"roi", r.result.roi},
            {"avg_norm", r.result.avg_norm}};
}

int cmd_solve(int argc, char** argv) {
    std::string in, out = "boards.json";
    Options opt;
    opt.threads = static_cast<int>(std::max(1u, std::thread::hardware_concurrency()));
    for (int i = 2; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--top-k")) opt.top_k = std::stoul(argv[++i]);
        else if (!std::strcmp(argv[i], "--max-collections")) opt.max_collections = std::stoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--slots")) opt.n_slots = std::stoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--node-budget")) opt.node_budget_per_split = std::stoull(argv[++i]);
        else if (!std::strcmp(argv[i], "--threads")) opt.threads = std::stoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--warm")) opt.warm_start_enabled = std::stoi(argv[++i]) != 0;
        else if (!std::strcmp(argv[i], "--dp-buckets")) opt.dp_buckets = std::stoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--dp-state-cap")) opt.dp_state_cap = std::stoll(argv[++i]);
        else if (!std::strcmp(argv[i], "--dp-trigger")) opt.dp_trigger = std::stod(argv[++i]);
        else if (!std::strcmp(argv[i], "--out")) out = argv[++i];
        else in = argv[i];
    }
    opt.threads = std::max(1, opt.threads);
    if (in.empty()) {
        std::cerr << "usage: tus solve <snapshot.json> [--top-k N] [--max-collections N] "
                     "[--slots N] [--node-budget N] [--threads N] [--warm 0|1] "
                     "[--dp-buckets N] [--dp-state-cap N] [--dp-trigger X] [--out F]\n";
        return 2;
    }
    Snapshot s = load_snapshot(in);
    const auto t0 = std::chrono::steady_clock::now();
    Boards b = solve(s, opt);
    const double secs =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    json ev = json::array(), roi = json::array();
    for (auto& r : b.by_ev) ev.push_back(row_json(r));
    for (auto& r : b.by_roi) roi.push_back(row_json(r));
    json doc = {{"by_ev", ev},
                {"by_roi", roi},
                {"stats",
                 {{"nodes", b.stats.nodes}, {"leaves", b.stats.leaves},
                  {"pruned", b.stats.pruned}, {"dp_pruned", b.stats.dp_pruned},
                  {"splits", b.splits_total},
                  {"capped", b.stats.capped}, {"capped_splits", b.capped_splits},
                  {"wall_secs", secs}}}};
    std::ofstream(out) << doc.dump(1);
    std::cout << "splits=" << b.splits_total << " nodes=" << b.stats.nodes
              << " leaves=" << b.stats.leaves << " wall=" << secs << "s"
              << (b.stats.capped ? " [CAPPED — NOT EXACT]" : " [exact]") << "\n";
    return 0;
}

int cmd_gen(int argc, char** argv) {
    SynthParams p;
    std::string out = "synth.json";
    for (int i = 2; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--seed")) p.seed = std::stoull(argv[++i]);
        else if (!std::strcmp(argv[i], "--collections")) p.collections = std::stoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--skins-per-col")) p.skins_per_col = std::stoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--listings-per-skin")) p.listings_per_skin = std::stoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--outcomes-per-col")) p.outcomes_per_col = std::stoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--mode")) p.mode = argv[++i];
        else if (!std::strcmp(argv[i], "--bands-per-skin")) p.bands_per_skin = std::stoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--slots")) p.slots = std::stoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--max-distinct")) p.max_distinct = std::stoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--out")) out = argv[++i];
    }
    std::ofstream(out) << synth_snapshot_json(p).dump(1);
    std::cout << "wrote " << out << "\n";
    return 0;
}

json bp_row_json(const Snapshot& s, const BpRow& r) {
    json skins = json::array();
    for (size_t i = 0; i < r.composition.size(); ++i) {
        const SkinId id = r.composition[i].first;
        const int count = r.composition[i].second;
        const int band_idx = r.bands[i].second;
        const Skin& sk = *s.skin_by_id.at(id);
        const Band& b = sk.candidate_bands[static_cast<size_t>(band_idx)];
        skins.push_back({{"skin_id", id},
                         {"source_id", sk.source_id},
                         {"name", sk.name},
                         {"count", count},
                         {"band",
                          {{"max_float", b.max_float},
                           {"price_cents", b.price_cents},
                           {"evidence_n", b.evidence_n},
                           {"typical_float", b.typical_float}}}});
    }
    auto scen_json = [](const BpScenario& sc) {
        return json{{"ev_cents", sc.ev_cents},
                    {"cost_cents", sc.cost_cents},
                    {"profit_cents", sc.profit_cents},
                    {"roi", sc.roi}};
    };
    return {{"skins", skins}, {"floor", scen_json(r.result.floor)},
            {"upside", scen_json(r.result.upside)}};
}

int cmd_blueprint(int argc, char** argv) {
    std::string in, out = "boards.json";
    BpOptions opt;
    opt.threads = static_cast<int>(std::max(1u, std::thread::hardware_concurrency()));
    for (int i = 2; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--top-k")) opt.top_k = std::stoul(argv[++i]);
        else if (!std::strcmp(argv[i], "--threads")) opt.threads = std::stoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--node-budget")) opt.node_budget = std::stoull(argv[++i]);
        else if (!std::strcmp(argv[i], "--out")) out = argv[++i];
        else in = argv[i];
    }
    opt.threads = std::max(1, opt.threads);
    if (in.empty()) {
        std::cerr << "usage: tus blueprint <snapshot.json> [--top-k N] [--threads N] "
                     "[--node-budget N] [--out F]\n";
        return 2;
    }
    Snapshot s = load_snapshot(in);
    if (s.mode != "blueprint") {
        std::cerr << "error: snapshot meta.mode is not \"blueprint\" (got \""
                  << (s.mode.empty() ? "<none>" : s.mode) << "\")\n";
        return 2;
    }
    const auto t0 = std::chrono::steady_clock::now();
    BpBoards b = blueprint_solve(s, opt);
    const double secs =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    json by_profit = json::array(), by_roi = json::array();
    for (auto& r : b.by_floor_profit) by_profit.push_back(bp_row_json(s, r));
    for (auto& r : b.by_floor_roi) by_roi.push_back(bp_row_json(s, r));
    json doc = {{"mode", "blueprint"},
                {"by_floor_profit", by_profit},
                {"by_floor_roi", by_roi},
                {"stats",
                 {{"eligible_skins", b.stats.eligible_skins},
                  {"compositions", b.stats.compositions},
                  {"fills", b.stats.fills},
                  {"capped", b.stats.capped},
                  {"threads", opt.threads},
                  {"wall_secs", secs}}}};
    std::ofstream(out) << doc.dump(1);
    std::cout << "eligible_skins=" << b.stats.eligible_skins
              << " compositions=" << b.stats.compositions << " fills=" << b.stats.fills
              << " wall=" << secs << "s" << (b.stats.capped ? " [CAPPED — NOT EXACT]" : " [exact]")
              << "\n";
    return 0;
}

int cmd_verify(int argc, char** argv) {
    Options opt;
    opt.top_k = 20;
    std::string in;
    for (int i = 2; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--slots")) opt.n_slots = std::stoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--max-collections")) opt.max_collections = std::stoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--top-k")) opt.top_k = std::stoul(argv[++i]);
        else in = argv[i];
    }
    if (in.empty()) {
        std::cerr << "usage: tus verify <snapshot.json> [--slots N] [--max-collections N] [--top-k N]\n";
        return 2;
    }
    Snapshot s = load_snapshot(in);
    auto splits = enumerate_splits(s, opt.n_slots, opt.max_collections);
    TopK bev(opt.top_k), broi(opt.top_k), xev(opt.top_k), xroi(opt.top_k);
    for (auto& sp : splits) {
        brute_solve_split(s, sp, bev, broi);
        SolveStats st;
        bnb_solve_split(s, sp, xev, xroi, st);
    }
    auto eq = [](TopK& a, TopK& b) {
        auto ra = a.sorted_desc(), rb = b.sorted_desc();
        if (ra.size() != rb.size()) return false;
        for (size_t i = 0; i < ra.size(); ++i)
            if (ra[i].listing_ids != rb[i].listing_ids || ra[i].key != rb[i].key) return false;
        return true;
    };
    const bool ok = eq(bev, xev) && eq(broi, xroi);
    std::cout << (ok ? "VERIFY OK: bnb == brute force\n" : "VERIFY FAIL\n");
    return ok ? 0 : 1;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "usage: tus <solve|gen|verify|blueprint> ...\n";
        return 2;
    }
    try {
        if (!std::strcmp(argv[1], "solve")) return cmd_solve(argc, argv);
        if (!std::strcmp(argv[1], "gen")) return cmd_gen(argc, argv);
        if (!std::strcmp(argv[1], "verify")) return cmd_verify(argc, argv);
        if (!std::strcmp(argv[1], "blueprint")) return cmd_blueprint(argc, argv);
    } catch (const std::exception& e) {
        std::cerr << "error: " << e.what() << "\n";
        return 1;
    }
    std::cerr << "unknown command\n";
    return 2;
}
