# M6+M7: Exact Blueprint Optimization + VPS Integration — Design

**Status**: approved direction ("start m6 and m7, be very careful — live website"). Code ships to repos; NOTHING deploys to the VPS without an explicit user "deploy".

## Problem

The live Blueprints feature (engine `blueprint.py`, pm2 `cf-blueprint`) proposes theoretical trade-ups as buy orders: per distinct skin a max-float cap F_k, priced from sales-derived OrderCurves. Two heuristic layers limit it today:
1. `optimize_fills` (blueprint_eval.py:576) picks F_k caps GREEDILY — seed at sales p50, one refinement visit per skin, hard cap 12 extra evals — over a grid of ≤3 distinct skins × ≤6 candidate floats (≤216 combos).
2. Recipe discovery (`enumerate_recipes` + rotating cursor windows) samples compositions heuristically — the same class of enumeration that generated 0 of the C++ solver's 250 top listing-based recipes in the M3 study.

## M6 — exact blueprint search (solver repo + engine repo, no deploy)

**Solver side** (`tradeup-solver`, public — no real data committed):
- Snapshot **schema v2, blueprint mode**: extends v1 with per-input-skin `candidate_bands`: `[{max_float, price_cents, evidence_n, typical_float}]` (engine exports these from OrderCurve at its own `candidate_floats` grid) and keeps v1 outcome `values` (float-blind, per condition). Meta gains `mode:"blueprint"`, `max_distinct` (3), `slots` (10; knife tier OUT OF SCOPE for M6 — guns only).
- New CLI mode **`tus blueprint <snapshot>`**: EXACT search over (composition: ≤ max_distinct skins with counts summing to slots) × (per distinct skin one F_k from its candidate_bands). Objective mirrors the engine's floor semantics exactly: FLOOR scenario = every input lands adversely at its cap F_k → output float via the standard formula → floor profit/ROI using float-blind outcome values and integer-cent costs `sum(count * price_cents(F_k))`. Upside scenario (typical_float per band) computed for reporting only. Dual top-K boards by floor profit and floor ROI; composition-level dedup keeps the best fill per composition (mirrors `recipe_signature` semantics). Output: boards JSON with per-skin `{mhn/source_id, count, F_k, price_cents, evidence_n}` + floor & upside result blocks.
- Exactness proof: brute-force reference inside the solver tests (exhaustive over compositions × fills on small synthetic instances, seed-fuzzed) — same pattern as M2.
- Search is tiny per composition (≤216 fills) but composition space is large; reuse M4 threading + bounds where they apply. Node budget + `capped` honesty flag as always.

**Engine side** (`CS2-Final`, private — code only, dormant):
- `scripts/export_blueprint_snapshot.py`: v2 exporter (per rarity) — anchors/candidate universe from the SAME queries the pass uses (`SALES_ANCHOR_SQL`, `SALES_CURVE_SQL` → OrderCurve → candidate_floats bands), outcome values via `RealizableValueCache` float-blind, `effective_buy_cost` baked in. Runs on VPS like export_solver_snapshot.py.
- `engine/solver_blueprints.py`: importer/validator. Reads solver boards JSON → reconstitutes `{mhn: F_k}` per proposal → **re-validates through the EXISTING Python path** (`synth_inputs` evidence gates + `evaluate_recipe` floor/upside) — the engine's evaluator stays the source of truth; any proposal whose engine-side floor diverges from the solver's by > 1 cent is dropped and logged (parity canary). Survivors are shaped exactly like `optimize_fills` output `(fill_fs, floor, upside)` and merged into the pass's candidate stream BEFORE `top_recipes_by_roi` dedup → standard `write_blueprints`, `refresh_board`, prune — zero schema changes, zero write-path changes.
- Gate: `SOLVER_BLUEPRINTS_ENABLED=0` default + `SOLVER_BIN` path env. Off → pass byte-identical to today.
- Golden parity fixtures: exporter → tiny snapshot → solver floor eval must match engine `evaluate_recipe` floor to the cent (the M1 kernel-parity pattern, now for the blueprint evaluator).

## M7 — VPS sidecar integration (deploy-gated)

- Linux build of `tus` (CMake works cross-platform; build ON the VPS with g++, binary at `/root/cs2-final/bin/tus`; never committed).
- `blueprint.py` optional stage (inside `run_pass`, guarded by the env gate): per gun tier — export v2 snapshot to a temp file → `subprocess.run` tus blueprint with hard timeout (`SOLVER_TIMEOUT_SEC`, default 120) and node budget → import/validate/merge as above. ANY failure (missing binary, timeout, bad JSON, crash) = log + `solver_skipped` counter + pass continues exactly as today. The solver can only ever ADD validated candidates, never block or degrade the pass.
- File-based handoff matches the repo's existing pattern (no long-running new process; runs within cf-blueprint's pass, no new pm2 entry, no ecosystem change).
- Deploy checklist (executed only on explicit "deploy"): drift-diff both repos, VPS suite green, build binary, ship files, `.env` gate stays 0, restart cf-blueprint, observe one dormant pass, then user decides to flip the gate. Rollback = gate to 0 (instant) or remove binary.

## Constraints honored (from recon)
- Fill shape stays `{mhn: F_k}` — one cap per distinct skin, never per slot.
- F_k always drawn from the engine's own candidate_floats grid → OrderCurve can price it and evidence gates apply.
- Floor = headline gate; upside nullable. `recipe_signature` composition dedup means one fill-variant per composition — solver emits only its best.
- ≤3 distinct skins, splits sum to 10, collection-name conventions per `enumerate_recipes`.
- Knife tier (5 slots, market-priced outputs) excluded from M6; revisit only if gun tiers prove out live.

## Testing
- Solver: brute-force equivalence (fuzzed), golden engine-parity fixtures, determinism across threads, capped honesty.
- Engine: importer unit tests (divergence drop, evidence-gate drop, shape), pass-integration test with a fake solver binary (echo canned JSON), env-off byte-identical test.
