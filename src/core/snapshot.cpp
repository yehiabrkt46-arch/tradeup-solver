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
    s.schema_version = j.at("meta").at("schema_version").get<int>();
    if (s.schema_version != 1) throw std::runtime_error("unsupported schema_version");
    s.source = j.at("meta").at("source").get<std::string>();

    for (const auto& e : j.at("inputs")) {
        Skin sk{e.at("id").get<SkinId>(), e.at("name").get<std::string>(),
                e.at("collection_id").get<ColId>(), e.at("min_float").get<double>(),
                e.at("max_float").get<double>()};
        if (sk.min_float < 0.0 || sk.max_float > 1.0 || sk.min_float > sk.max_float)
            throw std::runtime_error("bad skin float range: " + sk.name);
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
    for (const auto& e : j.at("listings")) {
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
