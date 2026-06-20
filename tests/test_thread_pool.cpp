// SPDX-License-Identifier: MIT
//
// Unit tests for tp::ThreadPool.
//
// Uses a tiny self-contained assertion harness (no external framework, no
// network fetch) so the suite builds anywhere a C++17 compiler is available.
// Each CHECK records a failure but lets the test continue; main() returns a
// non-zero exit code if anything failed, which CTest interprets as failure.

#include "threadpool/thread_pool.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <numeric>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {

int g_failures = 0;
int g_checks = 0;

void report(bool ok, const char* expr, const char* file, int line) {
    ++g_checks;
    if (!ok) {
        ++g_failures;
        std::cerr << "FAIL: " << file << ':' << line << ": " << expr << '\n';
    }
}

#define CHECK(expr) report(static_cast<bool>(expr), #expr, __FILE__, __LINE__)

// ---------------------------------------------------------------------------

// submit() returns the correct value for a simple computation.
void test_submit_returns_value() {
    tp::ThreadPool pool(4);

    auto sum = pool.submit([](int a, int b) { return a + b; }, 20, 22);
    CHECK(sum.get() == 42);

    auto str = pool.submit([] { return std::string("hello"); });
    CHECK(str.get() == "hello");

    // Perfect-forwarded argument that is moved into the task.
    auto v = pool.submit(
        [](std::vector<int> data) { return data.size(); },
        std::vector<int>{1, 2, 3, 4, 5});
    CHECK(v.get() == 5u);
}

// Parallel sum: many independent tasks, the total must be conserved.
void test_parallel_sum_conservation() {
    tp::ThreadPool pool(8);

    constexpr int n = 10000;
    std::vector<std::future<long long>> futures;
    futures.reserve(n);
    for (int i = 1; i <= n; ++i) {
        futures.push_back(pool.submit([i] { return static_cast<long long>(i); }));
    }

    long long total = 0;
    for (auto& f : futures) {
        total += f.get();
    }

    const long long expected = static_cast<long long>(n) * (n + 1) / 2;
    CHECK(total == expected);
}

// A heavier concurrency stress: a shared atomic counter incremented by many
// tasks across many workers must end at exactly the expected count.
void test_atomic_counter_no_lost_updates() {
    tp::ThreadPool pool(8);

    std::atomic<int> counter{0};
    constexpr int tasks = 5000;
    std::vector<std::future<void>> futures;
    futures.reserve(tasks);
    for (int i = 0; i < tasks; ++i) {
        futures.push_back(pool.submit([&counter] {
            counter.fetch_add(1, std::memory_order_relaxed);
        }));
    }
    for (auto& f : futures) {
        f.get();
    }
    CHECK(counter.load() == tasks);
}

// An exception thrown inside a task must propagate through future::get().
void test_exception_propagates_through_future() {
    tp::ThreadPool pool(2);

    auto f = pool.submit([]() -> int {
        throw std::runtime_error("boom");
    });

    bool caught = false;
    try {
        f.get();
    } catch (const std::runtime_error& e) {
        caught = (std::string(e.what()) == "boom");
    } catch (...) {
        // Wrong exception type; leave caught == false.
    }
    CHECK(caught);

    // The pool must remain fully usable after a task threw.
    auto ok = pool.submit([] { return 7; });
    CHECK(ok.get() == 7);
}

// The destructor must drain queued work before joining (graceful shutdown):
// every side effect of submitted tasks must have happened.
void test_destructor_drains_submitted_work() {
    std::atomic<int> done{0};
    constexpr int tasks = 200;
    {
        tp::ThreadPool pool(4);
        for (int i = 0; i < tasks; ++i) {
            pool.submit([&done] {
                // A little work so some tasks are still queued at scope exit.
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
                done.fetch_add(1, std::memory_order_relaxed);
            });
        }
        // Leaving this scope runs ~ThreadPool, which must drain all 200 tasks.
    }
    CHECK(done.load() == tasks);
}

// submit() after shutdown() must throw rather than silently dropping work.
void test_submit_after_shutdown_throws() {
    tp::ThreadPool pool(2);
    pool.shutdown();

    bool threw = false;
    try {
        auto f = pool.submit([] { return 1; });
        (void)f;
    } catch (const std::runtime_error&) {
        threw = true;
    }
    CHECK(threw);

    // shutdown() is idempotent.
    pool.shutdown();
}

// size() reflects the requested worker count; pending() is sane.
void test_size_and_pending() {
    tp::ThreadPool pool(3);
    CHECK(pool.size() == 3u);
    CHECK(pool.pending() <= 3u);  // transient, but must be a valid count
}

// Default-constructed pool picks a positive worker count.
void test_default_thread_count() {
    tp::ThreadPool pool;
    CHECK(pool.size() >= 1u);
    auto f = pool.submit([] { return 99; });
    CHECK(f.get() == 99);
}

}  // namespace

int main() {
    test_submit_returns_value();
    test_parallel_sum_conservation();
    test_atomic_counter_no_lost_updates();
    test_exception_propagates_through_future();
    test_destructor_drains_submitted_work();
    test_submit_after_shutdown_throws();
    test_size_and_pending();
    test_default_thread_count();

    std::cout << (g_checks - g_failures) << '/' << g_checks
              << " checks passed\n";
    if (g_failures != 0) {
        std::cerr << g_failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "All tests passed\n";
    return 0;
}
