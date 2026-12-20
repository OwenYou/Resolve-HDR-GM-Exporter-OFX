#include "main_thread_dispatch.h"
#include "i18n.h"

#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <atomic>
#include <deque>
#include <mutex>

namespace hdrgm {
namespace {

constexpr UINT kMsgRunTasks = WM_APP + 0x42;
constexpr UINT kMsgUpdateTimer = WM_APP + 0x43;
constexpr UINT_PTR kTimerPollId = 1;
constexpr const wchar_t* kMsgWindowClass = i18n::kDispatchWindowClass;

std::mutex gMutex;
std::deque<std::function<void()>> gQueue;
std::function<void()> gPollCallback;
unsigned int gPollIntervalMs = 0;
std::atomic<HWND> gHwnd{nullptr};
std::atomic<DWORD> gMainThreadId{0};

void drainQueue() {
    std::deque<std::function<void()>> local;
    {
        std::lock_guard<std::mutex> lock(gMutex);
        local.swap(gQueue);
    }
    for (auto& fn : local) {
        if (fn) {
            fn();
        }
    }
}

void applyTimerStateOnGuiThread(HWND hwnd) {
    if (!hwnd) return;
    bool hasCallback = false;
    unsigned int intervalMs = 0;
    {
        std::lock_guard<std::mutex> lock(gMutex);
        hasCallback = static_cast<bool>(gPollCallback) && (gPollIntervalMs > 0);
        intervalMs = gPollIntervalMs;
    }
    if (hasCallback) {
        SetTimer(hwnd, kTimerPollId, intervalMs, nullptr);
    } else {
        KillTimer(hwnd, kTimerPollId);
    }
}

LRESULT CALLBACK dispatchWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == kMsgRunTasks) {
        drainQueue();
        return 0;
    }
    if (msg == kMsgUpdateTimer) {
        applyTimerStateOnGuiThread(hwnd);
        return 0;
    }
    if (msg == WM_TIMER && wParam == kTimerPollId) {
        std::function<void()> cb;
        {
            std::lock_guard<std::mutex> lock(gMutex);
            cb = gPollCallback;
        }
        if (cb) {
            cb();
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

HMODULE getCurrentModuleHandle() {
    HMODULE hMod = nullptr;
    GetModuleHandleExW(
        GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCWSTR>(&dispatchWndProc),
        &hMod);
    return hMod;
}

BOOL CALLBACK hasGuiWindowEnumProc(HWND /*hwnd*/, LPARAM lParam) {
    auto* found = reinterpret_cast<bool*>(lParam);
    *found = true;
    return FALSE;  // Stop on first owned window
}

bool currentThreadOwnsGuiWindow() {
    bool found = false;
    EnumThreadWindows(GetCurrentThreadId(), &hasGuiWindowEnumProc, reinterpret_cast<LPARAM>(&found));
    return found;
}

}  // namespace

void ensureMainThreadDispatcher() {
    if (gHwnd.load(std::memory_order_acquire) != nullptr) {
        return;
    }

    HWND created = nullptr;
    {
        std::lock_guard<std::mutex> lock(gMutex);
        if (gHwnd.load(std::memory_order_relaxed) != nullptr) {
            return;
        }

        HMODULE hInst = getCurrentModuleHandle();
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = &dispatchWndProc;
        wc.hInstance = hInst;
        wc.lpszClassName = kMsgWindowClass;
        RegisterClassExW(&wc);  // OK if already registered

        created = CreateWindowExW(
            0, kMsgWindowClass, L"", 0,
            0, 0, 0, 0,
            HWND_MESSAGE, nullptr, hInst, nullptr);
        if (created) {
            gMainThreadId.store(GetCurrentThreadId(), std::memory_order_release);
            gHwnd.store(created, std::memory_order_release);
        }
    }

    if (created) {
        applyTimerStateOnGuiThread(created);
    }
}

void tryEnsureMainThreadDispatcherIfGuiThread() {
    if (gHwnd.load(std::memory_order_acquire) != nullptr) {
        return;
    }
    if (currentThreadOwnsGuiWindow()) {
        ensureMainThreadDispatcher();
    }
}

void postToMainThread(std::function<void()> fn) {
    if (!fn) return;
    HWND hwnd = gHwnd.load(std::memory_order_acquire);
    if (!hwnd) {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(gMutex);
        gQueue.push_back(std::move(fn));
    }
    PostMessageW(hwnd, kMsgRunTasks, 0, 0);
}

void setMainThreadPollCallback(std::function<void()> fn, unsigned int intervalMs) {
    HWND hwnd = nullptr;
    {
        std::lock_guard<std::mutex> lock(gMutex);
        gPollCallback = std::move(fn);
        gPollIntervalMs = gPollCallback ? intervalMs : 0;
        hwnd = gHwnd.load(std::memory_order_acquire);
    }
    if (hwnd) {
        PostMessageW(hwnd, kMsgUpdateTimer, 0, 0);
    }
}

}  // namespace hdrgm

#endif  // _WIN32
