#pragma once

#include <functional>

namespace hdrgm {

// Must be called at least once from the host's main GUI thread (e.g. inside changedParam).
// On Windows, lazily creates a process-wide HWND_MESSAGE window on that GUI thread.
// On macOS, no-op (Grand Central Dispatch main queue is always available).
void ensureMainThreadDispatcher();

// Non-blocking: posts a callback to execute asynchronously on the host's main GUI thread.
// Safe to call from OFX render threads or background worker threads.
void postToMainThread(std::function<void()> fn);

}  // namespace hdrgm
