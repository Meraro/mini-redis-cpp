#include "value_reclaimer.hpp"
#include "concurrency/thread_pool.hpp"
#include <utility>
#include <memory>
#include <new>
#include <stdexcept>

ValueReclaimer::ValueReclaimer(ReclaimOptions options) {
    // Sync Mode
    if (options.mode == ReclaimMode::Sync) {
        mode_ = ReclaimMode::Sync;
        return;
    }
    // Async Mode
    else if (options.mode == ReclaimMode::Async) {
        mode_ = ReclaimMode::Async;
        pool_ = std::make_unique<ThreadPool>(
            options.workerCount,
            options.queueCapacity
        );
    }
    // Not Implemented
    else {
        throw std::invalid_argument("ValueReclaimer::Not Implemented Reclaim Mode");
    }
}

ValueReclaimer::~ValueReclaimer() = default;

void ValueReclaimer::reclaim(RedisValue value) {
    if (mode_ == ReclaimMode::Sync) {
        return;
    }
    const auto* set = std::get_if<SortedSet>(&value.data);
    if (!set || set->size() < asyncThreshold_) {
        return;
    }
    // Async Mode
    /* Detailed Version */
    // struct Cleanup {
    //     RedisValue owned;
    //     void operator()() {}
    // };
    // Cleanup cleanup{ std::move(value) };
    // ThreadPool::Task task(std::move(cleanup));

    /* Easy Version */
    auto cleanup = [owned = std::move(value)]() {};
    ThreadPool::Task task;
    try {
        task = ThreadPool::Task(std::move(cleanup));
    } catch (const std::bad_alloc&) {
        return;
    }

    bool submitted = false;
    try {
        submitted = pool_->trySubmit(task);
    } catch (const std::bad_alloc&) {
        // The caller still owns task; fall back to synchronous cleanup below.
    }

    if (!submitted) {
        task();
    }
}

void ValueReclaimer::waitIdle() {
    if (mode_ == ReclaimMode::Sync) {
        return;
    }
    pool_->waitIdle();
}
