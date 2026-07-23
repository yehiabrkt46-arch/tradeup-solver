// Independent brute-force reference for blueprint_solve. Deliberately uses a
// different enumeration style (bitmask subset choice, not the partition-by-
// first-skin recursion in solver/blueprint.cpp) and no incremental TopK/
// dedup machinery -- everything is collected into a flat vector and reduced
// afterward -- so a bug shared between the reference and the real solver is
// unlikely. See docs spec 2026-07-23-tradeup-solver-m6-m7-design.md ("M2
// kernel-parity pattern, now for blueprint").
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <functional>
#include <map>
#include <vector>
#include "bench/synthgen.hpp"
#include "core/snapshot.hpp"
#include "kernel/bpeval.hpp"
#include "solver/blueprint.hpp"
using namespace tus;

namespace {

using Sig = std::vector<std::pair<SkinId, int>>;

struct RefRow {
    Sig composition; // (skin_id, count), NOT necessarily sorted at construction
    double floor_profit;
    double floor_roi;
};

// Naive exhaustive enumerator: every subset of eligible skins of size
// 1..max_distinct (bitmask over <=~10 skins) x every stars-and-bars
// composition of `slots` into positive per-skin counts x every Cartesian
// combination of one band per skin. No pruning, no dedup, no threading.
std::vector<RefRow> naive_reference(const Snapshot& s) {
    std::vector<const Skin*> elig;
    for (const auto& sk : s.inputs) {
        if (sk.candidate_bands.empty()) continue;
        auto it = s.outcomes_by_col.find(sk.collection);
        if (it == s.outcomes_by_col.end() || it->second.empty()) continue;
        elig.push_back(&sk);
    }
    const size_t n = elig.size();
    REQUIRE(n <= 20); // sanity: bitmask enumeration only for tiny test instances
    const int slots = s.slots;
    const int max_distinct = s.max_distinct;

    std::vector<RefRow> rows;
    for (size_t mask = 1; mask < (size_t{1} << n); ++mask) {
        std::vector<size_t> idx;
        for (size_t i = 0; i < n; ++i)
            if (mask & (size_t{1} << i)) idx.push_back(i);
        if (static_cast<int>(idx.size()) > max_distinct) continue;
        const size_t m = idx.size();

        std::vector<int> counts(m);
        std::function<void(size_t, int)> comp = [&](size_t i, int left) {
            if (i + 1 == m) {
                if (left < 1) return;
                counts[i] = left;
            } else {
                const int reserve_rest = static_cast<int>(m - i - 1);
                const int max_here = left - reserve_rest;
                for (int cc = 1; cc <= max_here; ++cc) {
                    counts[i] = cc;
                    comp(i + 1, left - cc);
                }
                return;
            }
            // composition finalized (all m counts assigned); enumerate band combos
            std::vector<int> band_idx(m, 0);
            std::function<void(size_t)> bands = [&](size_t bi) {
                if (bi == m) {
                    std::vector<BpFillInput> fills(m);
                    Sig sig(m);
                    for (size_t k = 0; k < m; ++k) {
                        const Skin* sk = elig[idx[k]];
                        fills[k] = BpFillInput{sk->id, counts[k],
                                               sk->candidate_bands[static_cast<size_t>(band_idx[k])]};
                        sig[k] = {sk->id, counts[k]};
                    }
                    std::sort(sig.begin(), sig.end());
                    auto res = evaluate_blueprint(s, fills);
                    if (res) rows.push_back({sig, res->floor.profit_cents, res->floor.roi});
                    return;
                }
                for (size_t b = 0; b < elig[idx[bi]]->candidate_bands.size(); ++b) {
                    band_idx[bi] = static_cast<int>(b);
                    bands(bi + 1);
                }
            };
            bands(0);
        };
        comp(0, slots);
    }
    return rows;
}

// Dedup (keep best per composition) + sort (key desc, composition asc) + truncate.
std::vector<RefRow> topk_by(std::vector<RefRow> rows, bool by_roi, size_t k) {
    std::map<Sig, RefRow> best;
    for (auto& r : rows) {
        auto it = best.find(r.composition);
        const double key = by_roi ? r.floor_roi : r.floor_profit;
        if (it == best.end()) { best.emplace(r.composition, r); continue; }
        const double existing_key = by_roi ? it->second.floor_roi : it->second.floor_profit;
        if (key > existing_key) it->second = r;
    }
    std::vector<RefRow> out;
    out.reserve(best.size());
    for (auto& [sig, row] : best) out.push_back(row);
    std::sort(out.begin(), out.end(), [&](const RefRow& a, const RefRow& b) {
        const double ka = by_roi ? a.floor_roi : a.floor_profit;
        const double kb = by_roi ? b.floor_roi : b.floor_profit;
        if (ka != kb) return ka > kb;
        return a.composition < b.composition;
    });
    if (out.size() > k) out.resize(k);
    return out;
}

void require_matches(const std::vector<RefRow>& ref, const std::vector<BpRow>& got, bool by_roi) {
    REQUIRE(ref.size() == got.size());
    for (size_t i = 0; i < ref.size(); ++i) {
        REQUIRE(ref[i].composition == got[i].composition);
        const double ref_key = by_roi ? ref[i].floor_roi : ref[i].floor_profit;
        REQUIRE(ref_key == got[i].key);
    }
}

} // namespace

TEST_CASE("blueprint_solve matches independent brute-force reference (20 fuzz seeds)") {
    for (uint64_t seed = 1; seed <= 20; ++seed) {
        SynthParams p;
        p.seed = seed;
        p.mode = "blueprint";
        p.collections = 2;
        p.skins_per_col = 3; // <=6 eligible skins total
        p.bands_per_skin = 3;
        p.outcomes_per_col = 2;
        p.max_distinct = 3;
        p.slots = 4 + static_cast<int>(seed % 7); // spans 4..10
        Snapshot s = load_snapshot_from_string(synth_snapshot_json(p).dump());

        auto rows = naive_reference(s);

        BpOptions opt;
        opt.top_k = 200;
        opt.threads = 1;
        BpBoards b = blueprint_solve(s, opt);

        require_matches(topk_by(rows, false, opt.top_k), b.by_floor_profit, false);
        require_matches(topk_by(rows, true, opt.top_k), b.by_floor_roi, true);
    }
}

TEST_CASE("blueprint_solve matches brute-force reference with a small top_k (overflow exercised)") {
    for (uint64_t seed = 1; seed <= 20; ++seed) {
        SynthParams p;
        p.seed = 100 + seed;
        p.mode = "blueprint";
        p.collections = 2;
        p.skins_per_col = 3;
        p.bands_per_skin = 3;
        p.outcomes_per_col = 2;
        p.max_distinct = 2;
        p.slots = 6;
        Snapshot s = load_snapshot_from_string(synth_snapshot_json(p).dump());

        auto rows = naive_reference(s);

        BpOptions opt;
        opt.top_k = 3; // small board forces genuine overflow/eviction
        opt.threads = 1;
        BpBoards b = blueprint_solve(s, opt);

        require_matches(topk_by(rows, false, opt.top_k), b.by_floor_profit, false);
        require_matches(topk_by(rows, true, opt.top_k), b.by_floor_roi, true);
    }
}
