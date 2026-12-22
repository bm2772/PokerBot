// ============================================================================
// test_kuhn.cpp — CFR must find Kuhn poker's known equilibrium (Step 6).
// ============================================================================
#include "kuhn.h"

#include <cmath>
#include <cstdio>

static int failures = 0;

static void check(bool ok, const char* what) {
    std::printf("  [%s] %s\n", ok ? " OK " : "FAIL", what);
    if (!ok) ++failures;
}

static void test_known_values() {
    std::printf("Exact evaluation (no training):\n");
    KuhnPolicy always_check, always_bet;
    for (const std::string& s : KuhnSolver::info_sets()) {
        always_check[s] = 0;
        always_bet[s] = 1;
    }
    // Both always check/fold: every hand is "pp", the higher card wins 1.
    // Player 1 has the higher card in 3 of 6 deals -> EV 0.
    check(KuhnSolver::expected_value(always_check, always_check) == 0, "both always check: EV 0");
    // Both always bet/call: every hand is "bb" for 2 chips each way -> EV 0.
    check(KuhnSolver::expected_value(always_bet, always_bet) == 0, "both always bet: EV 0");
    // Player 1 always bets, player 2 always folds: player 1 wins 1 every hand.
    check(KuhnSolver::expected_value(always_bet, always_check) == 1, "bet into a player who always folds: +1");
}

static void test_equilibrium() {
    std::printf("\nCFR after 50,000 iterations:\n");
    KuhnSolver s;
    s.train(50000);
    char line[160];

    double v = s.game_value();
    std::snprintf(line, sizeof line, "game value %.5f (theory -1/18 = %.5f)", v, -1.0 / 18);
    check(std::fabs(v + 1.0 / 18) < 1e-3, line);

    double e = s.exploitability();
    std::snprintf(line, sizeof line, "exploitability %.6f chips/hand (theory 0)", e);
    check(e >= -1e-12 && e < 2e-3, line);

    const double alpha = s.bet_probability("J");
    std::snprintf(line, sizeof line, "player 1 bluffs the Jack alpha = %.3f, inside [0, 1/3]", alpha);
    check(alpha >= -1e-9 && alpha <= 1.0 / 3 + 0.01, line);

    struct Expect { const char* info; double theory; const char* meaning; };
    const Expect cases[] = {
        {"Q",   0.0,             "player 1 never bets the Queen"},
        {"K",   3 * alpha,       "player 1 bets the King 3 x alpha"},
        {"Jpb", 0.0,             "player 1 folds the Jack to a bet"},
        {"Qpb", alpha + 1.0 / 3, "player 1 calls with the Queen alpha + 1/3"},
        {"Kpb", 1.0,             "player 1 always calls with the King"},
        {"Jp",  1.0 / 3,         "player 2 bluffs the Jack 1/3 after a check"},
        {"Qp",  0.0,             "player 2 checks the Queen behind"},
        {"Kp",  1.0,             "player 2 always bets the King after a check"},
        {"Jb",  0.0,             "player 2 folds the Jack to a bet"},
        {"Qb",  1.0 / 3,         "player 2 calls with the Queen 1/3"},
        {"Kb",  1.0,             "player 2 always calls with the King"},
    };
    for (const Expect& c : cases) {
        double got = s.bet_probability(c.info);
        std::snprintf(line, sizeof line, "%-4s %.3f (theory %.3f): %s", c.info, got, c.theory, c.meaning);
        check(std::fabs(got - c.theory) < 0.02, line);
    }
}

static void test_convergence() {
    std::printf("\nMore iterations -> less exploitable:\n");
    KuhnSolver s;
    double prev = 1e9;
    bool shrinking = true;
    for (int target : {100, 1000, 10000, 100000}) {
        s.train(target - s.iterations_done());
        double e = s.exploitability();
        std::printf("    %6d iterations: exploitability %.6f\n", target, e);
        shrinking = shrinking && e < prev;
        prev = e;
    }
    check(shrinking, "exploitability falls every time iterations go up 10x");
}

int main() {
    test_known_values();
    test_equilibrium();
    test_convergence();
    std::printf("\n%s (%d failure%s)\n", failures == 0 ? "ALL PASSED" : "FAILED",
                failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
