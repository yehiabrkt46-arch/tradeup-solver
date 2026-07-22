#pragma once
#include "solver/brute.hpp" // Split

namespace tus {
// All feasible splits: subsets (size <= max_collections) of collections that have
// BOTH listings and outcomes, x compositions of n_slots into positive counts
// bounded by pool size. Deterministic order (collections ascending).
std::vector<Split> enumerate_splits(const Snapshot& s, int n_slots, int max_collections);
} // namespace tus
