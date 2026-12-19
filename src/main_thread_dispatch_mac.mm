#include "main_thread_dispatch.h"

#ifdef __APPLE__

#import <dispatch/dispatch.h>

#include <memory>

namespace hdrgm {

void ensureMainThreadDispatcher() {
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

}  // namespace hdrgm

#endif  // __APPLE__
