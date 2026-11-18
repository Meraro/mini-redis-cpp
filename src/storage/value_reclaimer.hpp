#ifndef V_RECLAIMER_H
#define V_RECLAIMER_H

#include "concurrency/thread_pool.hpp"
#include "storage/redis_value.hpp"
#include <cstddef>
#include <memory>


enum class ReclaimMode { Sync, Async };

struct ReclaimOptions {
    ReclaimMode mode = ReclaimMode::Sync;
    std::size_t workerCount = 1;
    std::size_t queueCapacity = 1024;
};

class ValueReclaimer {
public:
    explicit ValueReclaimer(ReclaimOptions options = {});
    ~ValueReclaimer();

    ValueReclaimer(const ValueReclaimer&) = delete;
    ValueReclaimer& operator=(const ValueReclaimer&) = delete;
    ValueReclaimer(ValueReclaimer&&) = delete;
    ValueReclaimer& operator=(ValueReclaimer&&) = delete;

    void reclaim(RedisValue value);
    void waitIdle();
private:
    ReclaimMode mode_;
    std::unique_ptr<ThreadPool> pool_;
    std::size_t asyncThreshold_ = 1024;
};


#endif