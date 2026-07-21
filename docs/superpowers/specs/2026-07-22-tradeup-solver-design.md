# Trade-Up Solver — Design Spec

**Date:** 2026-07-22
**Status:** Approved (brainstorm complete)
**Repo:** `C:\Users\yoyo9\projects\tradeup-solver` (public GitHub later; name changeable)

## 1. Purpose & Goals

Exact combinatorial optimizer for CS2 trade-up contracts, written in C++20.
Replaces guess-and-evaluate heuristics (the Python engine's
`enumerate_combos` candidate picks and `optimize_fills` greedy refinement)
with a provably optimal branch-and-bound search over the full space.

Dual goals, in priority order:

1. **Portfolio artifact for quant-developer job applications.** Public repo,
   README written as a mini-paper (formal problem statement, algorithm,
   benchmark tables), clean commit history. The C++ language choice is
   driven by this goal; the problem's compute-bound tree search genuinely
   requires a compiled language, so the goals align.
2. **Site upgrade path.** Designed with a clean API so it can later run as a
   sidecar in the CS2-Final VPS pipeline (M7, separate decision). The
   "what did the heuristics miss" comparison study doubles as the business
   case for integration.

**Non-goals:** reimplementing market pricing (stays in Python), touching the
live site before M7, live data fetching of any kind.

## 2. Decisions Locked During Brainstorm

| Decision | Choice |
|---|---|
| Target | Standalone C++ library + CLI now; VPS integration later (M7) |
| Problem scope | Shared eval kernel; live-listing exact solver first; blueprint (buy-order) frontend later (M6) |
| Pricing truth | Python only. C++ consumes exported value tables; never prices |
| Objective | Dual top-K boards: top-K by EV$ profit AND top-K by ROI%, one search pass |
| Algorithm | Custom branch-and-bound (approach A); DP-grid bounds (approach B) added later as accelerator (M5) |
| Publicity | Solver public; data pipeline/exporter private (engine repo); synthetic generator for public demos |
| MIP libraries | Rejected (overhead-dominated on millions of tiny instances; weak portfolio signal) |

## 3. Architecture

```
tradeup-solver/            (this repo, public)
  core/      data model: Listing, Collection, Outcome, ValueTable; snapshot loader
  kernel/    deterministic math: normalized float, output-float formula,
             wear-band mapping, outcome odds, EV/ROI evaluation
  solver/    branch-and-bound: outer split enumeration, inner listing search,
             dual top-K heaps, thread pool
  cli/       `solve <snapshot> [--top-k 200] [--max-collections 3] [--threads N]`
             plus `verify` (brute-force cross-check mode) and `bench`
  bench/     benchmark harness + synthetic snapshot generator
  tests/     Catch2 (FetchContent); golden fixtures checked in
```

- C++20, CMake, zero runtime dependencies. Catch2 test-only.
- Private side (CS2-Final engine repo, NOT here): one exporter script
  producing snapshot files, and a fixture generator producing golden
  parity cases. Nothing in this repo ever reads the production DB.

## 4. Data Interface (Snapshot Schema v1)

Single self-contained versioned file. JSON in v1 (debuggable); binary format
only if load time ever matters (measured, not assumed).

Contents:

- **listings**: id, skin (market_hash_name), collection, rarity, float,
  price_cents. StatTrak handled as distinct skin namespace (same convention
  as engine `_st` suffix wrapping).
- **collections**: outcome skins per collection with rarity, float min/max.
- **value_table**: (outcome skin, wear condition) → net cents. Produced by
  the Python honest-lens pricing stack (never-sold veto, sale caps,
  cap_by_ref, fees already applied). C++ computes output float → condition →
  table lookup, nothing more.
- **meta**: schema version, export timestamp, source tag (real|synthetic).

**Parity guarantee:** Python exports golden fixtures — (combo of concrete
listings, split) → expected cost, avg normalized float, per-outcome output
floats, EV, ROI, all integer cents where applicable. C++ kernel must match
exactly. Kernel drift = red test, never silent divergence.

## 5. Solver Core

### Preprocessing
- Group listings into per-skin pools, sorted ascending price.
- **Dominance pruning:** within a pool, listing X is dead if some Y has
  price(Y) ≤ price(X) AND float(Y) ≤ float(X) (strict in at least one).
  Validity condition: lower float weakly better, i.e. the value table is
  non-increasing across wear bands for every outcome reachable from that
  skin's collection. Solver checks this per skin at load; non-monotone
  cases fall back to a two-sided Pareto frontier (correctness preserved,
  less pruning).

### Outer enumeration
- All collection subsets and slot splits summing to 10 slots.
- `--max-collections` default 3 (mirrors current site semantics —
  sibling-feature-parity rule); flag to raise. No pair_top/triple_top-style
  ranking caps: every split within the collection limit is visited.

### Inner branch-and-bound (per split)
- Fill slots in fixed order (collection by collection). Node state:
  cost-so-far, float-sum-so-far, next pool index per collection.
- Bounds per node:
  - **Cost lower bound:** sum of cheapest remaining listings per open slot.
  - **EV upper bound:** best odds-weighted outcome value achievable over the
    remaining float freedom (best-case float assumption for open slots).
- **Prune rule:** discard node only if its optimistic profit cannot enter
  the EV heap AND its optimistic ROI cannot enter the ROI heap.
- Leaf: avg normalized float → per-outcome output float
  (`out_min + nd*(out_max-out_min)`) → wear band → value lookup →
  odds-weighted EV; cost = Σ listing prices; both heaps offered the result.
- Dedupe results by frozenset of listing ids.

### Results
- Dual top-K heaps (EV$ and ROI%), K default 200. Output JSON: recipes with
  listing ids, split, cost, EV, ROI, per-outcome breakdown, and search
  stats (nodes visited, pruned, wall time).

### Parallelism
- Splits are independent → work queue over a thread pool. Per-thread heap
  pairs, merged deterministically (stable sort) at the end. Identical
  output for any thread count.

### Honesty guard
- Optional per-split node budget for pathological pools. If a split hits
  its budget, the run result carries `capped: true` and names the splits
  affected. Exactness is never claimed silently when capped. Default: no
  cap (fully exact).

### Phase B accelerator (M5)
- Per-pool DP table: (slots taken, discretized normalized-float-sum bucket)
  → min cost. Slots into the same bound interface as the M2 bounds;
  strictly tighter → more pruning. Discretization used ONLY for bounding
  (rounded optimistically), so exactness is preserved.

## 6. Milestones

- **M1** — Repo scaffold (CMake, CI, clang-format), snapshot schema v1,
  kernel complete, Python exporter + golden fixtures green.
- **M2** — Inner B&B for a single split; brute-force equivalence proven on
  small instances (≤20 listings).
- **M3** — Full outer loop, dual top-K, CLI, first real-snapshot run,
  Python-vs-C++ comparison report ("what the heuristics missed").
  **M3 = complete portfolio artifact.**
- **M4** — Performance pass: dominance, bound tightening, multithreading;
  benchmark writeup in README.
- **M5** — DP bounds (approach B); SIMD leaf eval only if profiling
  justifies it.
- **M6** — Blueprint frontend: exact buy-order F_k optimization (replaces
  greedy `optimize_fills` semantics). Separate spec when reached.
- **M7** — VPS integration sidecar. Separate spec + explicit deploy
  decision when reached.

Every milestone is independently shippable.

## 7. Testing

- **Golden parity:** Python-exported fixtures, exact integer-cent match in
  the kernel.
- **Brute-force equivalence:** on instances small enough to enumerate
  exhaustively, solver output must equal exhaustive optimum — proves
  bounds admissible (no true optimum ever pruned).
- **Determinism:** identical output across 1/4/16 threads.
- **Property tests:** dominance-pruned pool never changes the optimum
  (checked vs unpruned run on small instances).
- **Bench harness:** results table tracked in README; perf regressions
  visible in history (informational, not CI-blocking).

## 8. Portfolio Surface

- README as mini-paper: formal problem statement (combinatorial
  optimization with a distributional objective), complexity notes,
  algorithm description, benchmark tables (nodes/sec, prune rates, wall
  time vs pool size, thread scaling), and the missed-contracts study.
- Synthetic snapshot generator (realistic pool sizes/price/float
  distributions, seeded, deterministic) so anyone can run the demo without
  the private data pipeline — the moat is the data + pricing, not the
  search.

## 9. Risks & Mitigations

| Risk | Mitigation |
|---|---|
| Search-space blowup on huge pools | Dominance + bounds are the design; honesty-guard node budget as pressure valve (flagged, never silent) |
| Non-monotone value tables break dominance | Detected at load; two-sided frontier fallback |
| Kernel drift vs Python engine semantics | Golden fixtures, exact-match tests, fixtures regenerated whenever engine math changes |
| Scope creep (both problems in one core) | Phased milestones; M6 blueprint frontend deferred behind its own spec |
| Publishing edge | Solver public, exporter/pricing private, synthetic data for demos |
