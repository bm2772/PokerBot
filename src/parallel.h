#pragma once
// ============================================================================
// parallel.h — run independent jobs on several CPU cores.
// ----------------------------------------------------------------------------
// A thread is a second (third, ...) line of execution inside the same program,
// sharing its memory. Modern CPUs have many cores, and each core can run one
// thread at full speed, so N independent jobs can finish ~N times faster.
//
// The one rule: two threads must never write the SAME memory at the same time
// (a "data race": the result is garbage). We avoid that completely by giving
// every job its own output slot; the threads only share a counter, and that
// counter is a std::atomic, which the CPU updates indivisibly.
// ============================================================================

#include <algorithm>
#include <atomic>       // std::atomic — a variable threads can update safely
#include <cstdint>
#include <exception>    // std::exception_ptr — carry an error across threads
#include <mutex>
#include <thread>       // std::thread
#include <vector>

// 0 -> every core this machine has; otherwise the number asked for.
inline int resolve_threads(int threads) {
    if (threads > 0) return threads;
    unsigned hw = std::thread::hardware_concurrency();   // 0 if it can't tell
    return hw == 0 ? 1 : static_cast<int>(hw);
}

// Call job(0), job(1), ..., job(jobs - 1), spread over up to `threads` threads.
// Each thread repeatedly grabs the next unclaimed job number, so a slow job
// doesn't hold the others up. If any job throws, the remaining jobs are
// skipped and the FIRST error is re-thrown here, on the calling thread.
// (An exception escaping a std::thread would otherwise kill the program.)
template <class Job>
void parallel_for(int jobs, int threads, const Job& job) {
    threads = std::min(resolve_threads(threads), jobs);
    if (threads <= 1) {                       // no point starting threads
        for (int i = 0; i < jobs; ++i) job(i);
        return;
    }

    std::atomic<int>   next{0};
    std::exception_ptr error;                 // the first failure, if any
    std::mutex         error_lock;            // guards `error`

    auto worker = [&]() {
        for (;;) {
            int i = next.fetch_add(1);        // claim job i (atomic: no two threads get the same i)
            if (i >= jobs) return;
            try {
                job(i);
            } catch (...) {
                std::lock_guard<std::mutex> hold(error_lock);
                if (!error) error = std::current_exception();
                next = jobs;                  // tell everyone to stop taking work
            }
        }
    };

    std::vector<std::thread> pool;
    for (int t = 1; t < threads; ++t) pool.emplace_back(worker);
    worker();                                  // the calling thread works too
    for (std::thread& t : pool) t.join();      // wait for all of them to finish

    if (error) std::rethrow_exception(error);
}

// SplitMix64: scrambles a number into a well-mixed 64-bit value. We use it to
// derive an independent-looking seed for every chunk from one user seed.
inline uint64_t splitmix64(uint64_t x) {
    x += 0x9E3779B97F4A7C15ULL;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
    return x ^ (x >> 31);
}
