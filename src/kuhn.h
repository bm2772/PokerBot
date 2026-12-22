#pragma once
// ============================================================================
// Step 6: CFR on Kuhn poker — game theory on a game small enough to check.
// ----------------------------------------------------------------------------
// Kuhn poker (Harold Kuhn, 1950) is the smallest interesting poker game:
//   * a deck of 3 cards: Jack < Queen < King;
//   * two players each ante 1 chip and get one card; the third is unseen;
//   * player 1 checks or bets 1. Player 2 then checks/bets (after a check)
//     or folds/calls (after a bet). If player 1 checked and player 2 bet,
//     player 1 gets a last chance to fold or call;
//   * at showdown the higher card wins the pot.
//
// It has only 12 decision points ("information sets": what a player knows =
// their own card + the betting so far), so its exact equilibrium is known:
//   * Player 1 bets the Jack with some probability alpha in [0, 1/3] (a
//     bluff), never bets the Queen, and bets the King with 3 x alpha.
//     After checking and facing a bet, player 1 calls with the Queen
//     alpha + 1/3 of the time.
//   * Player 2 bets the Jack after a check 1/3 of the time, calls a bet with
//     the Queen 1/3 of the time, and always bets/calls with the King.
//   * Player 1's expected result is -1/18 chips per hand: going first is a
//     disadvantage.
// If our CFR finds exactly this, we can trust it on bigger games (Step 7).
//
// CFR (Counterfactual Regret Minimization), in one paragraph: play the game
// against yourself over and over. At each information set, keep a running
// total of "regret" for every action: how much better that action would
// have done than what you actually played. Next time, play each action in
// proportion to its positive regret. The AVERAGE of all the strategies you
// played converges to a Nash equilibrium.
//
// Notation: a history is a string of moves, 'p' = pass (check or fold) and
// 'b' = bet (bet or call). E.g. "pb" = player 1 checked, player 2 bet.
// An information set is the card ('J', 'Q', 'K') + history, e.g. "Qpb".
// ============================================================================

#include <map>
#include <string>
#include <vector>

// A strategy for Kuhn poker: for each information set, the probability of
// 'b' (bet or call). The probability of 'p' is 1 minus that.
using KuhnPolicy = std::map<std::string, double>;

class KuhnSolver {
public:
    KuhnSolver();

    // Run more CFR iterations. Each iteration visits all 6 possible deals.
    void train(int iterations);
    int  iterations_done() const { return iterations_; }

    // The average strategy so far (this is what converges to equilibrium).
    KuhnPolicy average_policy() const;
    double bet_probability(const std::string& info_set) const;

    // Player 1's expected chips per hand when both play the average strategy.
    double game_value() const;

    // How much a perfect counter-strategy gains, averaged over the two
    // players. 0 = exact equilibrium.
    double exploitability() const;

    // The 12 information sets, player 1's first ("J", "Jpb", ...).
    static const std::vector<std::string>& info_sets();

    // Player 1's expected chips per hand for ANY pair of strategies.
    static double expected_value(const KuhnPolicy& p1, const KuhnPolicy& p2);

    // Best response: the most each player can get against a fixed opponent,
    // found by trying all 2^6 = 64 pure strategies (each info set: always
    // 'p' or always 'b'). Returns player 1's EV in both cases.
    static double best_response_p1(const KuhnPolicy& p2);   // max over player 1
    static double best_response_p2(const KuhnPolicy& p1);   // min over player 2

private:
    struct Node {
        double regret[2]       = {0, 0};   // cumulative regret for 'p', 'b'
        double strategy_sum[2] = {0, 0};   // reach-weighted sum of strategies
    };

    double cfr(const int cards[2], const std::string& history, double reach1, double reach2);

    std::map<std::string, Node> nodes_;
    int iterations_ = 0;
};
