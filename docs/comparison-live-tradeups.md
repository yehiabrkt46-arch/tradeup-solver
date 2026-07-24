# M8: Exact Solver vs Production Heuristic on the LIVE Trade-Ups Board

**Date:** 2026-07-24. **Setup:** production DB snapshot per tier, `tus solve --node-budget 500000 --threads 4 --top-k 200 --max-collections 2` (scope-matched to the heuristic's ≤2-collection recipes), run on the production host niced below the live services. Every solver proposal was **re-validated through the engine's own evaluator** (`evaluate_tradeup`) in two layers: a float-blind parity canary against the solver's own snapshot values (1-cent tolerance), then a live re-score with the production float-aware valuation — the same scoring a heuristic-found board gets.

## Headline numbers

| Tier | Solver wall (4 thr) | Nodes | Capped? | Proposals → validated | Canary fails | Novel sigs vs heuristic | Best profit: solver vs heur (¢) | Best ROI: solver vs heur (%) |
|---|---|---|---|---|---|---|---|---|
| Consumer | 34.8 s | 1.89 B | yes | 265 → 265 | 0 | 8 (heur: 273) | **173 vs 95 (+78)** | 13.0 vs 32.2 |
| Industrial | 38.6 s | 1.96 B | yes | 237 → 237 | 0 | 26 (heur: 783) | **327 vs 173 (+154)** | 23.2 vs 50.4 |
| Mil-Spec | 164.1 s | 9.24 B | yes | 396 → 396 | 0 | 163 (heur: 1040) | 26 vs 105 (−79) | 20.2 vs 23.5 |
| Restricted | 118.0 s | 7.73 B | yes | 400 → 400 | 0 | 75 (heur: 2095) | 95 vs 3573 (−3478) | 10.2 vs 13.1 |
| Classified | 72.5 s | 4.58 B | yes | 395 → 395 | 0 | 35 (heur: 2670) | 321 vs 1039 (−718) | 6.8 vs 7.0 |

Total solver cost per full pass: **~428 s of 4-thread CPU** (the live finder's whole cycle interval is 600 s).

Float-blind (solver objective) vs float-aware (live objective) EV gap on survivors: mean 32–37 ¢ at the two cheap tiers, < 0.4 ¢ at the three upper tiers.

## What the run proved

- **The integration is correct.** 1,693 proposals, 1,693 validated, **zero drops of any kind and zero parity-canary failures** — the id round-trip, cost math, probability model and kernel agree with the engine to the cent, at production scale, on all five tiers.
- **Zero composition overlap** with the heuristic (0 common signatures in every tier) — consistent with the M3 offline study: the two searches genuinely explore different regions.

## Why the solver still loses on the live objective

The solver is *exact under budget* on **its snapshot's objective**: float-blind, zero-blocked (never-sold outcomes valued 0) values. The production board is scored **float-aware**. The heuristic optimizes the live objective *directly*; the solver optimizes a proxy. Where the proxy diverges from live valuation — float premiums, outcomes the conservative snapshot zeroes but the live valuation prices — the solver never chases the boards the heuristic finds. Result: after live re-scoring, the solver's best board beats the heuristic's in only 2 of 5 tiers and loses by up to $34.78 (Restricted best-profit). Every tier was also node-capped (`[CAPPED — NOT EXACT]`), so within a split the search can terminate before reaching the heuristic's pick even on its own objective.

Contrast with M6/M7 (blueprints), where the solver **was** deployed: there the snapshot carries the same buy-order band prices and floor semantics the engine itself uses, so the solver's objective *is* the engine's objective — and it won. Objective parity, not raw exactness, is what made that integration pay.

## The short version (plain English)

We asked: should the C++ solver also power the *live listings* board, like it now powers Blueprints? We ran it against the current Python finder on the real production data, and had the site's own scoring double-check every single answer the solver gave. The plumbing was flawless — every one of ~1,700 solver answers checked out to the cent. But the solver plans using a simplified price sheet (it can't see the float-quality price premiums the live site uses), so the boards it picks, while valid and modestly profitable, are usually **worse than what the Python finder already surfaces** — and it would cost ~7 minutes of heavy CPU on the live server every 10-minute cycle. **Verdict: don't deploy.** The one way to change this verdict is to teach the solver's input file the same float-aware prices the site uses (a schema-v3 project), the same trick that made the Blueprints integration a win.

## Decision

**NOT deployed.** The env-gated hook was intentionally not shipped; the live site runs the Python heuristic unchanged. The importer/validator, pure exporter and comparison harness are kept (engine repo) — they are the ready-made foundation for a schema-v3 float-aware retry if that's ever wanted.
