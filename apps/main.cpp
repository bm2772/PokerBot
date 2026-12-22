// ============================================================================
// main.cpp — demo of Steps 2-7, plus a small command-line tool.
//
//   ./poker                                  run the guided demo
//   ./poker equity <hero> <villain> [board]  equity for your own spot
//        e.g. ./poker equity AhKh QsQd 7h2h9c
//             ./poker equity AhQc "TT+, AK"          (hand vs range)
//             ./poker equity "22+" "TT+, AK" Kh7d2c   (range vs range)
//   ./poker river <board> <oop range> <ip range> [pot] [stack] [iterations]
//        solve a river spot with CFR (Step 7)
//        e.g. ./poker river "Kh 9s 5d 2c Jh" "22+, AJ+, KQ" "TT+, AK, KJs" 100 200
//   ./poker kelly <win rate bb/100> <std dev bb/100> [bankroll]
//        Kelly bankroll and stake sizing (Step 4b), e.g. ./poker kelly 5 100 10000
//
// `argc` = how many words were typed (including the program name), and
// `argv` = the words themselves. Same as in C.
// ============================================================================
#include "cards.h"
#include "equity.h"
#include "evaluator.h"
#include "kuhn.h"
#include "ev.h"
#include "range.h"
#include "parallel.h"   // resolve_threads
#include "solver.h"

#include <algorithm>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

static void print_equity(const char* label, const EquityResult& r) {
    std::printf("  %-10s equity %6.2f%%   (win %6.2f%%  tie %5.2f%%  lose %6.2f%%)\n",
                label, 100 * r.equity(), 100 * r.win, 100 * r.tie, 100 * r.lose);
}

// ---------------------------------------------------------------------------
static void demo_evaluator() {
    std::printf("=== Step 2: Hand evaluator =====================================\n");
    std::vector<Card> hero    = parse_cards("AhKh");
    std::vector<Card> villain = parse_cards("QsQd");
    std::vector<Card> board   = parse_cards("7h 2h 9c Kd Th");

    // Combine hole cards + board into one 7-card hand for each player.
    // `insert` appends a range of elements to the end of a vector.
    std::vector<Card> h = hero;    h.insert(h.end(), board.begin(), board.end());
    std::vector<Card> v = villain; v.insert(v.end(), board.begin(), board.end());

    HandScore hs = evaluate(h.data(), 7);
    HandScore vs = evaluate(v.data(), 7);

    std::printf("  Board:   %s\n", cards_to_string(board).c_str());
    std::printf("  Hero     %s -> %-28s (score 0x%06X)\n",
                cards_to_string(hero).c_str(), describe(hs).c_str(), hs);
    std::printf("  Villain  %s -> %-28s (score 0x%06X)\n",
                cards_to_string(villain).c_str(), describe(vs).c_str(), vs);
    std::printf("  Winner: %s\n\n", hs > vs ? "Hero" : hs < vs ? "Villain" : "Split pot");
    // Printing the score in hex (0x...) shows the packed "digits" directly:
    // first hex digit = category, then one hex digit per tie-break rank.
}

// ---------------------------------------------------------------------------
static void demo_equity() {
    std::printf("=== Step 3: Equity ==============================================\n");
    std::vector<Card> aces  = parse_cards("AhAs");
    std::vector<Card> kings = parse_cards("KdKc");
    std::vector<Card> no_board;

    auto t0 = std::chrono::steady_clock::now();
    EquityResult exact = equity_exact(aces, kings, no_board);
    double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();

    std::printf("  AhAs vs KdKc, preflop, EXACT over all %lld boards (%.2f s):\n",
                exact.trials, secs);
    print_equity("AhAs", exact);

    std::printf("\n  Monte Carlo: how fast does a random sample approach the truth?\n");
    std::printf("  %10s  %9s  %9s  %14s\n", "trials", "estimate", "error", "predicted 1 SE");
    for (long long n : {100LL, 1000LL, 10000LL, 100000LL, 1000000LL}) {
        EquityResult mc = equity_monte_carlo(aces, kings, no_board, n);
        std::printf("  %10lld  %8.2f%%  %8.2f%%  %13.2f%%\n",
                    n, 100 * mc.equity(), 100 * std::fabs(mc.equity() - exact.equity()),
                    100 * mc.std_error());
    }
    std::printf("  -> each 100x more trials gives ~10x less error (error ~ 1/sqrt(N)).\n\n");
}

// ---------------------------------------------------------------------------
static void demo_ev() {
    std::printf("=== Step 4: EV decisions ========================================\n");

    // Spot 1: facing an all-in on the flop with a flush draw + overcards.
    std::vector<Card> hero    = parse_cards("AhKh");
    std::vector<Card> villain = parse_cards("QsQd");
    std::vector<Card> board   = parse_cards("7h 2h 9c");
    double pot_before = 150, shove = 100;
    double pot = pot_before + shove;          // the pot INCLUDES the bet we face

    EquityResult r = equity_exact(hero, villain, board);
    double need = required_equity(pot, shove);
    double ev   = ev_call(r.equity(), pot, shove);

    std::printf("  Spot 1: Hero %s vs Villain %s on %s\n",
                cards_to_string(hero).c_str(), cards_to_string(villain).c_str(),
                cards_to_string(board).c_str());
    std::printf("  Pot was %.0f, villain shoves %.0f -> pot %.0f, hero must call %.0f.\n",
                pot_before, shove, pot, shove);
    print_equity("Hero", r);
    std::printf("  Pot odds: need %.1f%% equity to call (%.0f / (%.0f + %.0f)).\n",
                100 * need, shove, pot, shove);
    std::printf("  EV(call) = %.3f x %.0f - %.0f = %+.1f chips   vs   EV(fold) = %.1f\n",
                r.equity(), pot + shove, shove, ev, ev_fold());
    std::printf("  Decision: %s\n\n", ev > ev_fold() ? "CALL" : "FOLD");

    // Spot 2: a river bluff. Hero has nothing (0% equity if called).
    double river_pot = 100, bet = 75;
    double be = breakeven_fold_frequency(river_pot, bet);
    std::printf("  Spot 2: River bluff of %.0f into %.0f with a hand that never wins.\n",
                bet, river_pot);
    std::printf("  Break-even: villain must fold %.1f%% of the time (%.0f / (%.0f + %.0f)).\n",
                100 * be, bet, river_pot, bet);
    for (double f : {0.30, be, 0.60}) {
        std::printf("    if villain folds %5.1f%%:  EV(bluff) = %+6.1f chips\n",
                    100 * f, ev_bet(river_pot, bet, f, 0.0));
    }
    std::printf("\n");
}

// ---------------------------------------------------------------------------
static void demo_kelly() {
    std::printf("=== Step 4b: Kelly sizing ======================================\n");
    std::printf("  A bet that wins 60%% at even money: Kelly stakes %.0f%% of the bankroll.\n",
                100 * kelly_fraction(0.6, 1));
    std::printf("  Growth per bet:  half Kelly %+.4f   Kelly %+.4f   double Kelly %+.4f\n",
                log_growth(0.6, 1, 0.1), log_growth(0.6, 1, 0.2), log_growth(0.6, 1, 0.4));
    std::printf("  -> overbetting an edge grows your money SLOWER, with bigger swings.\n\n");

    double win_rate = 5, std_dev = 100;   // bb per 100 hands: a solid cash-game winner
    std::printf("  Poker: win rate %.0f bb/100, std dev %.0f bb/100.\n", win_rate, std_dev);
    std::printf("    Kelly bankroll   %6.0f bb (%2.0f buy-ins)  risk of ruin %4.1f%%\n",
                kelly_bankroll(win_rate, std_dev), kelly_bankroll(win_rate, std_dev) / 100,
                100 * risk_of_ruin(win_rate, std_dev, kelly_bankroll(win_rate, std_dev)));
    std::printf("    half Kelly       %6.0f bb (%2.0f buy-ins)  risk of ruin %4.1f%%\n",
                2 * kelly_bankroll(win_rate, std_dev), 2 * kelly_bankroll(win_rate, std_dev) / 100,
                100 * risk_of_ruin(win_rate, std_dev, 2 * kelly_bankroll(win_rate, std_dev)));
    std::printf("    for 1%% risk      %6.0f bb\n", bankroll_for_risk(win_rate, std_dev, 0.01));
    std::printf("  With $10,000: play big blinds up to $%.2f (full Kelly) or $%.2f (half).\n\n",
                kelly_big_blind(10000, win_rate, std_dev), kelly_big_blind(10000, win_rate, std_dev, 0.5));
}

// ---------------------------------------------------------------------------
static void demo_ranges() {
    std::printf("=== Step 5: Ranges ==============================================\n");

    // 1. Counting combos: how big is a range, really?
    std::printf("  How many combos is each range? (out of 1326 starting hands)\n");
    for (const char* text : {"AA", "AKs", "AKo", "TT+, AK", "22+, A2s+, KTs+, QJs, ATo+, KJo+"}) {
        Range r = Range::parse(text);
        std::printf("    %-34s %4zu combos  = %4.1f%% of all hands\n",
                    text, r.size(), 100.0 * r.size() / 1326);
    }

    // 2. Blockers: cards we can see remove combos from their range.
    Range strong = Range::parse("AA, KK, AK");
    std::vector<Card> ace_board = parse_cards("Ah 7c 2d");
    std::printf("\n  Blockers: villain range \"AA, KK, AK\" has %zu combos.\n", strong.size());
    std::printf("  On a board of %s only %zu remain: the Ah removed half the AA\n"
                "  combos and a quarter of the AK combos, but none of the KK.\n",
                cards_to_string(ace_board).c_str(), strong.live_combos(ace_board).size());

    // 3. The same hand, the same bet: the right answer depends on their RANGE.
    std::vector<Card> hero = parse_cards("AhQc");
    std::vector<Card> no_board;
    double pot = 21, to_call = 19;   // villain shoves 20bb, we're in the BB with 1bb in
    double need = required_equity(pot, to_call);
    std::printf("\n  Villain shoves 20bb preflop. You hold %s in the big blind:\n",
                cards_to_string(hero).c_str());
    std::printf("  pot %.0f, to call %.0f -> you need %.1f%% equity.\n", pot, to_call, 100 * need);

    struct Villain { const char* label; const char* range; };
    for (Villain v : {Villain{"tight shover", "TT+, AK"},
                      Villain{"loose shover", "22+, A2+, KT+, QJ"}}) {
        Range r = Range::parse(v.range);
        EquityResult e = equity_vs_range_monte_carlo(hero, r, no_board, 400000);
        double ev = ev_call(e.equity(), pot, to_call);
        std::printf("    vs %-13s %-20s equity %5.2f%% (+/-%.2f)  EV(call) %+5.2f bb -> %s\n",
                    v.label, v.range, 100 * e.equity(), 100 * e.std_error(), ev,
                    ev > ev_fold() ? "CALL" : "FOLD");
    }

    // 4. Range vs range: neither side's cards are known.
    EquityResult rr = range_vs_range_monte_carlo(Range::parse("22+, A2+, KT+, QJ"),
                                                 Range::parse("TT+, AK"), no_board, 400000);
    std::printf("\n  Range vs range: loose shove range vs a \"TT+, AK\" calling range:\n");
    std::printf("    shover's equity %.2f%% (+/-%.2f) when called\n\n",
                100 * rr.equity(), 100 * rr.std_error());

    // 5. Multithreading: same answer, less time.
    std::printf("  Multithreading: 4,000,000 range-vs-range trials\n");
    Range loose = Range::parse("22+, A2+, KT+, QJ"), tight = Range::parse("TT+, AK");
    for (int threads : {1, 0}) {
        auto t0 = std::chrono::steady_clock::now();
        EquityResult e = range_vs_range_monte_carlo(loose, tight, no_board, 4000000, 1, threads);
        double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        std::printf("    %2d thread%s %.2f s   equity %.4f%%\n", resolve_threads(threads),
                    threads == 1 ? ": " : "s:", secs, 100 * e.equity());
    }
    std::printf("  -> identical answers: results depend on the seed, never the thread count.\n\n");
}

// ---------------------------------------------------------------------------
// Print a solved node's strategy, grouping the acting player's hands by what
// they make on the board (so 300 combos fit in ~10 lines).
static void print_strategy(const RiverSolver& s, int node, const char* title) {
    const TreeNode& nd = s.node(node);
    const int p = nd.player;
    auto strat = s.strategy(node);
    const size_t A = nd.actions.size();

    std::printf("  %s (%s to act)\n", title, p == 0 ? "OOP" : "IP");
    std::printf("    %-16s %7s", "hand", "combos");
    for (const std::string& a : nd.actions) std::printf(" %11s", a.c_str());
    std::printf("\n");

    // Rows: strongest category first, then the total.
    for (int cat = 8; cat >= -1; --cat) {
        double w = 0;
        std::vector<double> f(A, 0.0);
        for (size_t i = 0; i < s.combos(p).size(); ++i) {
            if (cat >= 0 && static_cast<int>(category_of(s.strength(p, static_cast<int>(i)))) != cat) continue;
            double wi = s.combos(p)[i].weight;
            w += wi;
            for (size_t a = 0; a < A; ++a) f[a] += wi * strat[a][i];
        }
        if (w == 0) continue;
        std::printf("    %-16s %7.1f", cat >= 0 ? category_name(static_cast<HandCategory>(cat)) : "ALL HANDS", w);
        for (size_t a = 0; a < A; ++a) std::printf(" %10.1f%%", 100 * f[a] / w);
        std::printf("\n");
    }
}

static int child_by_label(const RiverSolver& s, int node, const std::string& label) {
    const TreeNode& nd = s.node(node);
    for (size_t a = 0; a < nd.actions.size(); ++a) if (nd.actions[a] == label) return nd.children[a];
    return -1;
}

static void solve_and_report(RiverSolver& s, int iterations) {
    auto t0 = std::chrono::steady_clock::now();
    s.solve(iterations);
    double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("  Solved %d iterations in %.2f s: exploitability %.3f%% of the pot.\n",
                s.iterations_done(), secs, s.exploitability_pct());
    std::printf("  EV per hand: OOP %.2f, IP %.2f (they add up to the pot of %g).\n\n",
                s.ev(0), s.ev(1), s.spot().pot);
}

static void demo_kuhn() {
    std::printf("=== Step 6: CFR on Kuhn poker ===================================\n");
    std::printf("  3 cards (J < Q < K), ante 1, one bet of 1. Known answer: player 1\n"
                "  loses 1/18 of a chip per hand, and plays a family of strategies set by\n"
                "  alpha = how often it bluffs the Jack.\n");
    KuhnSolver s;
    std::printf("  %10s  %12s  %14s\n", "iterations", "P1 value", "exploitability");
    for (int target : {10, 100, 1000, 10000, 100000}) {
        s.train(target - s.iterations_done());
        std::printf("  %10d  %12.5f  %14.6f\n", target, s.game_value(), s.exploitability());
    }
    std::printf("  theory:     %12.5f  %14.6f\n\n", -1.0 / 18, 0.0);

    double alpha = s.bet_probability("J");
    std::printf("  Player 1: bet J %.3f (= alpha)   Q %.3f   K %.3f (theory 3 x alpha = %.3f)\n",
                alpha, s.bet_probability("Q"), s.bet_probability("K"), 3 * alpha);
    std::printf("            after check-bet, call with Q %.3f (theory alpha + 1/3 = %.3f)\n",
                s.bet_probability("Qpb"), alpha + 1.0 / 3);
    std::printf("  Player 2: after a check bet J %.3f (theory 1/3);  facing a bet call Q %.3f (theory 1/3)\n\n",
                s.bet_probability("Jp"), s.bet_probability("Qb"));
}

static void demo_solver() {
    std::printf("=== Step 7: Game theory on the river (CFR) =====================\n");
    {
        RiverSpot spot;
        spot.board = parse_cards("Ks Qd 7h 4c 2s");
        spot.oop = Range::parse("77, 65s");   // the nuts (a set) or nothing
        spot.ip  = Range::parse("AK");        // top pair: beats a bluff, loses to the set
        spot.bet_sizes = {1.0};
        spot.max_raises = 0;
        std::printf("  Toy game on %s: OOP has a set (77) or air (65s), IP has AK.\n",
                    cards_to_string(spot.board).c_str());
        std::printf("  Theory, pot-sized bet: OOP bets every set and bluffs 37.5%% of its air;\n"
                    "  IP calls 50%%. Neither can gain by deviating.\n");
        RiverSolver s(spot);
        solve_and_report(s, 2000);
        print_strategy(s, s.root(), "OOP first");
        print_strategy(s, s.node(s.root()).children[1], "IP facing the bet");
        std::printf("\n");
    }
    {
        RiverSpot spot;
        spot.board = parse_cards("Kh 9s 5d 2c Jh");
        spot.oop = Range::parse("22+, A2s+, K2s+, Q9s+, J9s+, T8s+, 97s+, 86s+, 75s+, 64s+, 54s, A9o+, KTo+, QTo+, JTo");
        spot.ip  = Range::parse("22+, A2s+, K5s+, Q8s+, J8s+, T8s+, 98s, 87s, 76s, 65s, A8o+, KTo+, QJo");
        spot.pot = 100;
        spot.stack = 200;
        std::printf("  A realistic spot on %s, pot 100, 200 behind, bets 50%%/100%%/all-in:\n",
                    cards_to_string(spot.board).c_str());
        RiverSolver s(spot);
        solve_and_report(s, 1000);
        print_strategy(s, s.root(), "OOP first");
        std::printf("\n");
        int facing = child_by_label(s, s.root(), "bet 100");
        if (facing >= 0) print_strategy(s, facing, "IP facing a pot-sized bet");
        std::printf("  -> things a solver finds that intuition misses: OOP CHECKS almost all\n"
                    "     its straights (the nuts here) because IP bets ~46%% when checked to,\n"
                    "     so the nuts earn more by check-raising; and some high-card hands\n"
                    "     bet as bluffs, while one pair mostly checks.\n"
                    "     Try your own spot:  ./poker river \"<board>\" \"<oop range>\" \"<ip range>\"\n\n");
    }
}

// ---------------------------------------------------------------------------
// n choose k: how many ways to pick k cards from n.
static long long choose(int n, int k) {
    long long result = 1;
    for (int i = 1; i <= k; ++i) result = result * (n - k + i) / i;
    return result;
}

// Both players' text may be an exact hand ("AhKh") or a range ("TT+, AK").
// The command picks a method by COST: if evaluating every combo against every
// run-out is affordable, it does that exactly; otherwise it samples.
static int run_equity_command(int argc, char** argv) {
    if (argc < 4) {
        std::printf("usage: %s equity <hero> <villain> [board]\n"
                    "  hero/villain: a hand like AhKh, or a range in quotes like \"TT+, AK\"\n",
                    argv[0]);
        return 1;
    }
    std::vector<Card> board = argc >= 5 ? parse_cards(argv[4]) : std::vector<Card>{};
    Range villain = Range::parse(argv[3]);   // a single hand is just a 1-combo range

    // Is hero an exact hand? Try reading it as cards; a range like "AK" won't parse.
    std::vector<Card> hero;
    try {
        hero = parse_cards(argv[2]);
    } catch (const std::invalid_argument&) {
        hero.clear();
    }
    if (!hero.empty() && hero.size() != 2) {
        throw std::invalid_argument("hero hand '" + std::string(argv[2]) +
                                    "' must be exactly 2 cards (or a range like \"TT+, AK\")");
    }

    const long long budget = 30000000;      // ~1 second of showdowns
    const long long samples = 2000000;
    EquityResult r;
    const char* method;
    if (hero.size() == 2) {
        std::vector<Card> dead = hero;
        dead.insert(dead.end(), board.begin(), board.end());
        long long live = static_cast<long long>(villain.live_combos(dead).size());
        int unseen = 52 - 4 - static_cast<int>(board.size());
        long long cost = live * choose(unseen, 5 - static_cast<int>(board.size()));
        if (cost <= budget) {
            r = equity_vs_range_exact(hero, villain, board);
            method = "exact";
        } else {
            r = equity_vs_range_monte_carlo(hero, villain, board, samples);
            method = "Monte Carlo";
        }
        std::printf("Villain range: %zu combos, %lld live after card removal\n", villain.size(), live);
    } else {
        r = range_vs_range_monte_carlo(Range::parse(argv[2]), villain, board, samples);
        method = "Monte Carlo";
    }

    std::printf("Board: %s   method: %s (%lld showdowns)",
                board.empty() ? "(preflop)" : cards_to_string(board).c_str(), method, r.trials);
    if (std::string(method) != "exact") std::printf(", +/- %.2f%%", 100 * r.std_error());
    std::printf("\n");

    print_equity("Hero", r);
    // Villain's numbers are hero's mirrored: villain wins when hero loses.
    EquityResult v = r;
    v.win = r.lose;
    v.lose = r.win;
    print_equity("Villain", v);
    return 0;
}

static int run_river_command(int argc, char** argv) {
    if (argc < 5) {
        std::printf("usage: %s river <board> <oop range> <ip range> [pot] [stack] [iterations]\n"
                    "  e.g. %s river \"Kh 9s 5d 2c Jh\" \"22+, AJ+, KQ\" \"TT+, AK, KJs\" 100 200\n",
                    argv[0], argv[0]);
        return 1;
    }
    RiverSpot spot;
    spot.board = parse_cards(argv[2]);
    spot.oop = Range::parse(argv[3]);
    spot.ip  = Range::parse(argv[4]);
    if (argc >= 6) spot.pot   = std::stod(argv[5]);
    if (argc >= 7) spot.stack = std::stod(argv[6]);
    int iterations = argc >= 8 ? std::stoi(argv[7]) : 1000;

    RiverSolver s(spot);
    std::printf("Board %s, pot %g, stack %g: OOP %zu combos vs IP %zu combos, %d tree nodes\n",
                cards_to_string(spot.board).c_str(), spot.pot, spot.stack,
                s.combos(0).size(), s.combos(1).size(), s.node_count());
    solve_and_report(s, iterations);
    print_strategy(s, s.root(), "OOP first");
    const TreeNode& root = s.node(s.root());
    for (size_t a = 1; a < root.actions.size(); ++a) {
        std::printf("\n");
        print_strategy(s, root.children[a], ("IP facing OOP's " + root.actions[a]).c_str());
    }
    std::printf("\n");
    print_strategy(s, root.children[0], "IP after OOP checks");
    return 0;
}

static int run_kelly_command(int argc, char** argv) {
    if (argc < 4) {
        std::printf("usage: %s kelly <win rate bb/100> <std dev bb/100> [bankroll in money]\n", argv[0]);
        return 1;
    }
    double win_rate = std::stod(argv[2]), std_dev = std::stod(argv[3]);
    if (win_rate <= 0) {
        std::printf("A win rate of %g bb/100 has no edge: no bankroll is safe. Don't play.\n", win_rate);
        return 0;
    }
    double k = kelly_bankroll(win_rate, std_dev);
    std::printf("Kelly bankroll:  %.0f bb (%.1f buy-ins of 100bb), risk of ruin %.1f%%\n",
                k, k / 100, 100 * risk_of_ruin(win_rate, std_dev, k));
    std::printf("Half Kelly:      %.0f bb (%.1f buy-ins), risk of ruin %.1f%%\n",
                2 * k, 2 * k / 100, 100 * risk_of_ruin(win_rate, std_dev, 2 * k));
    std::printf("1%% risk of ruin: %.0f bb\n", bankroll_for_risk(win_rate, std_dev, 0.01));
    if (argc >= 5) {
        double bankroll = std::stod(argv[4]);
        std::printf("With a bankroll of %g: biggest big blind %.2f (full Kelly), %.2f (half Kelly)\n",
                    bankroll, kelly_big_blind(bankroll, win_rate, std_dev),
                    kelly_big_blind(bankroll, win_rate, std_dev, 0.5));
    }
    return 0;
}

int main(int argc, char** argv) {
    // try/catch: if anything inside `throw`s (e.g. a typo like "Zx" in a card),
    // control jumps to `catch`, and we print the message instead of crashing.
    try {
        if (argc >= 2) {
            std::string cmd = argv[1];
            if (cmd == "equity") return run_equity_command(argc, argv);
            if (cmd == "river")  return run_river_command(argc, argv);
            if (cmd == "kelly")  return run_kelly_command(argc, argv);
            std::printf("unknown command '%s' (try: equity, river, kelly, or no command for the demo)\n",
                        cmd.c_str());
            return 1;
        }
        demo_evaluator();
        demo_equity();
        demo_ev();
        demo_kelly();
        demo_ranges();
        demo_kuhn();
        demo_solver();
    } catch (const std::exception& e) {
        std::printf("error: %s\n", e.what());
        return 1;
    }
    return 0;
}
