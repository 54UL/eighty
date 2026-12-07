#pragma once

#include <thread>
#include <mutex>
#include <condition_variable>
#include <queue>
#include <functional>
#include <future>
#include <vector>
#include <type_traits>
#include <stdexcept>

namespace eighty
{

    // Fixed-size thread pool with FIFO task queue.
    // On destruction, remaining queued tasks are drained before worker threads exit.
    class ThreadPool
    {
    public:
        explicit ThreadPool(size_t numThreads)
        {
            workers_.reserve(numThreads);
            for (size_t i = 0; i < numThreads; ++i)
            {
                workers_.emplace_back([this] {
                    for (;;)
                    {
                        std::function<void()> task;
                        {
                            std::unique_lock<std::mutex> lock(mutex_);
                            cv_.wait(lock, [this] { return stop_ || !tasks_.empty(); });
                            if (stop_ && tasks_.empty())
                                return;
                            task = std::move(tasks_.front());
                            tasks_.pop();
                        }
                        task();
                    }
                });
            }
        }

        ~ThreadPool()
        {
            {
                std::lock_guard<std::mutex> lock(mutex_);
                stop_ = true;
            }
            cv_.notify_all();
            for (auto& w : workers_)
                w.join();
        }

        ThreadPool(const ThreadPool&)            = delete;
        ThreadPool& operator=(const ThreadPool&) = delete;
        ThreadPool(ThreadPool&&)                 = delete;
        ThreadPool& operator=(ThreadPool&&)      = delete;

        // Enqueue a callable with arguments. Returns a future for the result.
        // Throws std::runtime_error if the pool has been stopped.
        template <class F, class... Args>
        auto Enqueue(F&& f, Args&&... args) -> std::future<std::invoke_result_t<F, Args...>>
        {
            using R = std::invoke_result_t<F, Args...>;

            auto task = std::make_shared<std::packaged_task<R()>>(
                [fn = std::forward<F>(f),
                 tup = std::make_tuple(std::forward<Args>(args)...)]() mutable -> R {
                    return std::apply(std::move(fn), std::move(tup));
                }
            );

            auto future = task->get_future();
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (stop_)
                    throw std::runtime_error("Enqueue on stopped ThreadPool");
                tasks_.emplace([t = std::move(task)]() { (*t)(); });
            }
            cv_.notify_one();
            return future;
        }

        // Enqueue a no-arg callable without throwing. Returns false if pool is stopped.
        template <class F>
        bool TryEnqueue(F&& fn)
        {
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (stop_) return false;
                tasks_.emplace(std::forward<F>(fn));
            }
            cv_.notify_one();
            return true;
        }

        size_t PendingCount() const
        {
            std::lock_guard<std::mutex> lock(mutex_);
            return tasks_.size();
        }

        // Number of worker threads (fixed at construction).
        size_t Size() const { return workers_.size(); }

    private:
        std::vector<std::thread>              workers_;
        std::queue<std::function<void()>>     tasks_;
        mutable std::mutex                    mutex_;
        std::condition_variable               cv_;
        bool                                  stop_ = false;
    };

} // namespace eighty
