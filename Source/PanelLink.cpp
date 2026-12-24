#include "PanelLink.h"
#include "PanelEdge.h"
#include <map>
#include <string_view>

namespace
{
HMODULE AddOn;
// The connected threads. Windows removes a hook when its thread ends.
std::map<DWORD, HHOOK> Hooks;

bool IsCalendarProcess(DWORD Id)
{
    HANDLE Process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, Id);
    if (!Process) return false;
    wchar_t Path[MAX_PATH] = L"";
    DWORD Length = MAX_PATH;
    QueryFullProcessImageNameW(Process, 0, Path, &Length);
    CloseHandle(Process);
    return std::wstring_view(Path).ends_with(L"\\ShellExperienceHost.exe");
}

void Connect(HWND Window)
{
    wchar_t Name[64] = L"";
    GetClassNameW(Window, Name, ARRAYSIZE(Name));
    const bool Calendar = wcscmp(Name, CalendarClass) == 0;
    if (!Calendar && wcscmp(Name, QuickSettingsClass) != 0) return;

    DWORD Process = 0;
    const DWORD Thread = GetWindowThreadProcessId(Window, &Process);
    if (!Thread || Hooks.count(Thread) || (Calendar && !IsCalendarProcess(Process))) return;
    // The calendar sleeps while it is closed. The hook waits for its next message.
    const auto Procedure = reinterpret_cast<HOOKPROC>(GetProcAddress(AddOn, "PanelHookProc"));
    if (HHOOK Hook = Procedure ? SetWindowsHookExW(WH_CALLWNDPROC, Procedure, AddOn, Thread) : nullptr) Hooks[Thread] = Hook;
}

void CALLBACK OnFocus(HWINEVENTHOOK, DWORD, HWND Window, LONG, LONG, DWORD, DWORD) { if (Window) Connect(Window); }
}

void ConnectPanels(HMODULE Module)
{
    AddOn = Module;
    Connect(FindWindowW(QuickSettingsClass, nullptr));
    for (HWND Window = nullptr; (Window = FindWindowExW(nullptr, Window, CalendarClass, nullptr)) != nullptr;) Connect(Window);
    SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, OnFocus, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
}
