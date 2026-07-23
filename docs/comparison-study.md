# What the heuristics missed — exact search vs a production enumerator

**Date:** 2026-07-23 · **Solver:** tradeup-solver M3 (single-threaded, budgeted B&B)

## The short version (plain English)

Both programs were given the same market data — real CS2 skin listings across
five rarity tiers — and asked to find the most profitable trade-up contracts.
Here's what happened, without the jargon.

### Who found the better deal?

| Tier | Better profit found by | Better ROI found by |
|---|---|---|
| Consumer → Industrial | Exact solver (+$0.21 vs −$0.02) | Exact solver (+3.7% vs −4.4%) |
| Industrial → Mil-Spec | Exact solver ($1.78 vs $1.40) | Exact solver (14.5% vs 10.6%) |
| Mil-Spec → Restricted | Exact solver ($0.90 vs $0.44) | Exact solver (39.9% vs 11.9%) |
| Restricted → Classified | Python heuristic ($0.78 vs $0.74) | Python heuristic (11.7% vs 11.4%) |
| Classified → Covert | Python heuristic ($4.49 vs $3.88) | Exact solver (+7.9% vs +6.8%) |

(This is an apples-to-apples comparison: both programs restricted to trade-ups
using 2 or fewer collections. The Python heuristic can also range wider, into
3–10-collection mixes the exact solver wasn't asked to search in this study —
that's a separate, not-head-to-head comparison covered further down.)

### Did the two programs even find the same recipes?

No. Of the exact solver's top 50 recipes in each tier, here's how many the
Python heuristic also came up with:

| Tier | Exact solver's top recipes | Also found by the Python heuristic |
|---|---|---|
| Consumer → Industrial | 50 | 0 |
| Industrial → Mil-Spec | 50 | 0 |
| Mil-Spec → Restricted | 50 | 0 |
| Restricted → Classified | 50 | 0 |
| Classified → Covert | 50 | 0 |
| **Total** | **250** | **0** |

The Python heuristic never generated any of these recipes to even consider
them — it's not that it saw them and ranked them lower.

### How long did each one take?

| Tier | Exact solver (1 CPU core) | Python heuristic | Checked every possible combination? |
|---|---|---|---|
| Consumer → Industrial | 98 s | ~14 s* | No |
| Industrial → Mil-Spec | 87 s | ~14 s* | No |
| Mil-Spec → Restricted | 441 s | ~14 s* | No |
| Restricted → Classified | 249 s | ~14 s* | No |
| Classified → Covert | 189 s | ~14 s* | No |

*The ~14-second figure was measured on the Consumer tier and is the one the
source data gives as the reference speed for the heuristic; it isn't
separately timed per tier.

Neither program checked every possible combination — there are more
combinations than atoms-in-a-lake scale numbers — so "best found" means best
found within a fixed search effort, not a mathematical guarantee.

## Setup

All five gun-tier live-market snapshots were exported from a production CS2
trade-up platform's database (engine loaders + honest-lens pricing stack;
see `README.md` § Data interface). Both the exact solver and the platform's
production heuristic enumerator were then evaluated **on identical data**:
same listings, same per-(outcome, condition) net value table, same fee
semantics. Any difference is search quality, not valuation.

| Snapshot | Collections | Listings | Outcomes | Priced values |
|---|---|---|---|---|
| Consumer → Industrial | 38 | 32,251 | 159 | 733 (62 unpriced) |
| Industrial → Mil-Spec | 44 | 24,004 | 152 | 674 (86 unpriced) |
| Mil-Spec → Restricted | 86 | 43,068 | 302 | 1,383 (127 unpriced) |
| Restricted → Classified | 75 | 35,368 | 177 | 805 (80 unpriced) |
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

| Run (all ≤2 collections, 500k nodes/split) | Splits | Nodes | Leaves | Wall | Rate |
|---|---|---|---|---|---|
| Consumer | 6,365 | 1.88B | 1.72M | 98.3 s | ~19M nodes/s |
| Industrial | 8,558 | 1.98B | 1.98M | 87.3 s | ~23M nodes/s |
| Mil-Spec | 32,981 | 9.24B | 15.2M | 441.1 s | ~21M nodes/s |
| Restricted | 25,050 | 7.80B | 5.81M | 248.8 s | ~31M nodes/s |
| Classified | 17,081 | 4.83B | 4.10M | 188.8 s | ~26M nodes/s |

Single thread, MSVC 19.51 `/O2`, Release. For scale reference the
production heuristic's full candidate set per tier is 25–39k combos,
evaluated in ~14 s of pure Python under the same value table.

## Results (top-50 boards, scope-matched)

The heuristic's filler frontier freely mixes collections: 84% of its
consumer combos use 3–9 collections. The exact runs above cover ≤2
collections, so the honest comparison restricts both sides to the same
scope (≤2 collections); unrestricted heuristic numbers are shown for the
two tiers detailed below.

### All five tiers (scope-matched, ≤2 collections)

| Tier | Best profit: exact | heuristic | Best ROI: exact | heuristic | Top-50 overlap |
|---|---|---|---|---|---|
| Consumer → Industrial | **+$0.21** | −$0.02 | **+3.7%** | −4.4% | 0/50 |
| Industrial → Mil-Spec | **$1.78** | $1.40 | **14.5%** | 10.6% | 0/50 |
| Mil-Spec → Restricted | **$0.90** | $0.44 | **39.9%** | 11.9% | 0/50 |
| Restricted → Classified | $0.74 | **$0.78** | 11.4% | **11.7%** | 0/50 |
| Classified → Covert | $3.88 | **$4.49** | **+7.9%** | +6.8% | 0/50 |

The budget-capped solver wins 7 of 10 boards in matched scope. The
standout is Mil-Spec: a 39.9%-ROI $2.26 contract against the heuristic's
11.9% best — 3.4× the return, on the tier with the deepest market (43k
listings). On every one of the five tiers, **all 50 of the solver's
top-50 recipes were combos the heuristic never generated** (250/250
never enumerated; 0/250 overlap).

Tier notes: on Consumer the scope-matched heuristic's best candidate
**loses money** while the solver finds profitable contracts. On Classified
the solver's 7.9%-ROI winner (a $49 contract) was never enumerated by the
heuristic, while the heuristic's best EV$ find edges the budget-capped
solver by 14% — a budget/M4 gap, not a structural one.

### All five tiers (heuristic unrestricted — its full 1–10-collection range)

The heuristic freely mixes collections via its filler frontier; the exact
runs cover ≤2 collections. Outside matched scope the comparison is
coverage-vs-coverage, not head-to-head on the same space:

| Tier | Best profit: exact (≤2 col) | heuristic (any) | Best ROI: exact (≤2 col) | heuristic (any) |
|---|---|---|---|---|
| Consumer → Industrial | $0.21 | $0.81 | 3.7% | 17.0% |
| Industrial → Mil-Spec | **$1.78** | $1.40 | 14.5% | 33.7% |
| Mil-Spec → Restricted | $0.90 | $2.78 | 39.9% | 50.1% |
| Restricted → Classified | $0.74 | $2.44 | 11.4% | 13.5% |
| Classified → Covert | $3.88 | **$4.49** | **7.9%** | 6.8% |

Every unrestricted heuristic win above comes from 3–10-collection mixes —
regions the ≤2-collection exact runs were never asked to search. Where the
heuristic's best is itself a ≤2-collection combo (Industrial profit,
Classified both boards), the scope-matched numbers apply and the solver
takes 3 of those 4 cells.

### Search effort per tier

| Tier | Heuristic combos | Exact full evals | Exact bound checks | Exact wall |
|---|---|---|---|---|
| Consumer | 24,720 | 1.72M | 1.88B | 98 s |
| Industrial | 25,398 | 1.98M | 1.98B | 87 s |
| Mil-Spec | 34,352 | 15.2M | 9.24B | 441 s |
| Restricted | 31,952 | 5.81M | 7.80B | 249 s |
| Classified | 39,006 | 4.10M | 4.83B | 189 s |

The heuristic's full candidate set evaluates in ~14 s of pure Python under
the same value table (measured, Consumer); the solver's runs evaluate
70–440× more complete recipes plus billions of bound computations at
~19–31M nodes/s on one thread. In production the Python pass additionally
spends its time in per-outcome DB pricing (~an hour per full sweep) — the
snapshot interface removes that entirely.

## Takeaways

1. **The candidate-generation gap is real and total.** Across all five
   tiers and both boards, not one of the exact solver's top-50 recipes was
   ever *generated* by the heuristic — 250 recipes, 0 overlap. The
   heuristic doesn't rank these poorly; it never sees them.
2. **Depth-first budgeted search has an exploration-order weakness.** With
   pools sorted by price, a capped DFS spends its budget in the
   cheapest-corner of each split. It still beats the heuristic in-scope on
   7 of 10 boards, but value-ordered exploration (M4) is the obvious next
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
