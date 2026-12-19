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
constexpr const wchar_t* kMsgWindowClass = i18n::kDispatchWindowClass;

std::mutex gMutex;
std::deque<std::function<void()>> gQueue;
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

LRESULT CALLBACK dispatchWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == kMsgRunTasks) {
        drainQueue();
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

}  // namespace

void ensureMainThreadDispatcher() {
    if (gHwnd.load(std::memory_order_acquire) != nullptr) {
        return;
    }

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

    HWND hwnd = CreateWindowExW(
        0, kMsgWindowClass, L"", 0,
        0, 0, 0, 0,
        HWND_MESSAGE, nullptr, hInst, nullptr);
    if (hwnd) {
        gMainThreadId.store(GetCurrentThreadId(), std::memory_order_release);
        gHwnd.store(hwnd, std::memory_order_release);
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

}  // namespace hdrgm

#endif  // _WIN32
