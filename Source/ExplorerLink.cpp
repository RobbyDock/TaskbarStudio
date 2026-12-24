#include "ExplorerLink.h"
#include <mmsystem.h>
#include <tlhelp32.h>
#include <thread>

namespace
{
constexpr wchar_t TaskbarClass[] = L"Shell_TrayWnd";
constexpr ULONGLONG FastPeriod = 20000;
constexpr DWORD SettlePeriod = 3000;
std::wstring FindModule(DWORD Process, const wchar_t* Name)
{
    std::wstring Path;
    HANDLE Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, Process);
    if (Snapshot == INVALID_HANDLE_VALUE) return Path;
    MODULEENTRY32W Entry = { sizeof(Entry) };
    for (BOOL More = Module32FirstW(Snapshot, &Entry); More && Path.empty(); More = Module32NextW(Snapshot, &Entry))
    {
        if (_wcsicmp(Entry.szModule, Name) == 0) Path = Entry.szExePath;
    }
    CloseHandle(Snapshot);
    return Path;
}

// Explorer creates the other taskbars a moment after the main one, so the wait must be short.
HWND WaitForTaskbar()
{
    timeBeginPeriod(1);
    const ULONGLONG Start = GetTickCount64();
    HWND Taskbar = nullptr;
    while ((Taskbar = FindWindowW(TaskbarClass, nullptr)) == nullptr) Sleep(GetTickCount64() - Start < FastPeriod ? 1 : 10);
    timeEndPeriod(1);
    return Taskbar;
}
}
TaskbarModules FindTaskbarModules()
{
    TaskbarModules Modules;
    DWORD Process = 0;
    if (HWND Taskbar = FindWindowW(TaskbarClass, nullptr))
    {
        GetWindowThreadProcessId(Taskbar, &Process);
        Modules.Taskbar = FindModule(Process, L"Taskbar.dll");
        Modules.View = FindModule(Process, L"Taskbar.View.dll");
    }
    wchar_t Folder[MAX_PATH] = L"";
    GetWindowsDirectoryW(Folder, ARRAYSIZE(Folder));
    if (Modules.Taskbar.empty()) Modules.Taskbar = std::wstring(Folder) + L"\\System32\\Taskbar.dll";
    if (Modules.View.empty()) Modules.View = std::wstring(Folder) + L"\\SystemApps\\MicrosoftWindows.Client.Core_cw5n1h2txyewy\\Taskbar.View.dll";
    return Modules;
}

HookStatus SendToExplorer(HMODULE Module, HWND Taskbar, SharedState& Shared)
{
    auto Procedure = reinterpret_cast<HOOKPROC>(GetProcAddress(Module, "TaskbarHookProc"));
    const DWORD Thread = GetWindowThreadProcessId(Taskbar, nullptr);
    HHOOK Hook = Procedure && Thread ? SetWindowsHookExW(WH_CALLWNDPROC, Procedure, Module, Thread) : nullptr;
    if (!Hook) return HookStatus::HookFailed;

    InterlockedExchange(&Shared.Status, static_cast<LONG>(HookStatus::NoReply));
    DWORD_PTR Result;
    SendMessageTimeoutW(Taskbar, RegisterWindowMessageW(CommandMessageName), 0, 0, SMTO_ABORTIFHUNG, 10000, &Result);
    UnhookWindowsHookEx(Hook);
    return static_cast<HookStatus>(InterlockedCompareExchange(&Shared.Status, 0, 0));
}

void WatchExplorer(HMODULE Module, HWND Owner, UINT Message)
{
    auto Procedure = reinterpret_cast<HOOKPROC>(GetProcAddress(Module, "TaskbarStartProc"));
    if (!Procedure) return;
    std::thread([=]
    {
        for (bool First = true;; First = false)
        {
            HWND Taskbar = FindWindowW(TaskbarClass, nullptr);
            if (!Taskbar || !First)
            {
                Taskbar = WaitForTaskbar();
                if (HHOOK Hook = SetWindowsHookExW(WH_CBT, Procedure, Module, GetWindowThreadProcessId(Taskbar, nullptr)))
                {
                    Sleep(SettlePeriod);
                    UnhookWindowsHookEx(Hook);
                }
                PostMessageW(Owner, Message, 1, 0);
            }
            DWORD Process = 0;
            GetWindowThreadProcessId(Taskbar, &Process);
            if (HANDLE Explorer = OpenProcess(SYNCHRONIZE, FALSE, Process))
            {
                WaitForSingleObject(Explorer, INFINITE);
                CloseHandle(Explorer);
                PostMessageW(Owner, Message, 0, 0);
            }
        }    }).detach();
}
