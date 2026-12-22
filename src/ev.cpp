// ============================================================================
// ev.cpp — each function is the formula documented in ev.h, nothing more.
// Keeping them this small makes each one easy to check by hand.
// ============================================================================
#include "ev.h"

#include <cmath>       // std::log, std::exp
#include <limits>      // infinity
#include <stdexcept>

double ev_fold() {
    return 0.0;
}

double ev_call(double equity, double pot, double to_call) {
    return equity * (pot + to_call) - to_call;
}

double required_equity(double pot, double to_call) {
    return to_call / (pot + to_call);
}

double ev_bet(double pot, double bet, double fold_prob, double equity_when_called) {
    double ev_if_fold   = pot;
    double ev_if_called = equity_when_called * (pot + 2.0 * bet) - bet;
    return fold_prob * ev_if_fold + (1.0 - fold_prob) * ev_if_called;
}

double breakeven_fold_frequency(double pot, double bet) {
    return bet / (pot + bet);
}

// ---- Kelly ------------------------------------------------------------------

double kelly_fraction(double p, double b) {
    if (b <= 0) throw std::invalid_argument("kelly_fraction: payout b must be > 0");
    return p - (1.0 - p) / b;
}

double log_growth(double p, double b, double f) {
    // Win: bankroll x (1 + f*b).  Lose: bankroll x (1 - f).
    return p * std::log(1.0 + f * b) + (1.0 - p) * std::log(1.0 - f);
}

static void check_std_dev(double std_dev) {
    if (std_dev <= 0) throw std::invalid_argument("std_dev must be > 0");
}

double kelly_bankroll(double win_rate, double std_dev) {
    check_std_dev(std_dev);
    if (win_rate <= 0) return std::numeric_limits<double>::infinity();
    return std_dev * std_dev / win_rate;
}

double risk_of_ruin(double win_rate, double std_dev, double bankroll) {
    check_std_dev(std_dev);
    if (win_rate <= 0) return 1.0;
    if (bankroll <= 0) return 1.0;
    return std::exp(-2.0 * win_rate * bankroll / (std_dev * std_dev));
}

double bankroll_for_risk(double win_rate, double std_dev, double risk) {
    check_std_dev(std_dev);
    if (risk <= 0 || risk >= 1) throw std::invalid_argument("risk must be in (0, 1)");
    if (win_rate <= 0) return std::numeric_limits<double>::infinity();
    return -std_dev * std_dev * std::log(risk) / (2.0 * win_rate);
}

double kelly_big_blind(double bankroll, double win_rate, double std_dev, double multiplier) {
    check_std_dev(std_dev);
    if (win_rate <= 0 || bankroll <= 0) return 0.0;
    return multiplier * bankroll * win_rate / (std_dev * std_dev);
}
