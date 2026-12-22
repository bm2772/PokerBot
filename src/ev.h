#pragma once
// ============================================================================
// Step 4: Expected value (EV) — turning equity into decisions.
// ----------------------------------------------------------------------------
// EV = sum over outcomes of  P(outcome) * (chips won or lost in that outcome)
//
// Conventions used by every function here:
//   * All amounts are in chips (or big blinds; the units don't matter).
//   * `pot` = everything ALREADY in the middle, INCLUDING any bet you face.
//   * Chips already in the pot are no longer yours ("sunk"), so FOLDING IS
//     ALWAYS WORTH 0, and every other option is measured against that.
//   * No further betting: the hand goes straight to showdown. True for
//     all-ins and for calling a final river bet. When both players still have
//     choices to make, you need a game tree instead (Steps 6-7: kuhn.h, solver.h).
// ============================================================================

// EV of folding. Always zero by our convention; it exists so code reads as
// "compare ev_call(...) against ev_fold()".
double ev_fold();

// EV of calling `to_call` into `pot` with `equity` (0..1).
//   win  (prob equity):    you gain everything in the pot -> +pot
//   lose (prob 1-equity):  you lose your call             -> -to_call
//   EV = equity * pot - (1 - equity) * to_call
//      = equity * (pot + to_call) - to_call        (same thing, rearranged)
double ev_call(double equity, double pot, double to_call);

// "Pot odds": the minimum equity needed for a call to break even.
// Solve ev_call = 0 for equity:   to_call / (pot + to_call)
double required_equity(double pot, double to_call);

// EV of betting `bet` into `pot` when the opponent folds with probability
// `fold_prob`, and you have `equity_when_called` against the hands that call.
//   they fold:  you win the pot                   -> +pot
//   they call:  final pot is pot + 2*bet, you put in `bet`
//               -> equity_when_called * (pot + 2*bet) - bet
double ev_bet(double pot, double bet, double fold_prob, double equity_when_called);

// How often a pure bluff (0% equity) must make them fold to break even.
// Solve ev_bet(fold_prob, equity=0) = 0:   bet / (pot + bet)
double breakeven_fold_frequency(double pot, double bet);

// ============================================================================
// Step 4b: Kelly sizing — how much of your bankroll to risk.
// ----------------------------------------------------------------------------
// A +EV bet can still ruin you if it's too big compared with your bankroll.
// The Kelly criterion picks the stake that makes your bankroll grow fastest
// in the long run: it maximizes the expected LOG of your bankroll, which is
// the same as maximizing the typical (median) growth rate.
//   * Bet less than Kelly: slower growth, much smaller swings.
//   * Bet more than Kelly: slower growth AND bigger swings. Above 2x Kelly
//     your bankroll shrinks over time even though every bet is +EV.
// Many players use "half Kelly": 3/4 of the growth for far less variance.
// ============================================================================

// A simple bet: with probability p you win `b` per 1 staked, otherwise you
// lose the stake. Kelly fraction of bankroll to stake:
//   f* = p - (1 - p) / b
// e.g. 60% to win an even-money bet (b = 1) -> stake 20% of your bankroll.
// A result <= 0 means there's no edge: don't bet. (It's returned unclamped so
// you can see how big the edge is.)
double kelly_fraction(double p, double b);

// Expected growth per bet, E[log(bankroll after / before)], when staking
// fraction f. Kelly's f* is where this is largest.
double log_growth(double p, double b, double f);

// ---- Poker version ---------------------------------------------------------
// A poker session isn't one bet; it's many hands whose total result is
// roughly normal (bell-shaped) with a mean `win_rate` and a standard deviation
// `std_dev`, both in big blinds over the same number of hands (the usual
// units are bb/100: per 100 hands). For a bell-shaped result, Kelly says:
//
//   bankroll (in big blinds) = std_dev^2 / win_rate
//
// e.g. win 5 bb/100 with a std dev of 100 bb/100 -> 2000 bb = 20 buy-ins.

// Kelly bankroll in big blinds. Infinite if win_rate <= 0 (no stake is safe).
double kelly_bankroll(double win_rate, double std_dev);

// Probability of EVER going broke when starting with `bankroll` big blinds
// and playing forever:   exp(-2 * win_rate * bankroll / std_dev^2).
// At exactly the Kelly bankroll this is e^-2 = 13.5%; at half Kelly (twice
// the bankroll) e^-4 = 1.8%. Returns 1 if win_rate <= 0.
double risk_of_ruin(double win_rate, double std_dev, double bankroll);

// The bankroll (in big blinds) for a chosen risk of ruin, e.g. 0.01 = 1%:
//   -std_dev^2 * ln(risk) / (2 * win_rate).    Infinite if win_rate <= 0.
double bankroll_for_risk(double win_rate, double std_dev, double risk);

// Kelly SIZING: given a bankroll in money, the largest big blind you should
// play.  big blind = multiplier * bankroll * win_rate / std_dev^2.
// multiplier 1 = full Kelly, 0.5 = half Kelly. Returns 0 if win_rate <= 0.
double kelly_big_blind(double bankroll, double win_rate, double std_dev,
                       double multiplier = 1.0);
