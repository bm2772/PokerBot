// ============================================================================
// test_ev.cpp — check the EV formulas (Step 4) and Kelly sizing (Step 4b).
// ============================================================================
#include "ev.h"

#include <algorithm>   // std::nth_element
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

static int failures = 0;

static void check(bool ok, const char* what) {
    std::printf("  [%s] %s\n", ok ? " OK " : "FAIL", what);
    if (!ok) ++failures;
}

static bool near(double a, double b, double tol = 1e-9) { return std::fabs(a - b) <= tol; }

static void test_ev() {
    std::printf("EV formulas:\n");
    check(ev_fold() == 0, "folding is worth 0");
    check(near(required_equity(100, 50), 1.0 / 3), "calling 50 into 100 needs 33.3% equity");
    check(near(ev_call(1.0 / 3, 100, 50), 0), "...and at exactly that equity EV(call) = 0");
    check(near(ev_call(0.5, 100, 50), 25), "50% equity: 0.5 x 150 - 50 = +25");
    double be = breakeven_fold_frequency(100, 75);
    check(near(be, 75.0 / 175), "bluffing 75 into 100 must work 42.9% of the time");
    check(near(ev_bet(100, 75, be, 0.0), 0), "...and at exactly that fold rate EV(bluff) = 0");
    check(near(ev_bet(100, 100, 0.0, 0.5), 50),
          "never folds, 50% equity: 0.5 x 300 - 100 = +50");
}

static void test_kelly() {
    std::printf("\nKelly sizing:\n");
    check(near(kelly_fraction(0.6, 1), 0.2), "60% even-money bet: stake 20%");
    check(near(kelly_fraction(0.5, 1), 0), "coin flip at even money: no edge, stake 0");
    check(kelly_fraction(0.4, 1) < 0, "40% at even money: negative = don't bet");
    check(near(kelly_fraction(0.25, 4), 0.0625), "25% to win 4:1: stake 6.25%");

    // Kelly really is the peak of the growth curve.
    double f = kelly_fraction(0.6, 1);
    check(log_growth(0.6, 1, f) > log_growth(0.6, 1, f - 0.05) &&
          log_growth(0.6, 1, f) > log_growth(0.6, 1, f + 0.05),
          "growth at Kelly beats growth slightly below and slightly above it");
    check(log_growth(0.6, 1, 2.05 * f) < 0, "betting over 2x Kelly shrinks the bankroll despite the edge");

    // Simulation: 1000 people each make 2000 bets. Kelly's median ends richest.
    std::mt19937_64 rng(42);
    std::bernoulli_distribution win(0.6);
    double median_log[3];
    double fractions[3] = {0.5 * f, f, 2.0 * f};
    for (int k = 0; k < 3; ++k) {
        std::vector<double> ends;
        for (int person = 0; person < 1000; ++person) {
            double log_bankroll = 0;
            for (int bet = 0; bet < 2000; ++bet)
                log_bankroll += std::log(win(rng) ? 1 + fractions[k] : 1 - fractions[k]);
            ends.push_back(log_bankroll);
        }
        std::nth_element(ends.begin(), ends.begin() + 500, ends.end());
        median_log[k] = ends[500];
    }
    check(median_log[1] > median_log[0] && median_log[1] > median_log[2],
          "simulated: Kelly beats half Kelly and double Kelly over 2000 bets");

    std::printf("\nPoker bankroll (5 bb/100 win rate, 100 bb/100 std dev):\n");
    check(near(kelly_bankroll(5, 100), 2000), "Kelly bankroll = 100^2 / 5 = 2000 bb");
    check(near(risk_of_ruin(5, 100, 2000), std::exp(-2.0)), "risk of ruin at Kelly = e^-2 = 13.5%");
    check(near(risk_of_ruin(5, 100, 4000), std::exp(-4.0)), "...and at half Kelly (2x bankroll) = 1.8%");
    check(near(bankroll_for_risk(5, 100, std::exp(-2.0)), 2000, 1e-6),
          "bankroll_for_risk is the inverse of risk_of_ruin");
    check(near(kelly_big_blind(10000, 5, 100), 5), "$10,000 bankroll -> play at most a $5 big blind");
    check(near(kelly_big_blind(10000, 5, 100, 0.5), 2.5), "...or $2.50 at half Kelly");
    check(std::isinf(kelly_bankroll(-1, 100)) && risk_of_ruin(0, 100, 1e9) == 1 &&
          kelly_big_blind(10000, -2, 100) == 0,
          "a losing player has no safe bankroll and no safe stake");
}

int main() {
    test_ev();
    test_kelly();
    std::printf("\n%s (%d failure%s)\n", failures == 0 ? "ALL PASSED" : "FAILED",
                failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
