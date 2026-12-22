// ============================================================================
// equity.cpp — exact enumeration and Monte Carlo simulation.
// ============================================================================
#include "equity.h"
#include "evaluator.h"
#include "parallel.h"

#include <cmath>      // std::sqrt
#include <random>     // std::mt19937_64, std::uniform_int_distribution
#include <stdexcept>
#include <utility>    // std::swap

double EquityResult::std_error() const {
    if (trials == 0) return 0;
    double p = equity();
    return std::sqrt(p * (1.0 - p) / static_cast<double>(trials));
}

namespace {

// Raw counts while we work; converted to fractions at the end. Counting with
// integers (not adding up doubles) keeps the tallies exact.
struct Tally {
    long long win = 0, tie = 0, lose = 0;
};

// Check the inputs and return every card NOT already in use: the "stub" that
// the rest of the board gets dealt from.
std::vector<Card> remaining_deck(const std::vector<Card>& hero,
                                 const std::vector<Card>& villain,
                                 const std::vector<Card>& board) {
    if (hero.size() != 2 || villain.size() != 2) {
        throw std::invalid_argument("each player needs exactly 2 hole cards");
    }
    if (board.size() > 5) {
        throw std::invalid_argument("the board has at most 5 cards");
    }

    bool used[52] = {false};   // used[i] = card with index i is already out
    auto mark = [&](const std::vector<Card>& cards) {
        // A "lambda": a small function defined inline. [&] lets it see and
        // modify `used` from the surrounding function.
        for (const Card& c : cards) {
            if (used[c.index]) {
                throw std::invalid_argument("card " + c.to_string() + " appears twice");
            }
            used[c.index] = true;
        }
    };
    mark(hero);
    mark(villain);
    mark(board);

    std::vector<Card> rest;
    for (int i = 0; i < 52; ++i) {
        if (!used[i]) rest.push_back(Card(static_cast<uint8_t>(i)));
    }
    return rest;
}

// Both players see the same 5-card board; whoever's best 7-card hand scores
// higher wins. This is the one place a "showdown" happens.
void showdown(Card h0, Card h1, Card v0, Card v1, const Card board[5], Tally& t) {
    Card h[7] = {h0, h1, board[0], board[1], board[2], board[3], board[4]};
    Card v[7] = {v0, v1, board[0], board[1], board[2], board[3], board[4]};
    HandScore hs = evaluate(h, 7);
    HandScore vs = evaluate(v, 7);
    if      (hs > vs) t.win++;
    else if (hs < vs) t.lose++;
    else              t.tie++;
}

// Convenience overload: two vectors of hole cards. C++ picks which version to
// call by looking at the argument types ("function overloading"; Python can't
// do this with plain functions).
void showdown(const std::vector<Card>& hero, const std::vector<Card>& villain,
              const Card board[5], Tally& t) {
    showdown(hero[0], hero[1], villain[0], villain[1], board, t);
}

// Recursively fill board slots [filled..4] with every combination of cards
// from rest[start..]. Choosing only indices > the previous one means each set
// of cards is visited exactly once (the board {Kh,2c} is the same as {2c,Kh}).
// It does the same job as the nested loops in the test, but works for any
// number of missing cards.
void enumerate_boards(const std::vector<Card>& rest, size_t start,
                      Card board[5], int filled,
                      const std::vector<Card>& hero, const std::vector<Card>& villain,
                      Tally& t) {
    if (filled == 5) {
        showdown(hero, villain, board, t);
        return;
    }
    for (size_t i = start; i < rest.size(); ++i) {
        board[filled] = rest[i];
        enumerate_boards(rest, i + 1, board, filled + 1, hero, villain, t);
    }
}

// ---- Helpers for Step 5 ---------------------------------------------------

// Add `cards` to a 52-bit "used" mask, refusing duplicates.
uint64_t add_cards(uint64_t used, const std::vector<Card>& cards) {
    for (const Card& c : cards) {
        uint64_t bit = 1ULL << c.index;
        if (used & bit) throw std::invalid_argument("card " + c.to_string() + " appears twice");
        used |= bit;
    }
    return used;
}

uint64_t mask_of(const Combo& c) {
    return (1ULL << c.a.index) | (1ULL << c.b.index);
}

// Live combos of a range, or an error if there are none at all.
std::vector<Combo> live_or_throw(const Range& range, const std::vector<Card>& dead) {
    std::vector<Combo> live = range.live_combos(dead);
    if (live.empty()) throw std::invalid_argument("no combo in the range is possible with these cards");
    return live;
}

// A sampler that returns index i with probability weight_i / total_weight.
std::discrete_distribution<size_t> weighted_picker(const std::vector<Combo>& combos) {
    std::vector<double> weights;
    for (const Combo& c : combos) weights.push_back(c.weight);
    return std::discrete_distribution<size_t>(weights.begin(), weights.end());
}

// Fill board slots [known..4] with random cards not in `used`, by REJECTION
// SAMPLING: pick any of the 52 cards; if it's taken, just pick again. Each
// accepted card is equally likely to be any free card, and with at most 9 of
// 52 taken, a retry is rarely needed.
void complete_board(std::mt19937_64& rng, uint64_t used, Card board[5], int known) {
    std::uniform_int_distribution<int> any_card(0, 51);
    for (int i = known; i < 5; ++i) {
        int c;
        do {
            c = any_card(rng);
        } while ((used >> c) & 1ULL);
        used |= 1ULL << c;
        board[i] = Card(static_cast<uint8_t>(c));
    }
}

EquityResult to_result(const Tally& t) {
    EquityResult r;
    r.trials = t.win + t.tie + t.lose;
    if (r.trials > 0) {
        double n = static_cast<double>(r.trials);
        r.win  = t.win  / n;
        r.tie  = t.tie  / n;
        r.lose = t.lose / n;
    }
    return r;
}

// ---- Multithreading -------------------------------------------------------

// Every Monte Carlo run is cut into this many chunks, whatever the thread
// count, so the random numbers (and therefore the answer) never depend on it.
constexpr int MC_CHUNKS = 64;

// Run `iterations` trials as MC_CHUNKS chunks on up to `threads` threads.
// chunk(rng, n, tally) must run n trials with its own rng into its own tally;
// it must not touch anything shared except read-only data.
template <class Chunk>
Tally run_chunks(long long iterations, uint64_t seed, int threads, const Chunk& chunk) {
    if (iterations < 0) throw std::invalid_argument("iterations must be >= 0");
    std::vector<Tally> part(MC_CHUNKS);        // one private tally per chunk: no sharing
    const uint64_t base = splitmix64(seed);
    parallel_for(MC_CHUNKS, threads, [&](int c) {
        // Split as evenly as possible: the first (iterations % 64) chunks get one extra.
        long long n = iterations / MC_CHUNKS + (c < iterations % MC_CHUNKS ? 1 : 0);
        std::mt19937_64 rng(splitmix64(base + static_cast<uint64_t>(c)));
        chunk(rng, n, part[c]);
    });
    Tally total;
    for (const Tally& t : part) {
        total.win += t.win;  total.tie += t.tie;  total.lose += t.lose;
    }
    return total;
}

} // namespace

EquityResult equity_exact(const std::vector<Card>& hero,
                          const std::vector<Card>& villain,
                          const std::vector<Card>& board) {
    std::vector<Card> rest = remaining_deck(hero, villain, board);

    Card full_board[5];
    for (size_t i = 0; i < board.size(); ++i) full_board[i] = board[i];

    Tally t;
    enumerate_boards(rest, 0, full_board, static_cast<int>(board.size()), hero, villain, t);
    return to_result(t);
}

EquityResult equity_monte_carlo(const std::vector<Card>& hero,
                                const std::vector<Card>& villain,
                                const std::vector<Card>& board,
                                long long iterations,
                                uint64_t seed,
                                int threads) {
    const std::vector<Card> deck = remaining_deck(hero, villain, board);
    const int known = static_cast<int>(board.size());
    const int need  = 5 - known;                     // board cards still to come
    const int n     = static_cast<int>(deck.size());

    // Each chunk gets its own mt19937_64 (64-bit Mersenne Twister) seeded from
    // `seed`: same seed -> same "random" boards, so results are repeatable.
    Tally t = run_chunks(iterations, seed, threads,
                         [&](std::mt19937_64& rng, long long trials, Tally& out) {
        std::vector<Card> rest = deck;               // private copy: we shuffle it
        Card full_board[5];
        for (int i = 0; i < known; ++i) full_board[i] = board[i];
        for (long long it = 0; it < trials; ++it) {
            // Partial Fisher-Yates: for each slot k, pick a random card from the
            // not-yet-chosen part rest[k..n-1] and swap it into position k. After
            // `need` steps, rest[0..need-1] is a uniformly random draw without
            // replacement, and we only did `need` swaps, not a full 48-card shuffle.
            for (int k = 0; k < need; ++k) {
                std::uniform_int_distribution<int> pick(k, n - 1);
                std::swap(rest[k], rest[pick(rng)]);
                full_board[known + k] = rest[k];
            }
            showdown(hero, villain, full_board, out);
        }
    });
    return to_result(t);
}

// ============================================================================
// Step 5: equity against ranges
// ============================================================================

EquityResult equity_vs_range_exact(const std::vector<Card>& hero,
                                   const Range& villain,
                                   const std::vector<Card>& board,
                                   int threads) {
    std::vector<Card> dead = hero;
    dead.insert(dead.end(), board.begin(), board.end());
    std::vector<Combo> live = live_or_throw(villain, dead);

    // One job per villain combo, each writing only its own slot of `each`.
    std::vector<EquityResult> each(live.size());
    parallel_for(static_cast<int>(live.size()), threads, [&](int i) {
        each[i] = equity_exact(hero, {live[i].a, live[i].b}, board);
    });

    // Weighted average, summed in a fixed order so the result is identical
    // for any thread count (floating-point addition order changes the last bits).
    EquityResult total;
    double weight_sum = 0;
    for (size_t i = 0; i < live.size(); ++i) {
        double w = live[i].weight;
        total.win  += w * each[i].win;
        total.tie  += w * each[i].tie;
        total.lose += w * each[i].lose;
        total.trials += each[i].trials;
        weight_sum += w;
    }
    total.win  /= weight_sum;
    total.tie  /= weight_sum;
    total.lose /= weight_sum;
    return total;
}

EquityResult equity_vs_range_monte_carlo(const std::vector<Card>& hero,
                                         const Range& villain,
                                         const std::vector<Card>& board,
                                         long long iterations,
                                         uint64_t seed,
                                         int threads) {
    if (hero.size() != 2) throw std::invalid_argument("hero needs exactly 2 hole cards");
    if (board.size() > 5) throw std::invalid_argument("the board has at most 5 cards");
    const uint64_t known = add_cards(add_cards(0, hero), board);

    std::vector<Card> dead = hero;
    dead.insert(dead.end(), board.begin(), board.end());
    const std::vector<Combo> live = live_or_throw(villain, dead);
    const auto picker = weighted_picker(live);   // `auto`: let the compiler fill in the long type name
    const int k = static_cast<int>(board.size());

    Tally t = run_chunks(iterations, seed, threads,
                         [&](std::mt19937_64& rng, long long trials, Tally& out) {
        auto pick = picker;                      // private copy: sampling changes its state
        Card full_board[5];
        for (int i = 0; i < k; ++i) full_board[i] = board[i];
        for (long long it = 0; it < trials; ++it) {
            const Combo& v = live[pick(rng)];                         // 1. which hand does villain have?
            complete_board(rng, known | mask_of(v), full_board, k);   // 2. deal around all known cards
            showdown(hero[0], hero[1], v.a, v.b, full_board, out);    // 3. who wins?
        }
    });
    return to_result(t);
}

EquityResult range_vs_range_monte_carlo(const Range& a,
                                        const Range& b,
                                        const std::vector<Card>& board,
                                        long long iterations,
                                        uint64_t seed,
                                        int threads) {
    if (board.size() > 5) throw std::invalid_argument("the board has at most 5 cards");
    const uint64_t board_mask = add_cards(0, board);

    const std::vector<Combo> live_a = live_or_throw(a, board);
    const std::vector<Combo> live_b = live_or_throw(b, board);
    const auto picker_a = weighted_picker(live_a);
    const auto picker_b = weighted_picker(live_b);
    const int k = static_cast<int>(board.size());

    Tally t = run_chunks(iterations, seed, threads,
                         [&](std::mt19937_64& rng, long long trials, Tally& out) {
        auto pick_a = picker_a;
        auto pick_b = picker_b;
        Card full_board[5];
        for (int i = 0; i < k; ++i) full_board[i] = board[i];
        for (long long it = 0; it < trials; ++it) {
            // Draw a PAIR of combos; if they share a card, reject BOTH and redraw.
            // Redrawing only b would over-represent a-combos that rarely collide.
            const Combo* x = nullptr;
            const Combo* y = nullptr;
            int attempts = 0;
            do {
                if (++attempts > 10000) {
                    throw std::invalid_argument("the two ranges (almost) always share a card");
                }
                x = &live_a[pick_a(rng)];
                y = &live_b[pick_b(rng)];
            } while (x->overlaps(*y));

            complete_board(rng, board_mask | mask_of(*x) | mask_of(*y), full_board, k);
            showdown(x->a, x->b, y->a, y->b, full_board, out);
        }
    });
    return to_result(t);
}
