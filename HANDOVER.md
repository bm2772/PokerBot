# Handover

Where the project stands and what comes next. Read this first if you are picking the work up.

## What this is

A poker expected-value (EV) engine in C++17. It is built in learning steps; each step compiles, runs and is tested before the next one starts.

| Step | Topic | Status | Files |
|------|-------|--------|-------|
| 1 | Cards and deck | Done | `src/cards.h/.cpp` |
| 2 | Hand evaluator | Done | `src/evaluator.h/.cpp`, `tests/test_evaluator.cpp` |
| 3 | Equity (exact + Monte Carlo) | Done | `src/equity.h/.cpp` |
| 4 | EV math (pot odds, call/bet EV) | Done | `src/ev.h/.cpp` |
| 5 | Ranges (notation, combos, card removal) | Done | `src/range.h/.cpp`, `tests/test_range.cpp` |
| 6 | Solver (CFR on Kuhn poker) | **Not started** | — |

## Build and run

```sh
make          # builds ./poker, ./test_evaluator, ./test_range
make test     # runs both test suites (should print "ALL PASSED" twice)
make run      # runs the demo
./poker equity <hero> <villain> [board]
```

`<hero>` and `<villain>` can be exact hands (`AsAh`) or ranges (`QQ+,AKs`, `random`). The CLI picks exact enumeration when it is cheap enough and Monte Carlo otherwise. Example: `./poker equity AsAh random` gives about 85.2%, which matches published figures.

## Key design decisions

- **Card encoding:** a card is one integer `rank*4 + suit` (0–51). Ranks 0–12 = 2…A. This makes a deck a simple array and lets a set of cards be a 64-bit mask.
- **Evaluator:** bitmask-based. It works for 5, 6 and 7 cards and returns a `HandScore` where a bigger number means a better hand. It is checked against the known counts of every 5-card and 7-card hand category.
- **Equity:** `equity_exact` enumerates every remaining board. `equity_monte_carlo` samples random boards. There are range versions too (`equity_vs_range_*`, `range_vs_range_monte_carlo`).
- **Ranges:** `Range::parse` turns notation into weighted combos. Combos that share a card with the hero's hand or the board are removed ("blockers"). This uses a 64-bit card mask.
- **Layout:** `src/` is the engine (a library). `apps/` and `tests/` are separate programs that link against it. Each header is the public interface of its `.cpp`.

## Git state

- Work branch: `ev-engine-h33gmb` (and `ev-engine`, which points to the same Step 5 commit). Neither has been merged.
- GitHub `main` has 3 commits these branches lack (including "Added comments"). Merging may hit conflicts in the same files.
- No pull request is open yet.
- Commit rule: **no Claude / AI co-author lines** in commits or PRs. The author is bm2772.

## Next steps

1. **Step 6, the solver.** Implement CFR (Counterfactual Regret Minimization) for Kuhn poker. Kuhn poker is a 3-card toy game with a known exact solution. In it, the first player's game value is −1/18 ≈ −0.0556 per hand, and player 1 bets the Jack with probability α in [0, 1/3] and the King with 3α. Test the solver against those numbers before moving on to bigger games.
2. Bring the branch up to date with `main`, then open a PR or merge.
3. Optional exercises:
   - see how suits change equity (e.g. AsKs vs QhJh compared with QsJs);
   - find the break-even shove size with `breakeven_fold_frequency`;
   - fix the small bias in range sampling, where a combo that clashes with the board is redrawn.
