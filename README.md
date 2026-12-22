# PokerBot

A game-theoretic poker engine for heads-up No-Limit Texas Hold'em, written in C++17 with no dependencies.

It can:
- score any 5–7 card hand (about 50 million seven-card hands a second on one core);
- work out equity (how often a hand wins) exactly or by multithreaded Monte Carlo, for a hand or a range against a range;
- turn equity into decisions with expected value (EV), pot odds and bluff break-even;
- size bankrolls and stakes with the Kelly criterion;
- find Nash equilibria with CFR (counterfactual regret minimization): first on Kuhn poker, a toy game whose exact answer is known, then on real river spots.

## Build and run

You need a C++17 compiler (`clang++` or `g++`) and `make`.

```bash
make            # build everything
make run        # guided demo of every step
make test       # run all tests
```

## Command-line tool

```bash
./poker equity AhKh QsQd 7h2h9c                 # hand vs hand, on a flop
./poker equity AhQc "TT+, AK"                   # hand vs range, preflop
./poker equity "22+" "TT+, AK" Kh7d2c           # range vs range
./poker river "Kh 9s 5d 2c Jh" "22+, AJ+, KQ" "TT+, AK, KJs" 100 200
                                                # solve a river: board, OOP range, IP range, pot, stack
./poker kelly 5 100 10000                       # win rate & std dev in bb/100, bankroll
```

Range notation: `QQ`, `AKs`, `AKo`, `AK`, `TT+`, `ATs+`, `55-88`, `A2s-A5s`, `AhKh`, `any`, with an optional weight such as `AKs:0.5`, joined by commas.

## How it's built

The engine was built in steps, each one using the step before it.

| Step | Files | What it adds |
|---|---|---|
| 1 | `src/cards.*` | Cards stored as one number 0–51 (`rank*4 + suit`), parsing, deck |
| 2 | `src/evaluator.*` | 7-card evaluator; the score is one integer where bigger is better (bitmask straights) |
| 3 | `src/equity.*` | Exact equity by trying every board, and Monte Carlo with a standard error |
| 4 | `src/ev.*` | EV of call/bet/fold, pot odds, bluff break-even frequency |
| 4b | `src/ev.*` | Kelly criterion: bet fraction, Kelly bankroll `σ²/μ`, risk of ruin, stake sizing |
| 5 | `src/range.*` | Range parser, card removal (blockers), equity against ranges |
| – | `src/parallel.h` | Thread pool for Monte Carlo. Work is split into 64 fixed seeded chunks, so results are **identical for any thread count** |
| 6 | `src/kuhn.*` | Vanilla CFR on Kuhn poker (3 cards), checked against the exact solution: game value −1/18 |
| 7 | `src/solver.*` | River game tree (bet/raise sizes, all-in) solved with CFR+; reports exploitability |

`apps/main.cpp` is the demo and command-line tool; `tests/` has one test program per area.

## How it's tested

- **Evaluator:** every one of the 2,598,960 five-card and 133,784,560 seven-card hands, counted by category and matched to the published totals.
- **Equity:** exact and Monte Carlo agree within 4 standard errors; AA vs a random hand ≈ 85.2%; a range against itself = 50%.
- **Threads:** 1, 3 and 8 threads give bit-for-bit identical results; an error inside a worker thread reaches the caller.
- **Kelly:** closed-form values, the growth curve peaks at Kelly, and a simulation shows Kelly beating half and double Kelly.
- **Kuhn (Step 6):** game value −1/18, all 12 decisions match the known equilibrium (α family), and exploitability falls as iterations grow; best responses are found by trying all 64 pure strategies.
- **River solver (Step 7):** on a polarized river (nuts + air vs a bluff-catcher) it matches the game-theory answer: 37.5% bluffs, 50% calls, EV 64.29. It also checks exploitability below 0.05% of the pot, the two EVs adding up to the pot, and the shape of the game tree.

## Limits and next steps

- The solver handles one street (the river). The turn and flop need chance nodes for the cards still to come, plus hand-strength bucketing to keep the tree small.
- Equity is heads-up only.
