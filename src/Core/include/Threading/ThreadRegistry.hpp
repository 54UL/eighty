#pragma once

#include <Threading/WorkerThread.hpp>
#include <Threading/ThreadPool.hpp>

#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>
#include <future>
#include <exception>
#include <spdlog/spdlog.h>

namespace eighty
{
    // Central owner of all engine threads.
    //
    // Every thread the engine creates — persistent workers AND one-shot pool
    // tasks — goes through this class.  This gives a single place to:
    //   - query what threads exist and their state (for the debugger UI)
    //   - shut everything down cleanly on exit
    //   - prevent runaway thread creation by future systems
    //
    // Two flavours of concurrency:
    //   1. Named WorkerThreads  — long-lived loops (capture, network, etc.)
    //   2. Pool tasks           — fire-and-forget via Submit() -> std::future
    //                             (encode, decode, HTTP, AI calls)
    class ThreadRegistry
    {
    public:
        // poolSize = number of general-purpose worker threads in the pool.
        // Default: hardware threads minus 2 (main + render), minimum 2.
        explicit ThreadRegistry(size_t poolSize = 0)
            : poolThreadCount_(poolSize > 0
                               ? poolSize
                               : std::max<size_t>(2, std::thread::hardware_concurrency() > 2
                                                       ? std::thread::hardware_concurrency() - 2
                                                       : 2))
            , taskPool_(poolThreadCount_)
        {
            spdlog::info("[ThreadRegistry] Pool created with {} threads (hw: {})",
                         poolThreadCount_, std::thread::hardware_concurrency());
        }

        ~ThreadRegistry() { Shutdown(); }

        ThreadRegistry(const ThreadRegistry&)            = delete;
        ThreadRegistry& operator=(const ThreadRegistry&) = delete;
        ThreadRegistry(ThreadRegistry&&)                 = delete;
        ThreadRegistry& operator=(ThreadRegistry&&)      = delete;


        // ----- Named workers -----

        // Create a named worker thread.  Returns a reference to the new worker.
        // If a worker with this name already exists, returns the existing one.
        // Caller is responsible for calling worker.Start(fn) when ready.
        WorkerThread& CreateWorker(const std::string& name)
        {
            std::lock_guard<std::mutex> lock(mutex_);
            auto [it, inserted] = workers_.emplace(
                name, std::make_unique<WorkerThread>(name));
            if (!inserted)
                spdlog::warn("[ThreadRegistry] Worker '{}' already exists — returning existing", name);
            return *it->second;
        }

        // Get a worker by name.  Returns nullptr if not found.
        WorkerThread* GetWorker(const std::string& name)
        {
            std::lock_guard<std::mutex> lock(mutex_);
            auto it = workers_.find(name);
            return (it != workers_.end()) ? it->second.get() : nullptr;
        }

        // Create AND start a named worker in one step.
        // Returns a reference to the worker.  If the name already exists
        // and is in a restartable state (Stopped), it's restarted with the new fn.
        WorkerThread& StartWorker(const std::string& name, std::function<void()> fn)
        {
            auto& w = CreateWorker(name);
            w.Start(std::move(fn));
            return w;
        }

        // Stop and remove a named worker.  Returns true if it existed.
        // Stops the worker outside the lock to avoid deadlock.
        bool RemoveWorker(const std::string& name)
        {
            std::unique_ptr<WorkerThread> worker;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                auto it = workers_.find(name);
                if (it == workers_.end()) return false;
                worker = std::move(it->second);
                workers_.erase(it);
            }
            if (worker->GetState() == WorkerThread::State::Running)
                worker->Stop();
            return true;
        }


        // ----- Pool tasks -----

        // Submit a task to the thread pool and return a future for the result.
        // Throws std::runtime_error if the pool has been stopped.
        template <class F, class... Args>
        auto Submit(F&& f, Args&&... args)
        {
            return taskPool_.Enqueue(std::forward<F>(f), std::forward<Args>(args)...);
        }

        // Submit a no-arg task without throwing if the pool is shutting down.
        // Returns true if the task was accepted.
        template <class F>
        bool TrySubmit(F&& f)
        {
            return taskPool_.TryEnqueue(std::forward<F>(f));
        }


        // ----- Parallel loops -----

        // Split [0, count) into chunks across pool threads and run fn(begin, end)
        // on each chunk.  Blocks until all chunks complete.
        // Falls back to single-threaded if count is below minPerThread.
        //
        // Exception safe: if any chunk throws, all pool chunks are waited on
        // before rethrowing (pool tasks capture fn by reference — they must
        // complete before fn's captured data goes out of scope).
        template <typename Fn>
        void ParallelFor(size_t count, Fn&& fn, size_t minPerThread = 64)
        {
            if (count == 0) return;

            const size_t numChunks = (count >= minPerThread && poolThreadCount_ > 1)
                                   ? std::min(poolThreadCount_, (count + minPerThread - 1) / minPerThread)
                                   : 1;

            if (numChunks <= 1)
            {
                fn(size_t(0), count);
                return;
            }

            const size_t chunkSize = (count + numChunks - 1) / numChunks;
            std::vector<std::future<void>> futures;
            futures.reserve(numChunks - 1);

            // Submit N-1 chunks to pool, run last chunk on caller's thread.
            for (size_t c = 0; c < numChunks - 1; ++c)
            {
                const size_t begin = c * chunkSize;
                const size_t end   = std::min(begin + chunkSize, count);
                futures.push_back(taskPool_.Enqueue([&fn, begin, end]() {
                    fn(begin, end);
                }));
            }

            // Last chunk runs on the calling thread.
            std::exception_ptr callerEx;
            {
                const size_t begin = (numChunks - 1) * chunkSize;
                try { fn(begin, count); }
                catch (...) { callerEx = std::current_exception(); }
            }

            // Always wait for pool chunks before returning — they hold
            // references to fn and its captured data on the caller's stack.
            std::exception_ptr poolEx;
            for (auto& f : futures)
            {
                try { f.get(); }
                catch (...) { if (!poolEx) poolEx = std::current_exception(); }
            }

            if (callerEx) std::rethrow_exception(callerEx);
            if (poolEx)   std::rethrow_exception(poolEx);
        }


        // ----- Diagnostics -----

        struct ThreadInfo
        {
            std::string          name;
            WorkerThread::State  state;
            float                lastDurationMs;
            size_t               iterations;
        };

        // Snapshot of all managed worker threads.
        std::vector<ThreadInfo> GetStatus() const
        {
            std::lock_guard<std::mutex> lock(mutex_);
            std::vector<ThreadInfo> result;
            result.reserve(workers_.size());
            for (const auto& [name, w] : workers_)
            {
                result.push_back({
                    name,
                    w->GetState(),
                    w->GetLastDurationMs(),
                    w->GetIterationCount()
                });
            }
            return result;
        }

        size_t GetPoolSize()         const { return poolThreadCount_; }
        size_t GetPoolPendingCount() const { return taskPool_.PendingCount(); }
        size_t GetWorkerCount()      const
        {
            std::lock_guard<std::mutex> lock(mutex_);
            return workers_.size();
        }


        // ----- Lifecycle -----

        void Shutdown()
        {
            // Move workers out of the map, then stop them WITHOUT holding the
            // lock.  This prevents deadlock if a worker's function calls
            // GetWorker/CreateWorker/GetStatus during the join.
            decltype(workers_) toStop;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                toStop = std::move(workers_);
            }
            for (auto& [name, w] : toStop)
            {
                if (w->GetState() == WorkerThread::State::Running)
                {
                    spdlog::info("[ThreadRegistry] Stopping worker '{}'", name);
                    w->Stop();
                }
            }
            // Workers are destroyed when toStop goes out of scope.
            // ThreadPool destructor (runs after this object is destroyed)
            // drains remaining pool tasks and joins pool threads.
        }

    private:
        mutable std::mutex mutex_;
        std::unordered_map<std::string, std::unique_ptr<WorkerThread>> workers_;

        // poolThreadCount_ must be declared BEFORE taskPool_ because member
        // initializers run in declaration order and taskPool_ uses it.
        size_t     poolThreadCount_;
        ThreadPool taskPool_;
    };

} // namespace eighty
