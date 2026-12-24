#include "StartMenuLink.h"
#include "Shared.h"
#include <cwchar>

namespace
{
HANDLE StartProcess;
HANDLE StartWait;
HWND NotifyWindow;
UINT NotifyMessage;

void CALLBACK OnStartExit(PVOID, BOOLEAN)
{
    PostMessageW(NotifyWindow, NotifyMessage, 0, 0);
}

bool IsStartProcess(HANDLE Process)
{
    wchar_t Path[MAX_PATH] = L"";
    DWORD Length = MAX_PATH;
    if (!QueryFullProcessImageNameW(Process, 0, Path, &Length)) return false;
    const wchar_t* Name = wcsrchr(Path, L'\\');
    return Name && _wcsicmp(Name + 1, L"StartMenuExperienceHost.exe") == 0;
}
}

bool ConnectStartMenu(HMODULE Module, HWND Owner, UINT ExitMessage)
{
    if (StartWait) UnregisterWait(StartWait);
    if (StartProcess) CloseHandle(StartProcess);
    StartWait = nullptr;
    StartProcess = nullptr;

    HWND Window = nullptr;
    DWORD Thread = 0;
    while ((Window = FindWindowExW(nullptr, Window, L"Windows.UI.Core.CoreWindow", nullptr)) != nullptr)
    {
        DWORD ProcessId = 0;
        Thread = GetWindowThreadProcessId(Window, &ProcessId);
        StartProcess = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, ProcessId);
        if (StartProcess && IsStartProcess(StartProcess)) break;
        if (StartProcess) CloseHandle(StartProcess);
        StartProcess = nullptr;
    }
    auto Procedure = reinterpret_cast<HOOKPROC>(GetProcAddress(Module, "StartHookProc"));
    if (!Window || !Procedure) return false;

    HHOOK Hook = SetWindowsHookExW(WH_CALLWNDPROC, Procedure, Module, Thread);
    if (!Hook) return false;
    DWORD_PTR Result;
    const LRESULT Sent = SendMessageTimeoutW(Window, RegisterWindowMessageW(CommandMessageName), 0, 0, SMTO_ABORTIFHUNG, 3000, &Result);
    UnhookWindowsHookEx(Hook);
    if (!Sent) return false;

    NotifyWindow = Owner;
    NotifyMessage = ExitMessage;
    RegisterWaitForSingleObject(&StartWait, StartProcess, OnStartExit, nullptr, INFINITE, WT_EXECUTEONLYONCE);
    return true;
}
