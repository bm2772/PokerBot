#pragma once
// ============================================================================
// Step 7: Game theory on the river — a CFR solver for real poker hands.
// ----------------------------------------------------------------------------
// Step 6 checked CFR on Kuhn poker, a 3-card toy game with a known answer.
// This step uses the same idea on a real river: 52 cards, ranges of hundreds
// of combos, and a menu of bet sizes.
//
// Until Step 6, every decision assumed we KNEW how the opponent plays
// ("villain folds 40%", "villain shoves TT+"). Game theory asks a different
// question: what strategy can't be exploited, even by an opponent who knows it?
//
// That's a Nash equilibrium: a pair of strategies where neither player can do
// better by changing only their own. In two-player zero-sum games like
// heads-up poker, playing your equilibrium strategy guarantees you at least
// the "value of the game", whatever the opponent does.
//
// The spot: the river (all 5 board cards known), two players with ranges,
// some chips in the pot and some behind. OOP ("out of position", player 0)
// acts first; IP ("in position", player 1) acts second.
//
// 1. The GAME TREE. Every possible betting sequence, from a menu of sizes:
//
//        OOP: check ──── IP: check ── showdown
//         │                └─ bet ─── OOP: fold / call / raise ...
//         └─ bet 50 ─── IP: fold / call / raise ...
//
// 2. CFR (Counterfactual Regret Minimization) finds the equilibrium by
//    self-play. Each iteration, for every hand at every decision:
//      * "regret" for an action = how much better that action would have
//        done than the current strategy did, added up over iterations;
//      * next strategy = play each action in proportion to its positive
//        regret ("regret matching").
//    The AVERAGE strategy over all iterations converges to an equilibrium.
//    We use CFR+ (regrets never go below zero; later iterations count more),
//    which converges much faster than plain CFR.
//
// 3. EXPLOITABILITY measures how close we are: how much a perfect
//    counter-strategy ("best response") would win against our strategy,
//    beyond the game's value. 0 = exact equilibrium.
//
// Chips: the pot is shared money (it doesn't belong to anyone yet). A
// player's result is (chips they win from the pot) - (chips they put in on
// this street), so the two players' results always add up to `pot`.
// ============================================================================

#include "cards.h"
#include "range.h"

#include <cstdint>
#include <string>
#include <vector>

struct RiverSpot {
    std::vector<Card> board;                    // exactly 5 cards
    Range  oop, ip;                             // player 0 (acts first), player 1
    double pot   = 100;                         // in the middle before the river action
    double stack = 100;                         // effective chips behind, per player
    std::vector<double> bet_sizes   = {0.5, 1.0};  // as fractions of the pot
    std::vector<double> raise_sizes = {1.0};       // fractions of the pot AFTER calling
    int    max_raises = 1;                      // raises allowed per hand (0 = none)
    bool   all_in = true;                       // also offer all-in wherever a bet/raise is
};

struct TreeNode {
    enum Kind { Action, Fold, Showdown };
    Kind   kind;
    int    player;                  // Action: who acts.  Fold: who folded.
    double put[2];                  // chips each player has put in on this street
    std::vector<std::string> actions;   // Action nodes: "check", "bet 50", "fold", ...
    std::vector<int>         children;  // node index reached by each action
};

class RiverSolver {
public:
    // Builds the game tree. Throws std::invalid_argument for a bad spot (board
    // not 5 distinct cards, a range with no possible combo, bad sizes, ...).
    explicit RiverSolver(const RiverSpot& spot);

    // Run more CFR+ iterations (call again to keep improving).
    void solve(int iterations);
    int  iterations_done() const { return iterations_; }

    // How exploitable the current average strategies are, in chips per hand
    // and as a percentage of the pot. Under ~0.5% of the pot is very close.
    double exploitability() const;
    double exploitability_pct() const { return 100.0 * exploitability() / spot_.pot; }

    // A player's average result (chips per hand, as described above) when
    // both players play their current average strategies.
    double ev(int player) const;

    // ---- Reading the result ---------------------------------------------------
    int root() const { return 0; }
    const TreeNode& node(int id) const { return nodes_[id]; }
    int node_count() const { return static_cast<int>(nodes_.size()); }

    // The live combos (not blocked by the board) of player 0 or 1, in a fixed
    // order. Strategies below are indexed the same way.
    const std::vector<Combo>& combos(int player) const { return combos_[player]; }

    // Average strategy at an Action node: result[a][i] = probability that the
    // acting player takes action a holding combo i.
    std::vector<std::vector<double>> strategy(int node) const;

    // The best 7-card score of a player's combo with the board (for grouping
    // hands by strength when printing).
    uint32_t strength(int player, int combo) const { return strength_[player][combo]; }

    const RiverSpot& spot() const { return spot_; }

private:
    struct NodeData {               // per Action node, for the acting player
        std::vector<double> regret;     // [action * n + combo]
        std::vector<double> avg;        // strategy sums, same layout
    };

    int  build(double put0, double put1, int player, int raises);
    std::vector<double> current_strategy(int node) const;    // from regrets
    std::vector<double> average_strategy(int node) const;    // from strategy sums

    std::vector<double> cfr(int node, int p, const std::vector<double>& reach_p,
                            const std::vector<double>& reach_o);
    // mode 0: both play the average strategy.  mode 1: p best-responds.
    std::vector<double> walk(int node, int p, const std::vector<double>& reach_o, int mode) const;
    std::vector<double> terminal(int node, int p, const std::vector<double>& reach_o) const;
    std::vector<double> unblocked(int p, const std::vector<double>& reach_o) const;
    double total_value(int p, int mode) const;

    RiverSpot spot_;
    std::vector<TreeNode> nodes_;
    std::vector<NodeData> data_;
    std::vector<Combo>    combos_[2];
    std::vector<double>   weight_[2];      // range weights
    std::vector<uint32_t> strength_[2];
    std::vector<int>      order_[2];       // combo indices sorted by strength, weakest first
    std::vector<int>      same_[2];        // same_[p][i] = index of the identical combo in the
                                           // other player's list, or -1
    double pairs_weight_ = 0;              // total weight of all non-clashing hand pairs
    int    iterations_   = 0;
};
