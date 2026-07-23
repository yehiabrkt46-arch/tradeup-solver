# M4+M5: Performance Pass + DP Bounds Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Turn `[CAPPED — NOT EXACT]` results on real tiers into exact results, via warm-start incumbents, multithreading across splits, and DP-grid completion bounds — without ever weakening exactness.

**Architecture:** All changes live behind the existing `bnb_solve_split` / `solve` interfaces. M4 adds (a) a warm-start pass that seeds both boards with one cheap leaf per split before search, (b) a thread pool over splits with per-thread boards merged deterministically at the end, plus shared monotone floor hints. M5 adds a per-pool DP table `min cost to take k items from suffix i with normalized-float sum in bucket b`, combined across pools at each node to produce a joint (cost, nd) bound that is strictly tighter than the current independent bounds. Discretization is used ONLY optimistically (bucket ranges widened to their extremes), so no true top-K member can ever be pruned — same admissibility argument as today, and the same brute-force equivalence suite must stay green.

**Tech Stack:** C++20, CMake multi-config (VS 18 bundled cmake at `C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe`), ctest, `std::thread`/`std::atomic`. No new dependencies.

**Invariants that must never break (from M1-M3 hard lessons):**
1. Pruning uses STRICT `<` against both board floors (equal bound may hide an equal-key lex-smaller leaf).
2. Any sampled EV bound must be computed at segment midpoints, never at breakpoints (FP round-trip can land one ulp across a wear boundary).
3. All prices integer cents; EV/profit doubles derived from integer cents.
4. `SolveStats.capped` honesty flag: if the node budget trips anywhere, the run is labeled capped.
5. Deterministic output: same snapshot + args → byte-identical result rows regardless of thread count.

---

### Task 1: Warm-start incumbents (M4a)

**Files:**
- Modify: `src/solver/solve.cpp` (before the split loop)
- Test: `tests/test_warmstart.cpp` (new)

The cheapest feasible combo of every split (first `need` items of each price-sorted pool) is evaluated and offered to both boards BEFORE any B&B search runs. This costs one `evaluate()` per split (~thousands, trivial) and raises both floors immediately, so the very first split searched already prunes against realistic floors instead of -inf.

- [ ] **Step 1: Write the failing test.** In `tests/test_warmstart.cpp`: build a synthetic snapshot (reuse helpers from `test_bnb.cpp`), call the new `warm_start(snapshot, splits, ev_board, roi_board)` and assert both boards are non-empty and every row's listing_ids are the cheapest-`need` per pool of its split. Also assert: running full `solve()` with warm start produces IDENTICAL final boards to a solve without it (add a bool arg or env toggle for the test) on a seed-fuzzed set of 10 synthetic snapshots — warm start must change performance only, never results.
- [ ] **Step 2: Run it, verify it fails** (function does not exist).
- [ ] **Step 3: Implement `warm_start` in solve.cpp.** For each feasible split: gather the cheapest `need` listings per pool (already price-sorted in bnb — replicate the sort here or hoist the sorted-pool construction so both share it), call `evaluate`, offer to both boards with the same Row construction as `offer_leaf` (sorted listing_ids, split parts, key = profit for ev board / roi for roi board). Skip infeasible splits exactly like `bnb_solve_split` does.
- [ ] **Step 4: Tests pass.** Run full suite: `ctest -C Debug` — all green including brute-force equivalence.
- [ ] **Step 5: Commit** `feat(m4): warm-start incumbents — seed boards with cheapest leaf per split`.

### Task 2: Threading across splits (M4b)

**Files:**
- Modify: `src/solver/solve.cpp`, `src/solver/solve.hpp` (add `threads` arg, default 1), `src/solver/topk.hpp` (floor hint), `src/cli/main.cpp` (`--threads N` flag, default = hardware_concurrency)
- Test: `tests/test_threads.cpp` (new)

Design (determinism-first):
- Work queue of splits (atomic index over the split vector).
- Each worker owns PRIVATE ev/roi TopK boards — no locking on offer.
- Shared floor hints: two `std::atomic<double>` (ev floor, roi floor), updated with a CAS-max loop whenever a worker's private board floor rises. Workers prune against `max(private floor, shared hint)`. Reading a stale (lower) hint is safe — pruning threshold too low never discards anything; the hint only ever rises.
- `stats` aggregated per worker, summed at the end; `capped` OR-ed.
- Merge: all private board rows offered into the final boards sequentially at the end. Determinism: final boards see the union of all surviving rows and TopK ordering is by (key, lex listing_ids) tie-break — union content may differ run-to-run only in rows BELOW the final floor, which merge discards; asserting final-board equality across thread counts is the test.

- [ ] **Step 1: Failing test.** `tests/test_threads.cpp`: seed-fuzz 10 synthetic snapshots; for each, run solve with threads=1 and threads=4; assert byte-identical final boards (rows, keys, listing_ids, order) and `capped` flags equal. Include one snapshot large enough that both boards fill (K exceeded) so floor interaction is exercised.
- [ ] **Step 2: Verify it fails** (no threads arg).
- [ ] **Step 3: Implement.** Thread pool = `std::vector<std::thread>` over an `std::atomic<size_t>` split cursor. Add `floor_hint()` support: `TopK::offer` unchanged; workers compute `effective_floor = max(local.floor(), shared.load(relaxed))`; after each offer that raises the local floor, CAS-max into shared. Node budget: keep a single shared `std::atomic<uint64_t>` node counter checked in dfs (relaxed increment; cap check same as now). Pass shared atomics into the existing dfs via Ctx fields (by pointer).
- [ ] **Step 4: Full suite green, both Debug and Release.** Also run the CLI on a synthetic snapshot with `--threads 1` vs `--threads 8`, diff the JSON output — identical.
- [ ] **Step 5: Commit** `feat(m4): multithreaded split search — private boards, shared monotone floor hints`.

### Task 3: Benchmark harness + M4 writeup (M4c)

**Files:**
- Create: `scripts/bench.py` (runs tus on the 5 real snapshots — snapshots NOT committed, snapshots/ is gitignored; the script itself is committed and works on any snapshot path)
- Modify: `README.md` (benchmark section: nodes/s single vs multi, warm-start effect, cap status per tier)

- [ ] **Step 1: bench.py**: args = snapshot path(s), thread counts; runs tus, parses stats JSON (nodes, leaves, pruned, capped, wall ms), prints a markdown table.
- [ ] **Step 2: Run on all 5 real snapshots** (consumer/industrial/mil-spec/restricted/classified) at threads=1 and threads=max, before/after warm start (env toggle). Record: nodes/s, wall time, capped y/n.
- [ ] **Step 3: README benchmark section** with the table + honest statement of which tiers still cap (M5 motivation).
- [ ] **Step 4: Commit** `docs(m4): benchmark harness + results`.

### Task 4: DP-grid completion bound (M5a — the core)

**Files:**
- Create: `src/solver/dpbound.hpp`, `src/solver/dpbound.cpp`
- Test: `tests/test_dpbound.cpp` (new)
- Modify: `src/solver/bnb.cpp` (bound call site), `src/solver/solve.hpp` (config: `dp_buckets`, 0 = off)

**Math.** Fix B buckets over normalized-float sum contribution. For pool p with price-sorted items, define suffix DP:
`D_p[i][k][b] = min total price of choosing k items from items[i..n) whose norm-sum s maps to bucket b`, where `bucket(s) = clamp(floor(s / delta), 0, B-1)`, `delta = total_max_norm_sum / B`.
Optimistic use: when bounding, a bucket b is treated as covering `[b*delta, (b+1)*delta)` and the EV bound for a candidate total-nd interval uses `steps.max_in` over the WIDENED interval — so discretization can only weaken (never strengthen) the bound: admissible.

Recurrence (computed once per pool per split, before dfs): exact running sums are not representable in bucketed states, so use the optimistic-bucket recurrence: `D_p[i][k][b] = min(D_p[i+1][k][b], price[i] + min over source buckets b')` where adding item i maps source bucket b' to BOTH `bucket(b'*delta + norm[i])` and `bucket((b'+1)*delta + norm[i])` (the true new sum lies in one of these one-or-two buckets; write the candidate min price into BOTH). This over-covers: some (k,b) states become reachable that aren't truly reachable, and each true completion is always represented at its true bucket or a neighbor with a cost that is a valid LOWER bound for anything mapping there. Bound may be loose, never over-tight — admissibility preserved. Document this argument in a comment block at the top of dpbound.cpp.

Memory: `n * (need+1) * B` int64 per pool. Guard: only build DP for pools where `n*(need+1)*B <= dp_state_cap` (config, default 64M entries); otherwise fall back to the M2 bound for that pool. B default 128.

Cross-pool combination at a node (pool_i, idx, taken, cost, norm_sum): for the CURRENT pool use `D[idx][need-taken][·]`; for each later pool q use `D_q[0][need_q][·]`. Precompute ONCE per split the suffix min-plus convolution `S_p[·]` of pools p+1..end (B-sized arrays). At a node, convolve the current-pool row with `S_{pool_i}` (one B×B pass ~16k ops at B=128 — too hot for every node). Mitigation: apply the DP bound ONLY when the M2 quick bound fails to prune but is close (`dp_trigger` margin, e.g. bound-minus-floor < 15% of max(1,|floor|)) or every `dp_every` nodes; both configurable, defaults chosen by benchmark in Task 5. The M2 bound remains the first-line check (nearly free).

Final bound: `profit_ub_dp = max over reachable total buckets b [ steps.max_in(widened nd interval of b, shifted by current norm_sum) - (cost + minCost(b)) ]`, analogously `roi_ub_dp`. Prune only if BOTH are strictly below their floors (same rule as today).

- [ ] **Step 1: Failing unit tests for the DP itself.** `tests/test_dpbound.cpp`: tiny pools (≤8 items) — enumerate ALL k-subsets by brute force, check for every subset that the DP cost stored at the subset's bucket (or admissible neighbor) is `<=` the subset's true price sum (lower-bound property, the admissibility core) and that `min over b of D[0][k][b]` equals the true min k-subset cost. Property-fuzz with 200 random seeds.
- [ ] **Step 2: Verify fails.**
- [ ] **Step 3: Implement dpbound.{hpp,cpp}** exactly per the math above. Pure, no solver deps beyond (price, norm) vectors.
- [ ] **Step 4: Unit tests green.**
- [ ] **Step 5: Integrate into bnb.cpp** behind `dp_buckets > 0`: build per-pool DPs + suffix convolutions in `bnb_solve_split` setup; in `dfs`, after the M2 bound fails to prune, if trigger condition, compute DP bound and prune on it (strict `<`, both boards). Stats: count `dp_prunes` separately.
- [ ] **Step 6: THE test that matters — brute-force equivalence with DP on.** Extend the existing seed-fuzz equivalence suite to run every case with `dp_buckets=16` (small B stresses the widening logic hardest) and assert identical boards vs brute force. Also identical boards DP-on vs DP-off on 20 fuzz seeds.
- [ ] **Step 7: Full suite green Debug+Release. Commit** `feat(m5): DP-grid completion bounds — admissible bucketed min-cost tables`.

### Task 5: DP tuning + final benchmark + docs (M5b)

**Files:**
- Modify: `README.md`, `docs/comparison-study.md`, `scripts/bench.py` (accept dp flags)

- [ ] **Step 1: Sweep** `dp_buckets ∈ {64,128,256}` × trigger settings on the two worst previously-capped real tiers; pick defaults by wall-time-to-exact (or best nodes-at-cap if still capped).
- [ ] **Step 2: Rerun all 5 tiers** with final defaults, max threads. Update README benchmark table; for any tier that flips capped→exact, rerun the affected comparison-study numbers and update `docs/comparison-study.md` (scope-matched + unrestricted tables), clearly marking which results changed from `[CAPPED]` to exact.
- [ ] **Step 3: README "Performance" section** — honest narrative: what M4/M5 bought, what still caps (if anything), the admissibility argument for the DP bound in two sentences.
- [ ] **Step 4: Commit** `docs(m5): DP bound tuning + updated benchmarks and comparison study`.

---

**Task order is strict** (2 depends on 1's board seeding being present to test floor interaction; 4 depends on 2's Ctx shape; 5 last). After Task 5: final code review pass, push, done — M6/M7 get their own specs.
