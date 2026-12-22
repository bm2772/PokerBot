// ============================================================================
// solver.cpp — building the river game tree and solving it with CFR+.
// ============================================================================
#include "solver.h"
#include "evaluator.h"

#include <algorithm>
#include <cstdio>
#include <stdexcept>

namespace {

// "37.5" / "100": short chip amounts for action labels.
std::string chips(double x) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%g", x);
    return buf;
}

// Sort, then drop amounts that are (almost) the same as the previous one, so
// "bet pot" and "all-in" don't both appear when they're the same bet.
std::vector<double> unique_sorted(std::vector<double> v) {
    std::sort(v.begin(), v.end());
    std::vector<double> out;
    for (double x : v) {
        if (out.empty() || x - out.back() > 1e-9) out.push_back(x);
    }
    return out;
}

} // namespace

// ============================================================================
// Setup
// ============================================================================

RiverSolver::RiverSolver(const RiverSpot& spot) : spot_(spot) {
    if (spot_.board.size() != 5) throw std::invalid_argument("the river solver needs exactly 5 board cards");
    uint64_t seen = 0;
    for (const Card& c : spot_.board) {
        if (seen & (1ULL << c.index)) throw std::invalid_argument("card " + c.to_string() + " appears twice on the board");
        seen |= 1ULL << c.index;
    }
    if (spot_.pot <= 0)   throw std::invalid_argument("pot must be > 0");
    if (spot_.stack < 0)  throw std::invalid_argument("stack can't be negative");
    if (spot_.max_raises < 0) throw std::invalid_argument("max_raises can't be negative");
    for (double f : spot_.bet_sizes)   if (f <= 0) throw std::invalid_argument("bet sizes must be > 0");
    for (double f : spot_.raise_sizes) if (f <= 0) throw std::invalid_argument("raise sizes must be > 0");

    // Each player's possible hands, their weights, and their showdown strength.
    const Range* ranges[2] = {&spot_.oop, &spot_.ip};
    for (int p = 0; p < 2; ++p) {
        combos_[p] = ranges[p]->live_combos(spot_.board);
        if (combos_[p].empty()) {
            throw std::invalid_argument(std::string(p == 0 ? "OOP" : "IP") +
                                        " range has no combo possible on this board");
        }
        for (const Combo& c : combos_[p]) {
            Card seven[7] = {c.a, c.b, spot_.board[0], spot_.board[1], spot_.board[2],
                             spot_.board[3], spot_.board[4]};
            weight_[p].push_back(c.weight);
            strength_[p].push_back(evaluate(seven, 7));
        }
        // Combo indices ordered weakest -> strongest, for the showdown sweep.
        order_[p].resize(combos_[p].size());
        for (size_t i = 0; i < order_[p].size(); ++i) order_[p][i] = static_cast<int>(i);
        std::sort(order_[p].begin(), order_[p].end(),
                  [&](int x, int y) { return strength_[p][x] < strength_[p][y]; });
    }

    // same_[p][i]: where the exact same two cards sit in the other list (-1 if absent).
    for (int p = 0; p < 2; ++p) {
        std::vector<int> where(52 * 52, -1);
        for (size_t j = 0; j < combos_[1 - p].size(); ++j) {
            const Combo& c = combos_[1 - p][j];
            where[c.a.index * 52 + c.b.index] = static_cast<int>(j);
        }
        for (const Combo& c : combos_[p]) same_[p].push_back(where[c.a.index * 52 + c.b.index]);
    }

    // Total weight of all (OOP hand, IP hand) pairs that don't share a card:
    // the "number of deals" every average is divided by.
    std::vector<double> un = unblocked(0, weight_[1]);
    for (size_t i = 0; i < un.size(); ++i) pairs_weight_ += weight_[0][i] * un[i];
    if (pairs_weight_ <= 0) throw std::invalid_argument("every OOP hand shares a card with every IP hand");

    build(0, 0, 0, 0);

    // Regret and strategy-sum tables for every decision node.
    data_.resize(nodes_.size());
    for (size_t id = 0; id < nodes_.size(); ++id) {
        const TreeNode& nd = nodes_[id];
        if (nd.kind != TreeNode::Action) continue;
        size_t cells = nd.actions.size() * combos_[nd.player].size();
        data_[id].regret.assign(cells, 0.0);
        data_[id].avg.assign(cells, 0.0);
    }
}

// Recursively create the node where `player` must act, given what each player
// has put in so far on this street. Returns the new node's index.
int RiverSolver::build(double put0, double put1, int player, int raises) {
    const int id = static_cast<int>(nodes_.size());
    nodes_.push_back(TreeNode{TreeNode::Action, player, {put0, put1}, {}, {}});
    // NOTE: we only refer to nodes_[id] by index below. Building children
    // grows the vector, which can move it in memory, so a reference taken now
    // could dangle.

    const double put[2] = {put0, put1};
    const int    other  = 1 - player;
    const double facing = put[other] - put[player];

    auto terminal = [&](TreeNode::Kind kind, int who, double a, double b) {
        nodes_.push_back(TreeNode{kind, who, {a, b}, {}, {}});
        return static_cast<int>(nodes_.size()) - 1;
    };
    // Same puts as now, except `player` has put in `amount` in total.
    auto with = [&](double amount, double& p0, double& p1) {
        p0 = player == 0 ? amount : put0;
        p1 = player == 1 ? amount : put1;
    };

    std::vector<std::string> labels;
    std::vector<int>         kids;

    if (facing <= 0) {
        // ---- Nobody has bet: check, or bet one of the sizes ---------------
        labels.push_back("check");
        // OOP checking passes the turn to IP; IP checking back ends the hand.
        kids.push_back(player == 0 ? build(put0, put1, 1, raises)
                                   : terminal(TreeNode::Showdown, -1, put0, put1));

        const double behind = spot_.stack - put[player];
        if (behind > 0) {
            std::vector<double> sizes;
            for (double f : spot_.bet_sizes) sizes.push_back(std::min(f * (spot_.pot + put0 + put1), behind));
            if (spot_.all_in) sizes.push_back(behind);
            for (double bet : unique_sorted(sizes)) {
                double p0, p1;
                with(put[player] + bet, p0, p1);
                labels.push_back((bet >= behind ? "all-in " : "bet ") + chips(bet));
                kids.push_back(build(p0, p1, other, raises));
            }
        }
    } else {
        // ---- Facing a bet: fold, call, or raise ----------------------------
        labels.push_back("fold");
        kids.push_back(terminal(TreeNode::Fold, player, put0, put1));

        double p0, p1;
        with(put[other], p0, p1);
        labels.push_back("call");
        kids.push_back(terminal(TreeNode::Showdown, -1, p0, p1));

        if (raises < spot_.max_raises && put[other] < spot_.stack) {
            const double pot_after_call = spot_.pot + 2 * put[other];
            std::vector<double> targets;   // total chips put in after raising
            for (double f : spot_.raise_sizes)
                targets.push_back(std::min(put[other] + f * pot_after_call, spot_.stack));
            if (spot_.all_in) targets.push_back(spot_.stack);
            for (double to : unique_sorted(targets)) {
                with(to, p0, p1);
                labels.push_back((to >= spot_.stack ? "all-in " : "raise to ") + chips(to));
                kids.push_back(build(p0, p1, other, raises + 1));
            }
        }
    }

    nodes_[id].actions  = labels;
    nodes_[id].children = kids;
    return id;
}

// ============================================================================
// Payoffs at the end of the hand
// ============================================================================

// For each of p's combos: the total reach-weight of the opponent's combos
// that DON'T share a card with it. Done in O(n + m) instead of checking every
// pair: subtract the weight on each of our two cards, then add back the one
// combo that holds BOTH our cards (it was subtracted twice).
std::vector<double> RiverSolver::unblocked(int p, const std::vector<double>& reach_o) const {
    const int o = 1 - p;
    double total = 0, card[52] = {0};
    for (size_t j = 0; j < combos_[o].size(); ++j) {
        double r = reach_o[j];
        total += r;
        card[combos_[o][j].a.index] += r;
        card[combos_[o][j].b.index] += r;
    }
    std::vector<double> out(combos_[p].size());
    for (size_t i = 0; i < out.size(); ++i) {
        const Combo& c = combos_[p][i];
        out[i] = total - card[c.a.index] - card[c.b.index] + (same_[p][i] >= 0 ? reach_o[same_[p][i]] : 0);
    }
    return out;
}

// Values for player p at a Fold or Showdown node: for each of p's combos, the
// sum over the opponent's (unblocked) combos of reach x chips won.
std::vector<double> RiverSolver::terminal(int id, int p, const std::vector<double>& reach_o) const {
    const TreeNode& nd = nodes_[id];
    const int o = 1 - p;
    const size_t n = combos_[p].size();
    const std::vector<double> un = unblocked(p, reach_o);
    std::vector<double> v(n);

    if (nd.kind == TreeNode::Fold) {
        // The folder loses what they put in; the other player takes the pot
        // plus the folder's chips.
        double payoff = (nd.player == p) ? -nd.put[p] : spot_.pot + nd.put[o];
        for (size_t i = 0; i < n; ++i) v[i] = payoff * un[i];
        return v;
    }

    // Showdown. Both put in c; the winner gains pot + c, the loser loses c.
    // We need, for each of our combos, the opponent weight that is WEAKER and
    // STRONGER (unblocked). Walk both lists sorted by strength, keeping running
    // totals (overall and per card) of the opponent combos passed so far.
    const double c = nd.put[p];
    std::vector<double> win(n), lose(n);

    auto sweep = [&](bool ascending, std::vector<double>& out) {
        double total = 0, card[52] = {0};
        const std::vector<int>& mine   = order_[p];
        const std::vector<int>& theirs = order_[o];
        size_t k = 0;
        for (size_t step = 0; step < mine.size(); ++step) {
            int i = ascending ? mine[step] : mine[mine.size() - 1 - step];
            uint32_t s = strength_[p][i];
            while (k < theirs.size()) {
                int j = ascending ? theirs[k] : theirs[theirs.size() - 1 - k];
                bool passed = ascending ? strength_[o][j] < s : strength_[o][j] > s;
                if (!passed) break;
                double r = reach_o[j];
                total += r;
                card[combos_[o][j].a.index] += r;
                card[combos_[o][j].b.index] += r;
                ++k;
            }
            // The identical combo has the SAME strength, so it's never counted
            // here: subtracting both cards needs no add-back.
            const Combo& cb = combos_[p][i];
            out[i] = total - card[cb.a.index] - card[cb.b.index];
        }
    };
    sweep(true, win);     // opponent hands weaker than ours
    sweep(false, lose);   // opponent hands stronger than ours

    for (size_t i = 0; i < n; ++i) {
        double tie = un[i] - win[i] - lose[i];
        v[i] = (spot_.pot + c) * win[i] - c * lose[i] + 0.5 * spot_.pot * tie;
    }
    return v;
}

// ============================================================================
// Strategies
// ============================================================================

// Regret matching: play each action in proportion to its positive regret;
// if no action has positive regret, play them all equally.
std::vector<double> RiverSolver::current_strategy(int id) const {
    const TreeNode& nd = nodes_[id];
    const size_t A = nd.actions.size(), n = combos_[nd.player].size();
    const std::vector<double>& r = data_[id].regret;
    std::vector<double> s(A * n);
    for (size_t i = 0; i < n; ++i) {
        double sum = 0;
        for (size_t a = 0; a < A; ++a) sum += std::max(r[a * n + i], 0.0);
        for (size_t a = 0; a < A; ++a)
            s[a * n + i] = sum > 0 ? std::max(r[a * n + i], 0.0) / sum : 1.0 / A;
    }
    return s;
}

std::vector<double> RiverSolver::average_strategy(int id) const {
    const TreeNode& nd = nodes_[id];
    const size_t A = nd.actions.size(), n = combos_[nd.player].size();
    const std::vector<double>& m = data_[id].avg;
    std::vector<double> s(A * n);
    for (size_t i = 0; i < n; ++i) {
        double sum = 0;
        for (size_t a = 0; a < A; ++a) sum += m[a * n + i];
        for (size_t a = 0; a < A; ++a) s[a * n + i] = sum > 0 ? m[a * n + i] / sum : 1.0 / A;
    }
    return s;
}

std::vector<std::vector<double>> RiverSolver::strategy(int id) const {
    if (id < 0 || id >= node_count() || nodes_[id].kind != TreeNode::Action)
        throw std::invalid_argument("strategy(): not a decision node");
    const size_t A = nodes_[id].actions.size(), n = combos_[nodes_[id].player].size();
    std::vector<double> flat = average_strategy(id);
    std::vector<std::vector<double>> out(A, std::vector<double>(n));
    for (size_t a = 0; a < A; ++a)
        for (size_t i = 0; i < n; ++i) out[a][i] = flat[a * n + i];
    return out;
}

// ============================================================================
// CFR+
// ============================================================================

// One traversal for player p. reach_p[i] = how likely p reaches this node
// holding combo i (range weight x p's own action probabilities); reach_o is
// the same for the opponent. Returns p's counterfactual value for each combo:
// the chips it wins here, weighted by how often the opponent gets here with
// each hand.
std::vector<double> RiverSolver::cfr(int id, int p, const std::vector<double>& reach_p,
                                     const std::vector<double>& reach_o) {
    const TreeNode& nd = nodes_[id];
    if (nd.kind != TreeNode::Action) return terminal(id, p, reach_o);

    const size_t A = nd.actions.size();
    const std::vector<double> sigma = current_strategy(id);

    if (nd.player == p) {
        const size_t n = combos_[p].size();
        std::vector<std::vector<double>> values(A);
        std::vector<double> node_value(n, 0.0);
        for (size_t a = 0; a < A; ++a) {
            std::vector<double> reach(n);
            for (size_t i = 0; i < n; ++i) reach[i] = reach_p[i] * sigma[a * n + i];
            values[a] = cfr(nd.children[a], p, reach, reach_o);
            for (size_t i = 0; i < n; ++i) node_value[i] += sigma[a * n + i] * values[a][i];
        }
        // Update regrets (CFR+: never below 0) and the running average.
        // Iteration t's strategy is weighted by t, so early guesses fade out.
        NodeData& d = data_[id];
        const double t = iterations_ + 1;
        for (size_t a = 0; a < A; ++a) {
            for (size_t i = 0; i < n; ++i) {
                double& r = d.regret[a * n + i];
                r = std::max(r + values[a][i] - node_value[i], 0.0);
                d.avg[a * n + i] += t * reach_p[i] * sigma[a * n + i];
            }
        }
        return node_value;
    }

    // Opponent acts: our value is the sum over their actions, each reached by
    // the opponent hands that take it.
    const size_t m = combos_[1 - p].size();
    std::vector<double> node_value(combos_[p].size(), 0.0);
    for (size_t a = 0; a < A; ++a) {
        std::vector<double> reach(m);
        for (size_t j = 0; j < m; ++j) reach[j] = reach_o[j] * sigma[a * m + j];
        // Even if the opponent never takes this action, we still go down it:
        // our own average strategy below must keep updating. Skipping it
        // would freeze our early (bad) guesses there, and a best response
        // would find and punish them.
        std::vector<double> v = cfr(nd.children[a], p, reach_p, reach);
        for (size_t i = 0; i < v.size(); ++i) node_value[i] += v[i];
    }
    return node_value;
}

void RiverSolver::solve(int iterations) {
    for (int it = 0; it < iterations; ++it) {
        // "Alternating updates": OOP learns, then IP learns against OOP's new
        // strategy. Converges faster than updating both at once.
        cfr(root(), 0, weight_[0], weight_[1]);
        cfr(root(), 1, weight_[1], weight_[0]);
        ++iterations_;
    }
}

// ============================================================================
// Evaluating the result
// ============================================================================

// Like cfr(), but changes nothing. The opponent plays their average strategy;
// player p plays theirs too (mode 0) or picks the best action for every hand
// (mode 1 = best response: the most p could win knowing the opponent's strategy).
std::vector<double> RiverSolver::walk(int id, int p, const std::vector<double>& reach_o, int mode) const {
    const TreeNode& nd = nodes_[id];
    if (nd.kind != TreeNode::Action) return terminal(id, p, reach_o);

    const size_t A = nd.actions.size();
    const std::vector<double> sigma = average_strategy(id);

    if (nd.player == p) {
        const size_t n = combos_[p].size();
        std::vector<double> out(n, mode == 1 ? -1e300 : 0.0);
        for (size_t a = 0; a < A; ++a) {
            std::vector<double> v = walk(nd.children[a], p, reach_o, mode);
            for (size_t i = 0; i < n; ++i) {
                if (mode == 1) out[i] = std::max(out[i], v[i]);
                else           out[i] += sigma[a * n + i] * v[i];
            }
        }
        return out;
    }

    const size_t m = combos_[1 - p].size();
    std::vector<double> out(combos_[p].size(), 0.0);
    for (size_t a = 0; a < A; ++a) {
        std::vector<double> reach(m);
        for (size_t j = 0; j < m; ++j) reach[j] = reach_o[j] * sigma[a * m + j];
        std::vector<double> v = walk(nd.children[a], p, reach, mode);
        for (size_t i = 0; i < v.size(); ++i) out[i] += v[i];
    }
    return out;
}

// Average chips per deal for player p: weight each of p's hands by its range
// weight, and divide by the total weight of all possible deals.
double RiverSolver::total_value(int p, int mode) const {
    std::vector<double> v = walk(root(), p, weight_[1 - p], mode);
    double sum = 0;
    for (size_t i = 0; i < v.size(); ++i) sum += weight_[p][i] * v[i];
    return sum / pairs_weight_;
}

double RiverSolver::ev(int player) const {
    return total_value(player, 0);
}

double RiverSolver::exploitability() const {
    // The two best responses together win at least `pot` (the game value V
    // for OOP plus pot - V for IP); anything beyond that is how much our
    // strategies give away. Averaged over the two players.
    return (total_value(0, 1) + total_value(1, 1) - spot_.pot) / 2.0;
}
