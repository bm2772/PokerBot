// ============================================================================
// test_solver.cpp — check the river CFR solver (Step 7) against spots where
// game theory gives an exact answer by hand.
// ============================================================================
#include "cards.h"
#include "evaluator.h"
#include "range.h"
#include "solver.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <string>

static int failures = 0;

static void check(bool ok, const char* what) {
    std::printf("  [%s] %s\n", ok ? " OK " : "FAIL", what);
    if (!ok) ++failures;
}

// Weighted frequency of `action` at `node` over the acting player's combos
// whose two cards spell one of the classes in `filter` (e.g. "65s"), or over
// all combos if filter is empty.
static double freq(const RiverSolver& s, int node, const std::string& action, const char* filter = "") {
    const TreeNode& nd = s.node(node);
    int a = -1;
    for (size_t k = 0; k < nd.actions.size(); ++k) if (nd.actions[k] == action) a = static_cast<int>(k);
    if (a < 0) throw std::invalid_argument("no action '" + action + "'");
    Range wanted = Range::parse(*filter ? filter : "any");
    auto strat = s.strategy(node);
    double num = 0, den = 0;
    const auto& combos = s.combos(nd.player);
    for (size_t i = 0; i < combos.size(); ++i) {
        bool in = false;
        for (const Combo& w : wanted.combos()) in = in || (w.a.index == combos[i].a.index && w.b.index == combos[i].b.index);
        if (!in) continue;
        num += combos[i].weight * strat[a][i];
        den += combos[i].weight;
    }
    return num / den;
}

static int child(const RiverSolver& s, int node, const std::string& action) {
    const TreeNode& nd = s.node(node);
    for (size_t k = 0; k < nd.actions.size(); ++k) if (nd.actions[k] == action) return nd.children[k];
    throw std::invalid_argument("no action '" + action + "'");
}

// The classic "polarized vs bluff-catcher" river. OOP has the nuts (77, a set:
// 3 combos) or air (65s: 4 combos); IP has only AK (top pair: beats air, loses
// to the set). One bet size: pot. Theory says:
//   * OOP bets every set, and bluffs so that bluffs / bets = bet / (pot + 2 bet)
//     = 1/3  ->  1.5 bluff combos out of 4  ->  37.5% of the air.
//   * IP calls just often enough to make bluffing break even: pot / (pot + bet) = 50%.
//   * Game value for OOP: sets win 100 + 0.5 x 100 = 150, air wins 0 on
//     average. Pairs: 3 x 12 sets, 4 x 12 airs -> OOP EV = 150 x 3/7 = 64.29.
static void test_polarized() {
    std::printf("Polarized river (nuts + air vs a bluff-catcher, pot-sized bet):\n");
    RiverSpot spot;
    spot.board = parse_cards("Ks Qd 7h 4c 2s");
    spot.oop = Range::parse("77, 65s");
    spot.ip  = Range::parse("AK");
    spot.pot = 100;
    spot.stack = 100;
    spot.bet_sizes = {1.0};
    spot.max_raises = 0;

    RiverSolver s(spot);
    check(s.combos(0).size() == 7 && s.combos(1).size() == 12, "7 OOP combos (3 sets + 4 air), 12 IP combos");
    check(s.node(s.root()).actions.size() == 2, "OOP can check or bet 100 (= all-in, merged into one action)");

    auto t0 = std::chrono::steady_clock::now();
    s.solve(2000);
    double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();

    char line[160];
    const int root = s.root();
    const std::string bet = s.node(root).actions[1];
    double value = freq(s, root, bet, "77");
    double bluff = freq(s, root, bet, "65s");
    double call  = freq(s, child(s, root, bet), "call");
    std::snprintf(line, sizeof line, "OOP bets the set %.1f%% of the time (theory 100%%)", 100 * value);
    check(value > 0.99, line);
    std::snprintf(line, sizeof line, "OOP bluffs air %.1f%% of the time (theory 37.5%%)", 100 * bluff);
    check(std::fabs(bluff - 0.375) < 0.02, line);
    std::snprintf(line, sizeof line, "IP calls %.1f%% of the time (theory 50%%)", 100 * call);
    check(std::fabs(call - 0.5) < 0.02, line);
    std::snprintf(line, sizeof line, "OOP EV %.2f chips (theory 64.29)", s.ev(0));
    check(std::fabs(s.ev(0) - 150.0 * 3 / 7) < 0.5, line);
    check(std::fabs(s.ev(0) + s.ev(1) - spot.pot) < 1e-9, "the two players' EVs add up to the pot");
    std::snprintf(line, sizeof line, "exploitability %.4f%% of the pot after 2000 iterations (%.2f s)",
                  s.exploitability_pct(), secs);
    check(s.exploitability_pct() < 0.05, line);
}

// IP always holds the nuts: OOP must never put money in, and must fold to bets.
static void test_drawing_dead() {
    std::printf("\nOOP drawing dead:\n");
    RiverSpot spot;
    spot.board = parse_cards("Ks Qd 7h 4c 2s");
    spot.oop = Range::parse("AK, QQ, 65s");
    spot.ip  = Range::parse("KK");   // top set beats everything OOP has
    RiverSolver s(spot);
    s.solve(500);
    double check_freq = freq(s, s.root(), "check");
    char line[128];
    std::snprintf(line, sizeof line, "OOP checks %.1f%% (betting only loses more)", 100 * check_freq);
    check(check_freq > 0.98, line);
    int ip_after_check = child(s, s.root(), "check");
    const TreeNode& n = s.node(ip_after_check);
    int facing = child(s, ip_after_check, n.actions.back());   // IP's biggest bet
    double fold = freq(s, facing, "fold");
    std::snprintf(line, sizeof line, "facing IP's all-in, OOP folds %.1f%%", 100 * fold);
    check(fold > 0.98, line);
    std::snprintf(line, sizeof line, "OOP EV %.3f (can't win anything; theory 0)", s.ev(0));
    check(std::fabs(s.ev(0)) < 0.5, line);
    std::snprintf(line, sizeof line, "exploitability %.4f%% of the pot", s.exploitability_pct());
    check(s.exploitability_pct() < 0.05, line);
}

// The game tree for the default menu: sizes, raises and all-ins in the right places.
static void test_tree() {
    std::printf("\nGame tree:\n");
    RiverSpot spot;
    spot.board = parse_cards("Ks Qd 7h 4c 2s");
    spot.oop = Range::parse("AK");
    spot.ip  = Range::parse("QQ");
    spot.pot = 100;
    spot.stack = 300;
    RiverSolver s(spot);
    const TreeNode& root = s.node(s.root());
    std::string acts;
    for (const std::string& a : root.actions) acts += "[" + a + "] ";
    char line[160];
    std::snprintf(line, sizeof line, "root actions: %s", acts.c_str());
    check(root.actions.size() == 4 && root.actions[1] == "bet 50" && root.actions[3] == "all-in 300", line);
    int facing = child(s, s.root(), "bet 50");
    const TreeNode& f = s.node(facing);
    acts.clear();
    for (const std::string& a : f.actions) acts += "[" + a + "] ";
    std::snprintf(line, sizeof line, "IP facing 50: %s (raise = 50 + pot 200)", acts.c_str());
    check(f.actions.size() == 4 && f.actions[2] == "raise to 250", line);
    int after_raise = child(s, facing, "raise to 250");
    check(s.node(after_raise).actions.size() == 2, "after the one raise allowed: only fold or call");
}

static void test_bad_spots() {
    std::printf("\nBad spots are rejected:\n");
    auto throws = [](RiverSpot spot) {
        try { RiverSolver s(spot); } catch (const std::invalid_argument&) { return true; }
        return false;
    };
    RiverSpot ok;
    ok.board = parse_cards("Ks Qd 7h 4c 2s");
    ok.oop = Range::parse("AK");
    ok.ip  = Range::parse("QQ");

    RiverSpot four = ok;   four.board = parse_cards("Ks Qd 7h 4c");
    check(throws(four), "4-card board");
    RiverSpot dup = ok;    dup.board = parse_cards("Ks Ks 7h 4c 2s");
    check(throws(dup), "duplicate board card");
    RiverSpot blocked = ok; blocked.ip = Range::parse("KsQd");
    check(throws(blocked), "a range whose only combo is on the board");
    RiverSpot clash = ok;  clash.oop = Range::parse("AhAd"); clash.ip = Range::parse("AhAd");
    check(throws(clash), "every OOP hand shares a card with every IP hand");
    RiverSpot no_pot = ok; no_pot.pot = 0;
    check(throws(no_pot), "zero pot");
}

// Realistic ranges: the solver must converge, and more iterations must help.
static void test_wide() {
    std::printf("\nWide ranges:\n");
    RiverSpot spot;
    spot.board = parse_cards("Kh 9s 5d 2c Jh");
    spot.oop = Range::parse("22+, A2s+, K2s+, Q9s+, J9s+, T8s+, 97s+, 86s+, 75s+, 64s+, 54s, A9o+, KTo+, QTo+, JTo");
    spot.ip  = Range::parse("22+, A2s+, K5s+, Q8s+, J8s+, T8s+, 98s, 87s, 76s, 65s, A8o+, KTo+, QJo");
    spot.pot = 100;
    spot.stack = 200;
    RiverSolver s(spot);
    s.solve(100);
    double early = s.exploitability_pct();
    s.solve(900);
    double late = s.exploitability_pct();
    char line[160];
    std::snprintf(line, sizeof line, "%zu vs %zu combos: exploitability %.3f%% -> %.3f%% (100 -> 1000 iterations)",
                  s.combos(0).size(), s.combos(1).size(), early, late);
    check(late < early && late < 0.1, line);
    check(std::fabs(s.ev(0) + s.ev(1) - spot.pot) < 1e-6, "EVs still add up to the pot");
}

int main() {
    test_polarized();
    test_wide();
    test_drawing_dead();
    test_tree();
    test_bad_spots();
    std::printf("\n%s (%d failure%s)\n", failures == 0 ? "ALL PASSED" : "FAILED",
                failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
