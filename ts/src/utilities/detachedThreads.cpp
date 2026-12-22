#include "utilities/detachedThreads.hpp"
#include <Windows.h>
#include <atomic>
#include <cstring>
#include <memory>
#include <thread>

namespace {
    struct DetachedTask {
        std::function<void()> function;
        HMODULE module;
    };

    //Detached threads still running, see waitForDetachedThreads
    std::atomic<int> detachedThreadsRunning = 0;

    DWORD WINAPI detachedThreadProc(LPVOID parameter) {
        HMODULE module;
        {
            const std::unique_ptr<DetachedTask> task(static_cast<DetachedTask*>(parameter));
            module = task->module;
            try {
                task->function();
            } catch (...) {}
        } //Everything of ours is destroyed before the module reference is dropped
        --detachedThreadsRunning; //Our module reference is still held until FreeLibraryAndExitThread
        //Doesn't return into the (possibly unloaded) module
        FreeLibraryAndExitThread(module, 0);
    }
}

bool waitForDetachedThreads(std::chrono::milliseconds timeout) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (detachedThreadsRunning > 0) {
        if (std::chrono::steady_clock::now() >= deadline)
            return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return true;
}

void showMessageBoxDetached(std::string_view text, std::string_view caption, unsigned int style) {
    using MessageBoxIndirectFn = int (WINAPI*)(const MSGBOXPARAMSA*);
    static const auto messageBoxIndirect = reinterpret_cast<MessageBoxIndirectFn>(
        GetProcAddress(GetModuleHandleW(L"user32.dll"), "MessageBoxIndirectA"));
    if (!messageBoxIndirect) return;
    //One heap block holding the parameters and both strings. It is intentionally never freed: the thread runs only
    //user32 code and can't free it, and a few bytes per (rare) message box don't matter.
    const size_t size = sizeof(MSGBOXPARAMSA) + text.size() + 1 + caption.size() + 1;
    auto* block = static_cast<char*>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size));
    if (!block) return;
    auto* params = reinterpret_cast<MSGBOXPARAMSA*>(block);
    char* textCopy = block + sizeof(MSGBOXPARAMSA);
    char* captionCopy = textCopy + text.size() + 1;
    memcpy(textCopy, text.data(), text.size());
    memcpy(captionCopy, caption.data(), caption.size());
    params->cbSize = sizeof(MSGBOXPARAMSA);
    params->lpszText = textCopy;
    params->lpszCaption = captionCopy;
    params->dwStyle = style;
    //MessageBoxIndirectA has the thread start routine's calling convention: WINAPI, one pointer argument
    const HANDLE thread = CreateThread(nullptr, 0, reinterpret_cast<LPTHREAD_START_ROUTINE>(messageBoxIndirect), params, 0, nullptr);
    if (!thread) {
        HeapFree(GetProcessHeap(), 0, block);
        return;
    }
    CloseHandle(thread);
}

void runDetached(std::function<void()> function) {
    HMODULE module = nullptr;
    //Takes a reference on our own DLL, so it stays loaded while the thread runs
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&detachedThreadProc), &module))
        return;
    auto task = std::make_unique<DetachedTask>(DetachedTask{ std::move(function), module });
    ++detachedThreadsRunning;
    const HANDLE thread = CreateThread(nullptr, 0, &detachedThreadProc, task.get(), 0, nullptr);
    if (!thread) {
        --detachedThreadsRunning;
        FreeLibrary(module);
        return;
    }
    task.release(); //Owned by the thread now
    CloseHandle(thread);
}
