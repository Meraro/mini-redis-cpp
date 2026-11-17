#include "value_reclaimer.hpp"

ValueReclaimer::ValueReclaimer(ReclaimOptions options) {
    if (options.mode == ReclaimMode::Sync) {
        // Sync Mode
    } else {
        // todo
    }
}

void ValueReclaimer::reclaim(RedisValue value) {
    // TODO
}

void ValueReclaimer::waitIdle() {
    // TODO
}