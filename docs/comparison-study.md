# What the heuristics missed — exact search vs a production enumerator

**Date:** 2026-07-23 · **Solver:** tradeup-solver M3 (single-threaded, budgeted B&B)

## Setup

Two live-market snapshots were exported from a production CS2 trade-up
platform's database (engine loaders + honest-lens pricing stack; see
`README.md` § Data interface). Both the exact solver and the platform's
production heuristic enumerator were then evaluated **on identical data**:
same listings, same per-(outcome, condition) net value table, same fee
semantics. Any difference is search quality, not valuation.

| Snapshot | Collections | Listings | Outcomes | Priced values |
|---|---|---|---|---|
| Consumer → Industrial | 38 | 32,251 | 159 | 733 (62 unpriced) |
| Classified → Covert | 62 | 23,213 | 106 | 497 (33 unpriced) |

The heuristic side is the production candidate generator (shape-grid
enumeration: per-collection primaries, Pareto-frontier fillers, top-M
double-jackpot pairs) run with production flags, its combos re-evaluated
under the snapshot's value table with the engine's own float/odds math.

The exact side is `tus solve` with the **honesty-guard node budget**
(`--node-budget` per split). On these pool sizes (hundreds to thousands of
listings per collection) the M3 bounds cannot finish a fully exact search —
every reported run is stamped `[CAPPED — NOT EXACT]` by the solver itself
and is best understood as *anytime* search. Fully exact search at this
scale is what M4 (dominance pruning, value-ordered exploration, threading)
and M5 (DP bounds) exist for.

## Runs

| Run | Splits | Nodes | Leaves | Wall | Rate |
|---|---|---|---|---|---|
| Consumer, ≤1 collection, 3M/split | 38 | 56.7M | 1.52M | 6.3 s | ~9M nodes/s |
| Consumer, ≤2 collections, 500k/split | 6,365 | 1.88B | 1.72M | 98.3 s | ~19M nodes/s |
| Classified, ≤1 collection, 3M/split | 62 | 110M | 1.38M | 5.6 s | ~20M nodes/s |
| Classified, ≤2 collections, 500k/split | 17,081 | 4.83B | 4.10M | 188.8 s | ~26M nodes/s |

Single thread, MSVC 19.51 `/O2`, Release.

## Results (top-50 boards, scope-matched)

The heuristic's filler frontier freely mixes collections: 84% of its
consumer combos use 3–9 collections. The exact runs above cover ≤2
collections, so the honest comparison restricts both sides to the same
scope (≤2 collections); the unrestricted heuristic numbers are also shown.

### Consumer → Industrial

| Metric | Exact (capped) | Heuristic (≤2 col) | Heuristic (any) |
|---|---|---|---|
| Best profit | **+$0.21** | −$0.02 | $0.81 |
| Best ROI | **+3.7%** | −4.4% | 17.0% |
| Top-50 overlap | — | 0 / 50 | 0 / 50 |
| Exact top-50 never enumerated by heuristic | 50 / 50 | | |

Within its scope the solver finds *profitable* contracts where the
scope-matched heuristic's best candidate **loses money** — the shape-grid
generator never enumerated a single one of the solver's top 50 sets.

### Classified → Covert

| Metric | Exact (capped) | Heuristic (≤2 col) | Heuristic (any) |
|---|---|---|---|
| Best profit | $3.88 | **$4.49** | $4.49 |
| Best ROI | **+7.9%** | +6.8% | +6.8% |
| Top-50 overlap | — | 0 / 50 | 0 / 50 |
| Exact top-50 never enumerated by heuristic | 50 / 50 | | |

Mixed: the solver wins the ROI board (its 7.9% winner — a $49 contract —
was never enumerated by the heuristic), while the heuristic's best EV$ find
edges out the budget-capped solver by 14%. A larger budget (or the M4
improvements) closes that gap; the budget here spent under 4 minutes.

## Takeaways

1. **The candidate-generation gap is real and total.** Across both tiers
   and both boards, not one of the exact solver's top-50 recipes was ever
   *generated* by the heuristic — 200 recipes, 0 overlap. The heuristic
   doesn't rank these poorly; it never sees them.
2. **Depth-first budgeted search has an exploration-order weakness.** With
   pools sorted by price, a capped DFS spends its budget in the
   cheapest-corner of each split. It still beats the heuristic in-scope on
   3 of 4 boards, but value-ordered exploration (M4) is the obvious next
   win — as is dominance pruning, which on 3-cent consumer pools should
   collapse most of the search space outright.
3. **The heuristic's edge is scope, not precision.** Its unrestricted wins
   come from 3–9-collection filler mixes that the ≤2-collection exact runs
   don't cover. Raising `--max-collections` is purely a compute question —
   exactly the M4/M5 roadmap.

## Honest caveats

- Capped runs are lower bounds on the exact optimum, and the solver says so
  itself (`capped: true`, per-split indices listed). No exactness is
  claimed on real tiers at M3.
- The shared value table is float-blind (per condition). The production
  engine also has a float-aware valuation layer that neither side used here.
- The production engine applies a 95% priced-probability-mass acceptance
  gate downstream of enumeration; neither side applied it here.
- Exactness of the search itself (bounds admissibility, tie-breaks) is
  proven by brute-force equivalence on 20 seeded synthetic instances plus
  golden-parity fixtures against the production engine's math — see
  `tests/`.
