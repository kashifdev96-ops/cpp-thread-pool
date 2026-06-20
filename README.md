# threadpool

A header-only, modern **C++17 thread pool** that runs your work on a fixed set
of worker threads and hands back a `std::future` for every task you submit.

It is a small, dependency-free concurrency primitive you can drop into any
project: submit a callable, get a future, collect results when you need them.
Exceptions thrown inside a task travel through the future, and the pool cleans
itself up via RAII.

## Features

- **Fixed worker count** created up-front (defaults to
  `std::thread::hardware_concurrency()`) — no per-task thread churn.
- **`std::future` results** — `submit()` returns `std::future<R>` where `R` is
  the callable's deduced return type.
- **Perfect-forwarded arguments** — `submit(f, args...)` forwards arguments to
  the callable using the standard decay-copy convention.
- **Exception-safe** — an exception thrown by a task is captured and re-thrown
  from `future::get()`; the pool stays fully usable afterwards.
- **RAII graceful shutdown** — the destructor drains all queued work, then
  joins every worker. An explicit, idempotent `shutdown()` is also available.
- **Header-only** — a single self-contained header, nothing to compile or link
  beyond your platform's threads library.
- **Deadlock-free** — workers wait on a precise condition-variable predicate
  and are woken on both new work and shutdown.

## API summary

All symbols live in namespace `tp`.

| Member | Description |
| --- | --- |
| `ThreadPool(std::size_t n = 0)` | Construct with `n` workers; `0` means use `hardware_concurrency()` (at least 1). |
| `auto submit(F&& f, Args&&... args) -> std::future<std::invoke_result_t<F, Args...>>` | Enqueue `f(args...)`; returns a future for the result. Throws `std::runtime_error` if the pool is shut down. |
| `void shutdown()` | Drain queued work, then join all workers. Idempotent and thread-safe. |
| `std::size_t size() const noexcept` | Number of worker threads. |
| `std::size_t pending() const` | Snapshot of tasks still waiting in the queue. |
| `~ThreadPool()` | Calls `shutdown()` (graceful drain + join). |

The pool is non-copyable and non-movable (workers hold a stable `this`); store
it by value at a fixed location, or share it via reference / pointer.

## Build and test

Requires CMake ≥ 3.14 and a C++17 compiler.

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

This builds the unit-test binary (`test_thread_pool`) and the example
(`parallel_map`) and registers both with CTest. Tests use a tiny built-in
assertion harness with its own `main()` — no test framework or network fetch
is required. Pass `-DBUILD_TESTING=OFF` to skip tests and examples.

## Usage example

```cpp
#include "threadpool/thread_pool.hpp"
#include <future>
#include <iostream>
#include <vector>

int main() {
    tp::ThreadPool pool;  // one worker per hardware thread

    // Submit a lambda with arguments; get a future back.
    std::future<int> sum = pool.submit([](int a, int b) { return a + b; }, 20, 22);
    std::cout << sum.get() << '\n';  // 42

    // Parallel map: square a vector by submitting one task per element.
    std::vector<int> input{1, 2, 3, 4, 5};
    std::vector<std::future<int>> futures;
    for (int x : input) {
        futures.push_back(pool.submit([x] { return x * x; }));
    }

    int total = 0;
    for (auto& f : futures) {
        total += f.get();  // 1 + 4 + 9 + 16 + 25
    }
    std::cout << total << '\n';  // 55

    // Exceptions propagate through the future.
    auto bad = pool.submit([]() -> int { throw std::runtime_error("nope"); });
    try {
        bad.get();
    } catch (const std::exception& e) {
        std::cout << "caught: " << e.what() << '\n';
    }
    // pool's destructor drains remaining work and joins all workers.
}
```

See [`examples/parallel_map.cpp`](examples/parallel_map.cpp) for a complete,
runnable program.

## Integration

Because the library is header-only you can simply add `include/` to your
include path. With CMake, prefer the exported `threadpool::threadpool` target,
which also propagates the threads dependency.

**`add_subdirectory`:**

```cmake
add_subdirectory(third_party/threadpool)
target_link_libraries(my_app PRIVATE threadpool::threadpool)
```

**`FetchContent`:**

```cmake
include(FetchContent)
FetchContent_Declare(
    threadpool
    GIT_REPOSITORY https://example.com/threadpool.git
    GIT_TAG v1.0.0)
FetchContent_MakeAvailable(threadpool)
target_link_libraries(my_app PRIVATE threadpool::threadpool)
```

## License

Released under the [MIT License](LICENSE). Copyright (c) 2026 kashifdev96-ops.
