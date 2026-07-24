# M8: Solver on the Live Trade-Ups Board — Compare-First Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Wire the exact C++ solver (`tus solve`, v1 listings mode) into the live trade-ups FINDER (cf-discovery) the same way M6/M7 wired `tus blueprint` into cf-blueprint — but **comparison-first**: build everything dormant, run a production-scale solver-vs-heuristic comparison with full engine re-validation, and only then decide (user call) whether to arm on the live site.

**Architecture:** Engine-side only — the solver binary and `tus solve` already exist and are deployed on the VPS (`/root/cs2-final/bin/tus`). Three new/changed pieces in CS2-Final: (1) `engine/solver_tradeups.py` — importer/validator that maps solver `listing_ids` back to real listings and re-scores through `engine/gun_eval.py:evaluate_tradeup`; (2) a pure `build_snapshot(...)` refactor of `scripts/export_solver_snapshot.py` so the future hook and the comparison script share one exporter; (3) `scripts/compare_solver_tradeups.py` — the offline comparison harness that produces the deploy/no-deploy evidence. The `_run_tier` hook itself (Task 4) is written last and **stays local until the user approves deploy**.

**Tech stack:** Python 3 (CS2-Final engine), existing C++ `tus` binary via subprocess, PostgreSQL on VPS.

---

## Critical parity facts (read before any task)

These were established by direct code reading; implementers must respect them.

1. **Listing ids round-trip verbatim.** v1 snapshot `listings[].id` is `int(listing_id)` of the real DB id (`scripts/export_solver_snapshot.py`), and solver output `by_ev[i].listing_ids` / `by_roi[i].listing_ids` return those exact int64s, sorted ascending, no remapping (`tradeup-solver src/cli/main.cpp:19-29`, `bnb.cpp:140`). Importer joins them straight back to loaded listings.
2. **Fees:** snapshot `listings[].price_cents` is `effective_buy_cost(raw)` (baked). `evaluate_tradeup` applies `effective_buy_cost` itself to each input's `price_cents` (`engine/gun_eval.py:46`). Therefore the validator must feed evaluate_tradeup the **raw combo dicts** (raw DB `price_cents`, as `load_gun_inputs` returns them) — both sides then compute the identical `sum(effective_buy_cost(raw))`. Never feed snapshot (already-fee'd) prices into evaluate_tradeup.
3. **Values are float-blind in the snapshot but float-aware live.** Snapshot outcome `values[cond]` come from `value_lookup(name, cond, None)`. The live pass's `value_lookup` (`RealizableValueCache(c).value`) is called with `pred_float` (`gun_eval.py:56`) and is float-aware in production (FLOAT_AWARE_VALUATION=1). So solver EV and live engine EV legitimately diverge. Consequently:
   - **Layer 1 — float-blind parity canary (strict, 1 cent):** re-evaluate the solver recipe with a value lookup built FROM THE SNAPSHOT'S OWN values table (`(name, cond) -> cents`, float argument ignored). `total_cost_cents` must match solver `cost_cents` exactly and `expected_value_cents` must match solver `ev_cents` within 1 cent (rounding). Failure = mapping/kernel bug → drop proposal + log. This mirrors M7's PARITY_TOLERANCE_CENTS canary.
   - **Layer 2 — live re-score (truth):** re-evaluate with the pass's real `value_lookup`/`floor_lookup`. The RESULT dict from this layer is what gets compared/merged; solver economics are discarded. Standard gates apply naturally: `evaluate_tradeup` returns None below ACCEPT_PROB; caller drops below `min_roi`. Log the float-blind-vs-float-aware EV delta per tier (info, not error).
4. **Probability model identical:** kernel golden-parity vs `engine/odds.py` + `engine/floatmath.py` was proven in M1 (200-case fixtures). The canary re-proves it end-to-end per proposal.
5. **`stats.capped == true` is expected at real scale** (comparison study: every tier capped at 500k nodes/split). Capped = "best found under budget", still valid proposals — never a drop reason. Record it in reports.
6. **Dedup key on merge:** `engine/merge.py:trade_up_sig` = composition multiset + float bucket. Solver proposals that duplicate heuristic finds merge/refresh naturally; no special-casing (same as M7).

## Production env (VPS, for the comparison run — do not change .env yet)

`SOLVER_BIN=/root/cs2-final/bin/tus` already set. Comparison uses explicit CLI flags, not env. Candidate production settings to measure: `--node-budget 500000 --threads 4 --top-k 200 --max-collections 3`, plus a cheaper `--node-budget 100000` variant. Wall-time target: solver total across 5 tiers must fit comfortably inside cf-discovery's 600s interval, or the recommendation must say "run every Nth pass".

---

### Task 1: `engine/solver_tradeups.py` — importer/validator (pure, no DB, no subprocess)

**Files:**
- Create: `engine/solver_tradeups.py`
- Test: `tests/test_solver_tradeups.py`

Mirror `engine/solver_blueprints.py`'s structure and docstring style.

- [ ] **Step 1: Write failing tests** covering the public API below (build tiny in-memory fixtures: 2 collections, 3 skins, ~14 listings, 2 outcomes with per-condition values; construct a fake solver `boards.json` dict by hand).

Public API:

```python
PARITY_TOLERANCE_CENTS = 1

def load_solver_boards(boards: dict) -> list[dict]:
    """Concatenate boards['by_ev'] + boards['by_roi'] rows (each {'listing_ids': [int,...],
    'split': [...], 'cost_cents': int, 'ev_cents': float, 'profit_cents': float, 'roi': float}),
    deduped by tuple(listing_ids) preserving first occurrence."""

def index_listings(by_col: dict[str, list[dict]]) -> dict[int, dict]:
    """{int(listing['id']): listing} over every collection's combo dicts (the raw
    load_gun_inputs shapes: id, skin_id, skin_name, collection_id/collection_name,
    price_cents (RAW), float_value, min_float, max_float). Ids arrive as DB strings —
    index by int(id). Duplicate int id across collections -> ValueError (corrupt input)."""

def snapshot_value_lookup(snapshot: dict):
    """Float-blind lookup closure from the snapshot's own outcomes[].values:
    (name, cond, _f) -> cents or 0. Used ONLY for the parity canary."""

def validate_proposal(row: dict, listings_by_id: dict[int, dict],
                      outcomes_by_col: dict[str, list[dict]],
                      snapshot_lookup, value_lookup, floor_lookup,
                      type_: str, min_roi: float) -> dict | None:
    """One solver row -> a fully engine-scored trade-up dict, or None (dropped).
    Steps, in order, each drop logged via logging.getLogger(__name__).warning:
      1. Map every listing_id via listings_by_id; any miss -> drop ('unknown_listing').
      2. Rebuild inputs list (the raw combo dicts). Outcomes = union of
         outcomes_by_col[col] for the collections present in inputs (dedup by id),
         exactly what evaluate_combos passes for that combo.
      3. CANARY: evaluate_tradeup(inputs, outcomes, price_lookup=None-safe stub,
         type_=type_, floor_price_lookup=None, value_lookup=snapshot_lookup).
         None -> drop ('canary_reject'). Else require
         result['total_cost_cents'] == row['cost_cents'] and
         abs(result['expected_value_cents'] - row['ev_cents']) <= PARITY_TOLERANCE_CENTS
         -> else drop ('parity_divergence', log both numbers).
      4. LIVE: evaluate_tradeup(..., value_lookup=value_lookup,
         floor_price_lookup=floor_lookup). None -> drop ('live_reject').
         result['roi_percentage'] < min_roi -> drop ('below_min_roi').
      5. Return the LIVE result dict. Check engine/persist.py TRADE_UP_COLUMNS first:
         if 'origin' is a real column populated by discovery rows, set
         result['origin'] = 'solver'; otherwise add nothing extra."""
```

- [ ] **Step 2: Run tests, verify fail. Implement. Tests green.** Cover at minimum: happy path (canary passes, live result returned), unknown listing id, parity divergence (tampered ev_cents), live gate rejection (accept-prob fail via unpriced outcomes), below-min_roi drop, dedup in load_solver_boards, int-id indexing from string DB ids.
- [ ] **Step 3: Run FULL engine test suite** (`python -m pytest tests/ -x -q`) — no regressions.
- [ ] **Step 4: Commit** `feat: solver trade-ups importer/validator (M8, dormant)` — plain message, NO Claude trailers (hard repo rule).

### Task 2: Pure `build_snapshot` refactor of `scripts/export_solver_snapshot.py`

**Files:**
- Modify: `scripts/export_solver_snapshot.py`
- Test: `tests/test_export_solver_snapshot_v1.py` (create; note tests/test_export_blueprint_snapshot.py covers the v2 exporter — separate file)

Mirror what M6 did to `export_blueprint_snapshot.py`: extract a pure `build_snapshot(by_col, outcomes_by_col, value_lookup, rarity, out_rarity, variant='normal') -> dict` (no DB, no I/O) producing the existing v1 schema **unchanged byte-semantics**: dense int skin ids with `source_id`=db skin id, outcomes id base 1000000, `values` float-blind net cents with unpriced omitted, `listings[].id = int(listing_id)`, `listings[].price_cents = effective_buy_cost(raw)`. `main()` becomes a thin DB-wired wrapper calling it — CLI behavior identical.

- [ ] **Step 1: Failing tests** — pure-builder tests on in-memory fixtures: id mapping/round-trip, fee baking, unpriced-value omission, plus every guard the current script applies (read the current file first and replicate its guards exactly — do not "improve" them).
- [ ] **Step 2: Implement refactor. Tests green. Full suite green.**
- [ ] **Step 3: Commit** `refactor: pure build_snapshot for solver v1 exporter (M8)` — no trailers.

### Task 3: `scripts/compare_solver_tradeups.py` — the comparison harness

**Files:**
- Create: `scripts/compare_solver_tradeups.py`
- Test: `tests/test_compare_solver_tradeups.py` (pure parts only)

Runs ON THE VPS (DB there). Per tier: load the same inputs discovery loads, export snapshot (Task 2 builder), run solver via subprocess, validate every solver row (Task 1), then compare against the heuristic run on the SAME data.

- [ ] **Step 1: Structure** (argparse: `--rarity`, `--variant normal`, `--node-budget 500000`, `--threads 4`, `--top-k 200`, `--max-collections 3`, `--solver-bin` default env SOLVER_BIN, `--timeout-sec 900`, `--out-json` report path):
  1. Load `by_col`/`eligible`/`outcomes_by_col` + build `value_lookup`/`price_lookup`/`floor_lookup` EXACTLY as `engine/gun_discovery.py:_run_tier` does (import and reuse the same functions/classes — `load_gun_inputs`, `load_outcomes`, `RealizableValueCache`, `effective_sell_proceeds`, `listing_floor`, `listing_ask_median` with the same memoization; replicate gun_discovery.py lines 286-312 faithfully).
  2. Build snapshot (Task 2), write temp file, run `tus solve` with the flags, time the wall clock (subprocess wall, not solver-internal), read boards.json + its `stats`.
  3. Validate all rows via Task 1; tally drops by reason; collect survivors.
  4. HEURISTIC side, same data: call `_run_tier(c, by_col, eligible, outcomes_by_col, type_, min_roi=MIN_ROI_PERCENT, variant)` — the real production path, same connection. (Re-runs enumeration; acceptable for a one-shot comparison script.)
  5. Report (print markdown + write JSON): per tier — solver stats (nodes, capped, wall secs subprocess + solver-internal), proposals/validated/drop-reasons, canary failures (MUST be 0), top-20 by profit and by ROI for BOTH sides (profit_cents, roi_percentage, chance_to_profit), overlap count via `engine.merge.trade_up_sig` on both sides' result dicts, count of solver survivors whose signature is NOT on the heuristic list (novel finds), best-profit and best-ROI deltas (solver_live_scored - heuristic), and float-blind vs float-aware EV delta stats (mean/max) over survivors.
- [ ] **Step 2: Tests** for the pure comparison/report helpers (signature overlap, drop-tally, delta computation) with fixtures; no DB/subprocess in tests.
- [ ] **Step 3: Full suite green. Commit** `feat: solver-vs-heuristic live trade-ups comparison harness (M8)` — no trailers.

### Task 4: `_run_tier` hook (LOCAL ONLY until deploy decision)

**Files:**
- Modify: `engine/gun_discovery.py` (additive), `blueprint.py` untouched
- Test: `tests/test_discovery_solver_hook.py` (create)

- [ ] **Step 1:** Add `solver_augment_tier(...)` twin (module-level function in `gun_discovery.py` — mirror `blueprint.py:solver_augment_tier` at line 344 structurally): gate `SOLVER_TRADEUPS_ENABLED == "1"` read at CALL time (first line, zero cost when off), lazy imports, build snapshot in-process (Task 2 builder — by_col/outcomes/value_lookup already in `_run_tier` scope), tempdir, subprocess `SOLVER_BIN solve <snap> --out <boards> --top-k SOLVER_TOP_K --node-budget SOLVER_TRADEUPS_NODE_BUDGET (default 500000) --threads SOLVER_THREADS --max-collections 3`, timeout `SOLVER_TRADEUPS_TIMEOUT_SEC` (default 600), validate via Task 1, return list of engine-scored dicts. ENTIRE body try/except → log `[discovery] solver_skipped tier=...` + return `[]`. In `_run_tier`, after `evaluate_combos(...)` returns, extend results with hook output, dedupe by the same input-listing-id signature `evaluate_combos` uses (read `gun_discovery.py:190` and reuse that key), re-sort by the same ranking evaluate_combos returns, and print the summary line `[discovery] solver tier={type_}: proposals=N validated=N dropped=N` (print, not logging — pm2 out.log convention).
- [ ] **Step 2:** Tests with mocked subprocess (monkeypatched `subprocess.run` writing a canned boards.json): gate-off = zero side effects, gate-on happy path merges + dedupes, solver failure = pass results unchanged + skip logged, timeout path.
- [ ] **Step 3: Full suite green. Commit** `feat: env-gated solver hook in live trade-ups finder (M8, dormant)` — no trailers. **Do NOT ship this file to the VPS in the comparison phase.**

### Task 5 (orchestrator, not a subagent): VPS comparison run + report + recommendation

- [ ] Drift-diff VPS copies of every file about to ship (`engine/solver_tradeups.py` new, `scripts/export_solver_snapshot.py`, `scripts/compare_solver_tradeups.py` new) — ship ONLY those three (hook stays local). Back up the modified exporter on VPS first.
- [ ] Run comparison per tier (5 gun tiers, normal variant) at 500k budget / 4 threads; if any tier's subprocess wall > ~180s, rerun that tier at 100k for the timing table. Run with pm2 processes untouched; nice/ionice the solver (VPS is live).
- [ ] Assemble the deploy/no-deploy evidence: per-tier table (wall time, capped?, proposals→validated→dropped by reason, canary failures, novel finds, best-profit/best-ROI deltas after live re-scoring, float-blind vs float-aware EV delta). Write to `docs/comparison-live-tradeups.md` in the solver repo (public-safe: aggregates only, no listing ids, no snapshot files) + plain-English verdict section.
- [ ] Recommendation to user: deploy (with proposed env settings + pass cadence) or don't (with reason). **No .env change, no hook ship, no restart without explicit user "deploy".**

## Success criteria

- Canary failures = 0 across all tiers (any failure = mapping/kernel bug, fix before recommending anything).
- Comparison report answers: does the solver, after live float-aware re-scoring and all production gates, still surface boards the heuristic misses, and at what wall-time cost?
- Live site untouched throughout (gate off, hook not shipped, no restarts).
