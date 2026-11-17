#include "thread_pool.hpp"
#include <mutex>
#include <stdexcept>
#include <utility>

ThreadPool::ThreadPool(std::size_t workerCount, std::size_t queueCapacity) : queueCapacity_(queueCapacity) {
    if (workerCount < 1) {
        throw std::invalid_argument("workerCount should be greater than 0");
    }
    if (queueCapacity < 1) {
        throw std::invalid_argument("queueCapacity should be greater than 0");
    }

    workers_.reserve(workerCount);
    for (size_t i=0 ; i<workerCount ; ++i) {
        try {
            workers_.emplace_back([this] {
                workerLoop();
            });
        } catch (...) {
            {
                std::lock_guard<std::mutex> lock(mutex_);
                accepting_ = false;
            }

            workAvailable_.notify_all();
            for (auto& t: workers_) {
                t.join();
            }

            throw;
        }
    }
}

ThreadPool::~ThreadPool() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        accepting_ = false;
    }

    workAvailable_.notify_all();
    for (auto& worker: workers_) {
        worker.join();
    }
}

[[nodiscard]]
bool ThreadPool::trySubmit(Task &task) {
    if (!task.valid()) {
        return false;
    }

    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (tasks_.size() >= queueCapacity_ || !accepting_) {
            return false;
        }
        tasks_.push_back(std::move(task));
    }

    workAvailable_.notify_one();
    return true;
}

void ThreadPool::workerLoop() {
    while (true) {
        {
            Task task;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                workAvailable_.wait(lock, [this] {
                    return !accepting_ || !tasks_.empty();
                });
                if (!accepting_ && tasks_.empty()) {
                    return;
                }

                task = std::move(tasks_.front());
                tasks_.pop_front();
                ++activeWorkers_;
            }
            task();
        }

        bool becameIdle = false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            --activeWorkers_;
            becameIdle = tasks_.empty() && activeWorkers_ == 0;
        }
        if (becameIdle) {
            idle_.notify_all();
        }
    }
}

void ThreadPool::waitIdle() {
    std::unique_lock<std::mutex> lock(mutex_);
    idle_.wait(lock, [this] {
        return tasks_.empty() && activeWorkers_ == 0;
    });
}

