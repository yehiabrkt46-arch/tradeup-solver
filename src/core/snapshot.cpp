#include "core/snapshot.hpp"
#include <fstream>
#include <stdexcept>
#include <nlohmann/json.hpp>

namespace tus {
using nlohmann::json;

namespace {
const std::unordered_map<std::string, Cond>& cond_by_name() {
    static const std::unordered_map<std::string, Cond> m = {
        {"Factory New", Cond::FN}, {"Minimal Wear", Cond::MW}, {"Field-Tested", Cond::FT},
        {"Well-Worn", Cond::WW},   {"Battle-Scarred", Cond::BS}};
    return m;
}

Snapshot parse(const json& j) {
    Snapshot s;
    const json& meta = j.at("meta");
    s.schema_version = meta.at("schema_version").get<int>();
    if (s.schema_version != 1 && s.schema_version != 2)
        throw std::runtime_error("unsupported schema_version");
    s.source = meta.at("source").get<std::string>();
    // Blueprint mode (schema v2): distinguished by meta.mode == "blueprint",
    // independent of the schema_version literal. Absent -> "" (v1 behavior,
    // exactly as before). See docs spec 2026-07-23-tradeup-solver-m6-m7-design.md.
    s.mode = meta.value("mode", std::string());
    s.slots = meta.value("slots", kSlots);
    s.max_distinct = meta.value("max_distinct", 3);
    if (s.slots <= 0) throw std::runtime_error("meta.slots must be positive");
    if (s.max_distinct <= 0) throw std::runtime_error("meta.max_distinct must be positive");

    for (const auto& e : j.at("inputs")) {
        Skin sk{e.at("id").get<SkinId>(), e.at("name").get<std::string>(),
                e.at("collection_id").get<ColId>(), e.at("min_float").get<double>(),
                e.at("max_float").get<double>(), e.value("source_id", std::string()), {}};
        if (sk.min_float < 0.0 || sk.max_float > 1.0 || sk.min_float > sk.max_float)
            throw std::runtime_error("bad skin float range: " + sk.name);
        if (e.contains("candidate_bands")) {
            for (const auto& be : e.at("candidate_bands")) {
                Band b{be.at("max_float").get<double>(), be.at("price_cents").get<int64_t>(),
                       be.at("evidence_n").get<int64_t>(), be.at("typical_float").get<double>()};
                if (b.max_float < sk.min_float || b.max_float > sk.max_float)
                    throw std::runtime_error("candidate_bands max_float outside skin range: " + sk.name);
                if (b.typical_float < sk.min_float || b.typical_float > b.max_float)
                    throw std::runtime_error("candidate_bands typical_float out of range: " + sk.name);
                if (b.price_cents <= 0)
                    throw std::runtime_error("candidate_bands non-positive price_cents: " + sk.name);
                if (b.evidence_n < 0)
                    throw std::runtime_error("candidate_bands negative evidence_n: " + sk.name);
                sk.candidate_bands.push_back(b);
            }
        }
        s.inputs.push_back(std::move(sk));
    }
    for (const auto& e : j.at("outcomes")) {
        Outcome o;
        o.id = e.at("id").get<SkinId>();
        o.name = e.at("name").get<std::string>();
        o.collection = e.at("collection_id").get<ColId>();
        o.min_float = e.at("min_float").get<double>();
        o.max_float = e.at("max_float").get<double>();
        if (o.min_float < 0.0 || o.max_float > 1.0 || o.min_float > o.max_float)
            throw std::runtime_error("bad outcome float range: " + o.name);
        o.value_cents.fill(kNoValue);
        for (const auto& [cond_name, v] : e.at("values").items()) {
            auto it = cond_by_name().find(cond_name);
            if (it == cond_by_name().end())
                throw std::runtime_error("unknown condition: " + cond_name);
            const int64_t cents = v.get<int64_t>();
            if (cents < 0) throw std::runtime_error("negative value_cents: " + o.name);
            o.value_cents[static_cast<int>(it->second)] = cents;
        }
        s.outcomes.push_back(std::move(o));
    }
    s.build_lookups(); // skin_by_id needed to resolve listing collections
    // Blueprint-mode snapshots price inputs via candidate_bands, not per-listing
    // floats, so "listings" may be omitted entirely; v1 always includes it and
    // this changes nothing for that case.
    for (const auto& e : j.value("listings", json::array())) {
        Listing l{e.at("id").get<int64_t>(), e.at("skin_id").get<SkinId>(), 0,
                  e.at("float_value").get<double>(), e.at("price_cents").get<int64_t>()};
        auto it = s.skin_by_id.find(l.skin);
        if (it == s.skin_by_id.end())
            throw std::runtime_error("listing references unknown skin_id");
        const Skin& sk = *it->second;
        if (l.float_value < sk.min_float || l.float_value > sk.max_float)
            throw std::runtime_error("listing float outside skin range: " + sk.name);
        if (l.price_cents <= 0) throw std::runtime_error("non-positive price_cents");
        l.collection = sk.collection;
        s.listings.push_back(l);
    }
    s.build_lookups(); // rebuild with listings included
    return s;
}
} // namespace

void Snapshot::build_lookups() {
    skin_by_id.clear();
    outcomes_by_col.clear();
    listings_by_col.clear();
    for (const auto& sk : inputs) {
        if (!skin_by_id.emplace(sk.id, &sk).second)
            throw std::runtime_error("duplicate skin id");
    }
    for (const auto& o : outcomes) outcomes_by_col[o.collection].push_back(&o);
    for (const auto& l : listings) listings_by_col[l.collection].push_back(&l);
}

Snapshot load_snapshot_from_string(const std::string& text) {
    return parse(json::parse(text));
}

Snapshot load_snapshot(const std::string& path) {
    std::ifstream f(path);
    if (!f) throw std::runtime_error("cannot open snapshot: " + path);
    json j;
    f >> j;
    return parse(j);
}

} // namespace tus
