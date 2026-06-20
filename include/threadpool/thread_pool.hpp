// SPDX-License-Identifier: MIT
//
// threadpool/thread_pool.hpp
//
// A small, header-only, modern C++17 thread pool.
//
// Design goals:
//   * Fixed number of worker threads created up-front (no thread churn).
//   * submit() accepts any callable plus its arguments (perfect forwarded)
//     and returns a std::future<R> carrying the result -- or any exception
//     the task throws.
//   * A single work queue guarded by a mutex and a condition variable.
//   * RAII: the destructor performs a graceful shutdown that drains all
//     queued work, then joins every worker. shutdown() may also be called
//     explicitly; it is idempotent and safe to call from any thread.
//   * Exception safe and deadlock free: workers block on a precise predicate
//     and are woken on both new work and shutdown.
//
// The class itself is not a template; only submit() is templated, so the
// pool can be stored in containers, passed by reference, and shared freely.
//
#ifndef THREADPOOL_THREAD_POOL_HPP
#define THREADPOOL_THREAD_POOL_HPP

#include <condition_variable>
#include <cstddef>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <queue>
#include <stdexcept>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

namespace tp {

/// A fixed-size pool of worker threads that execute submitted tasks.
///
/// The pool is neither copyable nor movable: worker threads capture a stable
/// `this` pointer, so the object must keep a fixed address for its lifetime.
class ThreadPool {
public:
    /// Construct a pool with `thread_count` worker threads.
    ///
    /// If `thread_count` is 0 the value of std::thread::hardware_concurrency()
    /// is used; should that report 0 (it is allowed to) a single worker is
    /// created so the pool is always able to make progress.
    explicit ThreadPool(std::size_t thread_count = 0) {
        if (thread_count == 0) {
            thread_count = std::thread::hardware_concurrency();
        }
        if (thread_count == 0) {
            thread_count = 1;
        }

        workers_.reserve(thread_count);
        try {
            for (std::size_t i = 0; i < thread_count; ++i) {
                workers_.emplace_back([this] { worker_loop(); });
            }
        } catch (...) {
            // If we fail partway through spawning workers, tear down cleanly
            // so the partially-constructed pool does not leak running threads.
            shutdown();
            throw;
        }
    }

    /// Destructor: drains all outstanding work, then joins every worker.
    ~ThreadPool() { shutdown(); }

    ThreadPool(const ThreadPool&) = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;
    ThreadPool(ThreadPool&&) = delete;
    ThreadPool& operator=(ThreadPool&&) = delete;

    /// Submit a callable for execution and obtain a future for its result.
    ///
    /// The callable `f` is invoked as `f(args...)` on some worker thread. The
    /// arguments are decay-copied into the task (the standard std::async /
    /// std::thread convention) so the call is safe even after `submit` returns
    /// and any caller-side temporaries are gone.
    ///
    /// The returned std::future<R> (where R is the callable's result type)
    /// becomes ready when the task completes. If the task throws, the
    /// exception is stored in the shared state and re-thrown from
    /// future::get().
    ///
    /// Throws std::runtime_error if the pool has already been shut down.
    template <class F, class... Args>
    auto submit(F&& f, Args&&... args)
        -> std::future<std::invoke_result_t<F, Args...>> {
        using return_type = std::invoke_result_t<F, Args...>;

        // Bind the callable and its arguments into a nullary invocation.
        // packaged_task captures both the work and the promise/future pairing,
        // and routes any thrown exception into the future automatically.
        auto bound = std::bind(std::forward<F>(f), std::forward<Args>(args)...);
        auto task = std::make_shared<std::packaged_task<return_type()>>(
            std::move(bound));

        std::future<return_type> result = task->get_future();

        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (stopping_) {
                throw std::runtime_error(
                    "tp::ThreadPool::submit called after shutdown");
            }
            // Wrap the typed packaged_task in a type-erased nullary functor.
            // The shared_ptr keeps the task alive until the worker runs it.
            tasks_.emplace([task] { (*task)(); });
        }
        condition_.notify_one();
        return result;
    }

    /// Begin a graceful shutdown. Tasks already in the queue are allowed to
    /// run to completion; the workers then exit and are joined. After this
    /// call returns, every worker thread has finished.
    ///
    /// Idempotent: calling it more than once (including from the destructor
    /// after an explicit call) is a no-op. Must not be called from inside a
    /// task running on this pool -- that would make a worker try to join
    /// itself.
    void shutdown() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (stopping_) {
                return;
            }
            stopping_ = true;
        }
        condition_.notify_all();
        for (std::thread& worker : workers_) {
            if (worker.joinable()) {
                worker.join();
            }
        }
    }

    /// Number of worker threads in the pool.
    std::size_t size() const noexcept { return workers_.size(); }

    /// Number of tasks currently waiting in the queue (not yet picked up by a
    /// worker). This is a transient snapshot, useful for tests and metrics.
    std::size_t pending() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return tasks_.size();
    }

private:
    /// The loop run by every worker thread.
    void worker_loop() {
        for (;;) {
            std::function<void()> task;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                // Wake only when there is work to do, or when we are stopping.
                condition_.wait(lock, [this] {
                    return stopping_ || !tasks_.empty();
                });

                // Graceful drain: keep working until the queue is empty, even
                // once stopping_ is set. Only exit when stopping AND drained.
                if (stopping_ && tasks_.empty()) {
                    return;
                }

                task = std::move(tasks_.front());
                tasks_.pop();
            }
            // Run outside the lock so other workers can make progress. Any
            // exception is already captured by the packaged_task and surfaced
            // through the associated future, so it cannot escape here.
            task();
        }
    }

    mutable std::mutex mutex_;
    std::condition_variable condition_;
    std::queue<std::function<void()>> tasks_;
    std::vector<std::thread> workers_;
    bool stopping_ = false;
};

}  // namespace tp

#endif  // THREADPOOL_THREAD_POOL_HPP
