// SPDX-License-Identifier: MIT
//
// Example: parallel map over a vector using tp::ThreadPool.
//
// We square every element of an input vector by submitting one task per
// element, collecting the std::future results, and gathering them back in
// order. The program verifies the result against a serial computation and
// prints the running total.

#include "threadpool/thread_pool.hpp"

#include <cstddef>
#include <future>
#include <iostream>
#include <numeric>
#include <vector>

int main() {
    // Input: 1, 2, ..., 1000.
    constexpr int n = 1000;
    std::vector<long long> input(n);
    std::iota(input.begin(), input.end(), 1);

    tp::ThreadPool pool;  // one worker per hardware thread
    std::cout << "ThreadPool running with " << pool.size()
              << " worker thread(s)\n";

    // Submit one squaring task per element and keep the futures in order.
    std::vector<std::future<long long>> futures;
    futures.reserve(input.size());
    for (long long x : input) {
        futures.push_back(pool.submit([x] { return x * x; }));
    }

    // Gather results back into an output vector (preserving order).
    std::vector<long long> output;
    output.reserve(futures.size());
    for (auto& f : futures) {
        output.push_back(f.get());
    }

    // Verify against a straightforward serial computation.
    long long parallel_total =
        std::accumulate(output.begin(), output.end(), 0LL);
    long long serial_total = 0;
    for (long long x : input) {
        serial_total += x * x;
    }

    std::cout << "Sum of squares (parallel): " << parallel_total << '\n';
    std::cout << "Sum of squares (serial)  : " << serial_total << '\n';

    if (parallel_total != serial_total) {
        std::cerr << "MISMATCH: parallel result disagrees with serial!\n";
        return 1;
    }

    std::cout << "Results match. First few squares:";
    for (std::size_t i = 0; i < 5 && i < output.size(); ++i) {
        std::cout << ' ' << output[i];
    }
    std::cout << " ...\n";
    return 0;
}
