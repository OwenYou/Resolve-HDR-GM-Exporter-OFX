#pragma once

#include <functional>

namespace hdrgm {

// Must be called at least once from the host's main GUI thread (e.g. inside changedParam / changedClip).
// On Windows, lazily creates a process-wide HWND_MESSAGE window on that GUI thread.
// On macOS, no-op (Grand Central Dispatch main queue is always available).
void ensureMainThreadDispatcher();

// Safe variant callable from any OFX action (e.g. createInstance / getClipPreferences):
// on Windows, initializes the dispatcher only if the current thread already owns GUI windows
// (i.e. is the host's real main UI thread, never an OFX worker thread).
void tryEnsureMainThreadDispatcherIfGuiThread();

// Non-blocking: posts a callback to execute asynchronously on the host's main GUI thread.
// Safe to call from OFX render threads or background worker threads.
void postToMainThread(std::function<void()> fn);

// Register or clear a lightweight periodic callback executed on the host's main GUI thread.
// Passing an empty std::function or intervalMs == 0 stops the timer.
void setMainThreadPollCallback(std::function<void()> fn, unsigned int intervalMs);

}  // namespace hdrgm
