# Handover

Where the project stands and what comes next. Read this first if you are picking the work up.

## What this is

A poker expected-value (EV) engine and game-theory solver in C++17. It is built in learning steps; each step compiles, runs and is tested before the next one starts.

| Step | Topic | Status | Files |
|------|-------|--------|-------|
| 1 | Cards and deck | Done | `src/cards.h/.cpp` |
| 2 | Hand evaluator | Done | `src/evaluator.h/.cpp`, `tests/test_evaluator.cpp` |
| 3 | Equity (exact + Monte Carlo) | Done, multithreaded | `src/equity.h/.cpp`, `src/parallel.h` |
| 4 | EV math (pot odds, call/bet EV) | Done | `src/ev.h/.cpp`, `tests/test_ev.cpp` |
| 4b | Kelly sizing (bankroll, risk of ruin, stakes) | Done | `src/ev.h/.cpp`, `tests/test_ev.cpp` |
| 5 | Ranges (notation, combos, card removal) | Done | `src/range.h/.cpp`, `tests/test_range.cpp` |
| 6 | Solver: CFR on Kuhn poker | Done | `src/kuhn.h/.cpp`, `tests/test_kuhn.cpp` |
| 7 | Solver: CFR+ on a real river spot | Done | `src/solver.h/.cpp`, `tests/test_solver.cpp` |

## Build and run

```sh
make          # builds ./poker and every test program
make test     # runs all 5 test programs (each prints "ALL PASSED")
make run      # runs the demo of every step
./poker equity <hero> <villain> [board]
./poker river <board> <oop range> <ip range> [pot] [stack] [iterations]
./poker kelly <win rate bb/100> <std dev bb/100> [bankroll]
```

`<hero>` and `<villain>` can be exact hands (`AsAh`) or ranges (`QQ+,AKs`, `random`). The CLI picks exact enumeration when it is cheap enough and Monte Carlo otherwise. Example: `./poker equity AsAh random` gives about 85.2%, which matches published figures.

## Key design decisions

- **Card encoding:** a card is one integer `rank*4 + suit` (0–51). Ranks 0–12 = 2…A. This makes a deck a simple array and lets a set of cards be a 64-bit mask.
- **Evaluator:** bitmask-based. It works for 5, 6 and 7 cards and returns a `HandScore` where a bigger number means a better hand. It is checked against the known counts of every 5-card and 7-card hand category.
- **Equity:** `equity_exact` enumerates every remaining board. `equity_monte_carlo` samples random boards. There are range versions too (`equity_vs_range_*`, `range_vs_range_monte_carlo`).
- **Multithreading:** Monte Carlo work is cut into 64 fixed chunks, each with a seed derived from the user's seed, and threads take chunks from an atomic counter (`src/parallel.h`). Results depend only on the seed, never the thread count (tested bit-for-bit). Default `threads = 0` = all cores. Errors in worker threads are re-thrown on the caller.
- **Kelly:** for a normal-ish result with win rate μ and std dev σ (same units, e.g. bb/100), the Kelly bankroll is σ²/μ big blinds; risk of ruin is exp(−2μB/σ²) (13.5% at full Kelly, 1.8% at half).
- **Ranges:** `Range::parse` turns notation into weighted combos. Combos that share a card with the hero's hand or the board are removed ("blockers"). This uses a 64-bit card mask.
- **Kuhn CFR (Step 6):** vanilla CFR, visiting all 6 deals per iteration; info sets are `card + history` strings ("Qpb"). Exploitability is exact: best responses try all 2^6 pure strategies.
- **River solver (Step 7):** builds the betting tree from a size menu (`RiverSpot`), runs CFR+ with alternating updates over whole ranges at once, and evaluates showdowns in O(n + m) with a strength-sorted sweep plus per-card sums for card removal. Utilities are chips won minus chips put in on the river, so the two players' EVs add up to the pot. Every subtree is visited each iteration, even ones the opponent never enters, so the player's own average strategy there keeps updating (skipping them froze early guesses and left exploitability stuck at ~0.6%).
- **Layout:** `src/` is the engine (a library). `apps/` and `tests/` are separate programs that link against it. Each header is the public interface of its `.cpp`.

## Git state

- Work branch: `ev-engine` (local), which contains `ev-engine-h33gmb` (this handover) plus Steps 4b, 6 and 7 and multithreading. Not yet pushed or merged.
- GitHub `main` has 3 "Added comments" commits these branches lack. Despite the name they *remove* explanatory comments from `src/cards.h/.cpp` and the old `src/main.cpp` (which this branch moved to `apps/main.cpp`). Merging will conflict in those files; decide which side's comments to keep.
- No pull request is open yet.
- Commit rule: **no Claude / AI co-author lines** in commits or PRs. The author is bm2772.

## Next steps

1. Bring the branch up to date with `main` (resolve the comment conflicts above), then open a PR or merge.
2. Turn and flop solving: add chance nodes for the cards still to come; bucket hands by strength to keep the tree small. The river solver's tree and CFR+ loop carry over.
3. Optional exercises:
   - see how suits change equity (e.g. AsKs vs QhJh compared with QsJs);
   - find the break-even shove size with `breakeven_fold_frequency`;
   - leave Kuhn's α free and watch which equilibrium CFR lands in from different starting regrets.

Note: an earlier version of this list mentioned a "small bias in range sampling, where a combo that clashes with the board is redrawn". The current code has no such redraw: `live_combos` removes board-clashing combos before sampling, and range-vs-range rejects *both* combos when they clash, which samples pairs in exact proportion to their weights.
