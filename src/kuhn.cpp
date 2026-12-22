// ============================================================================
// kuhn.cpp — vanilla CFR for Kuhn poker, plus exact evaluation.
// ============================================================================
#include "kuhn.h"

#include <algorithm>
#include <stdexcept>

namespace {

const char CARD_NAME[3] = {'J', 'Q', 'K'};   // card 0 < 1 < 2

// If `history` ends the hand, set `payoff` to player 1's chips won and return
// true. The pot always holds both antes (1 each), plus 1 more from each
// player who bet or called.
bool terminal(const int cards[2], const std::string& h, double& payoff) {
    const double showdown = cards[0] > cards[1] ? 1 : -1;   // +1 if player 1 has the better card
    if (h == "pp")  { payoff = showdown;     return true; }  // check, check: win the antes
    if (h == "bp")  { payoff = +1;           return true; }  // player 2 folds to a bet
    if (h == "bb")  { payoff = 2 * showdown; return true; }  // bet, call
    if (h == "pbp") { payoff = -1;           return true; }  // player 1 folds to a bet
    if (h == "pbb") { payoff = 2 * showdown; return true; }  // check, bet, call
    return false;
}

// The 6 deals: (player 1's card, player 2's card), each with probability 1/6.
const int DEALS[6][2] = {{0, 1}, {0, 2}, {1, 0}, {1, 2}, {2, 0}, {2, 1}};

// Player 1's expected payoff from `history` on, with both players following
// their policies (probability of 'b' at each information set).
double policy_value(const int cards[2], const std::string& h,
                    const KuhnPolicy& p1, const KuhnPolicy& p2) {
    double payoff;
    if (terminal(cards, h, payoff)) return payoff;
    const int player = static_cast<int>(h.size()) % 2;   // moves alternate, player 1 first
    const KuhnPolicy& policy = player == 0 ? p1 : p2;
    const std::string info = CARD_NAME[cards[player]] + h;
    auto it = policy.find(info);
    const double bet = it == policy.end() ? 0.5 : it->second;   // missing -> 50/50
    return (1 - bet) * policy_value(cards, h + "p", p1, p2) +
           bet       * policy_value(cards, h + "b", p1, p2);
}

// All 64 pure strategies for one player: bit k of `mask` = bet at info set k.
KuhnPolicy pure_policy(int player, int mask) {
    const std::vector<std::string>& all = KuhnSolver::info_sets();
    KuhnPolicy out;
    for (int k = 0; k < 6; ++k) out[all[player * 6 + k]] = (mask >> k) & 1;
    return out;
}

} // namespace

const std::vector<std::string>& KuhnSolver::info_sets() {
    // Player 1 acts at "" (first move) and "pb" (checked, then faced a bet).
    // Player 2 acts at "p" (after a check) and "b" (facing a bet).
    static const std::vector<std::string> sets = {
        "J", "Q", "K", "Jpb", "Qpb", "Kpb",    // player 1
        "Jp", "Qp", "Kp", "Jb", "Qb", "Kb",    // player 2
    };
    return sets;
}

KuhnSolver::KuhnSolver() {
    for (const std::string& s : info_sets()) nodes_[s] = Node{};
}

// Returns player 1's expected payoff from `history` on, under the CURRENT
// strategy, and updates regrets and strategy sums on the way back up.
// reach1 / reach2 = probability that each player's own choices led here.
double KuhnSolver::cfr(const int cards[2], const std::string& h, double reach1, double reach2) {
    double payoff;
    if (terminal(cards, h, payoff)) return payoff;

    const int player = static_cast<int>(h.size()) % 2;
    Node& node = nodes_.at(CARD_NAME[cards[player]] + h);

    // Regret matching: actions in proportion to positive regret (50/50 if none).
    double positive[2] = {std::max(node.regret[0], 0.0), std::max(node.regret[1], 0.0)};
    double total = positive[0] + positive[1];
    double strategy[2] = {total > 0 ? positive[0] / total : 0.5,
                          total > 0 ? positive[1] / total : 0.5};

    // Value of each action, and of the mixed strategy.
    double value[2];
    const char move[2] = {'p', 'b'};
    for (int a = 0; a < 2; ++a) {
        value[a] = player == 0 ? cfr(cards, h + move[a], reach1 * strategy[a], reach2)
                               : cfr(cards, h + move[a], reach1, reach2 * strategy[a]);
    }
    const double node_value = strategy[0] * value[0] + strategy[1] * value[1];

    // Values are from player 1's point of view; player 2 wants them LOW, so
    // their regret is flipped. "Counterfactual": regret is weighted by how
    // likely the OPPONENT (and chance) are to bring us here, not by our own
    // choices; we pretend we tried to get here.
    const double own_reach   = player == 0 ? reach1 : reach2;
    const double other_reach = player == 0 ? reach2 : reach1;
    const double sign        = player == 0 ? 1.0 : -1.0;
    for (int a = 0; a < 2; ++a) {
        node.regret[a]       += other_reach * sign * (value[a] - node_value);
        node.strategy_sum[a] += own_reach * strategy[a];
    }
    return node_value;
}

void KuhnSolver::train(int iterations) {
    for (int it = 0; it < iterations; ++it) {
        // Chance: instead of dealing randomly, visit every deal (each 1/6).
        for (const auto& deal : DEALS) cfr(deal, "", 1.0 / 6, 1.0 / 6);
        ++iterations_;
    }
}

KuhnPolicy KuhnSolver::average_policy() const {
    KuhnPolicy out;
    for (const auto& [info, node] : nodes_) {   // C++17 "structured binding": unpack the pair
        double total = node.strategy_sum[0] + node.strategy_sum[1];
        out[info] = total > 0 ? node.strategy_sum[1] / total : 0.5;
    }
    return out;
}

double KuhnSolver::bet_probability(const std::string& info_set) const {
    if (!nodes_.count(info_set)) throw std::invalid_argument("no information set '" + info_set + "'");
    return average_policy().at(info_set);
}

double KuhnSolver::expected_value(const KuhnPolicy& p1, const KuhnPolicy& p2) {
    double total = 0;
    for (const auto& deal : DEALS) total += policy_value(deal, "", p1, p2);
    return total / 6;
}

double KuhnSolver::best_response_p1(const KuhnPolicy& p2) {
    double best = -1e9;
    for (int mask = 0; mask < 64; ++mask) best = std::max(best, expected_value(pure_policy(0, mask), p2));
    return best;
}

double KuhnSolver::best_response_p2(const KuhnPolicy& p1) {
    double best = 1e9;   // player 2 wants player 1's EV as LOW as possible
    for (int mask = 0; mask < 64; ++mask) best = std::min(best, expected_value(p1, pure_policy(1, mask)));
    return best;
}

double KuhnSolver::game_value() const {
    KuhnPolicy avg = average_policy();
    return expected_value(avg, avg);   // one map holds both players' info sets
}

double KuhnSolver::exploitability() const {
    KuhnPolicy avg = average_policy();
    // Player 1's best response gains (BR1 - value); player 2's gains
    // (value - BR2). Their sum, BR1 - BR2, doesn't need the value at all.
    return (best_response_p1(avg) - best_response_p2(avg)) / 2;
}
