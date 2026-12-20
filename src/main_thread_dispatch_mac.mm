#include "main_thread_dispatch.h"

#ifdef __APPLE__

#import <dispatch/dispatch.h>

#include <memory>

namespace hdrgm {
namespace {

dispatch_source_t gPollTimer = nil;

}  // namespace

void ensureMainThreadDispatcher() {
    // GCD main queue is always available on macOS.
}

void tryEnsureMainThreadDispatcherIfGuiThread() {
    // GCD main queue is always available on macOS.
}

void postToMainThread(std::function<void()> fn) {
    if (!fn) return;
    auto sharedFn = std::make_shared<std::function<void()>>(std::move(fn));
    dispatch_async(dispatch_get_main_queue(), ^{
        if (sharedFn && *sharedFn) {
            (*sharedFn)();
        }
    });
}

void setMainThreadPollCallback(std::function<void()> fn, unsigned int intervalMs) {
    auto sharedFn = fn ? std::make_shared<std::function<void()>>(std::move(fn)) : nullptr;
    dispatch_async(dispatch_get_main_queue(), ^{
        if (gPollTimer) {
            dispatch_source_cancel(gPollTimer);
            gPollTimer = nil;
        }
        if (!sharedFn || intervalMs == 0) {
            return;
        }
        dispatch_source_t timer =
            dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, dispatch_get_main_queue());
        if (!timer) {
            return;
        }
        const uint64_t intervalNs = static_cast<uint64_t>(intervalMs) * NSEC_PER_MSEC;
        dispatch_source_set_timer(
            timer,
            dispatch_time(DISPATCH_TIME_NOW, static_cast<int64_t>(intervalNs)),
            intervalNs,
            intervalNs / 4);
        dispatch_source_set_event_handler(timer, ^{
            if (sharedFn && *sharedFn) {
                (*sharedFn)();
            }
        });
        gPollTimer = timer;
        dispatch_resume(timer);
    });
}

}  // namespace hdrgm

#endif  // __APPLE__
