#ifndef THREAD_POOL_H
#define THREAD_POOL_H

#include <thread>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <future>
#include <mutex>
#include <vector>

class ThreadPool {
public:
    using Task = std::packaged_task<void()>;

    ThreadPool(std::size_t workerCount, std::size_t queueCapacity);
    ~ThreadPool();

    ThreadPool(const ThreadPool&) = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;
    ThreadPool(ThreadPool&&) = delete;
    ThreadPool& operator=(ThreadPool&&) = delete;

    [[nodiscard]] bool trySubmit(Task& task);
    void waitIdle();

private:
    std::vector<std::thread> workers_;
    std::deque<Task> tasks_;
    std::mutex mutex_;
    std::condition_variable workAvailable_;
    std::condition_variable idle_;
    bool accepting_ = true;
    std::size_t activeWorkers_ = 0;
    std::size_t queueCapacity_;

    void workerLoop();
};


#endif