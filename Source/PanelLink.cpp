#include "PanelLink.h"
#include "PanelEdge.h"
#include <map>
#include <string_view>

namespace
{
// Windows can start the panels after the app. The add-on must be there before one opens for the first time.
constexpr UINT WatchInterval = 2000;
// The first click on a clock can start the calendar, which asks for the edge soon after.
constexpr UINT ClickInterval = 15;
constexpr ULONGLONG ClickTime = 4000;

HMODULE AddOn;
HWND QuickSettings;
HWND Calendar;
UINT_PTR WatchTimer;
ULONGLONG LastClick;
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
    const bool IsCalendar = wcscmp(Name, CalendarClass) == 0;
    if (!IsCalendar && wcscmp(Name, QuickSettingsClass) != 0) return;

    DWORD Process = 0;
    const DWORD Thread = GetWindowThreadProcessId(Window, &Process);
    if (!Thread || (IsCalendar && !IsCalendarProcess(Process))) return;
    (IsCalendar ? Calendar : QuickSettings) = Window;
    if (Hooks.count(Thread)) return;
    const auto Procedure = reinterpret_cast<HOOKPROC>(GetProcAddress(AddOn, "PanelHookProc"));
    HHOOK Hook = Procedure ? SetWindowsHookExW(WH_GETMESSAGE, Procedure, AddOn, Thread) : nullptr;
    if (!Hook) return;
    Hooks[Thread] = Hook;
    // The calendar can be asleep. This message is then the first one that it reads when it wakes up.
    PostThreadMessageW(Thread, WM_NULL, 0, 0);
}

// Looks for the panels that are not connected.
void CALLBACK FindPanels(HWND, UINT, UINT_PTR, DWORD)
{
    if (!IsWindow(QuickSettings)) Connect(FindWindowW(QuickSettingsClass, nullptr));
    if (!IsWindow(Calendar)) for (HWND Window = nullptr; (Window = FindWindowExW(nullptr, Window, CalendarClass, nullptr)) != nullptr;) Connect(Window);
    const bool Clicked = !IsWindow(Calendar) && GetTickCount64() - LastClick < ClickTime;
    WatchTimer = SetTimer(nullptr, WatchTimer, Clicked ? ClickInterval : WatchInterval, FindPanels);
}

void CALLBACK OnFocus(HWINEVENTHOOK, DWORD, HWND Window, LONG, LONG, DWORD, DWORD)
{
    if (!Window || !IsTaskbar(Window)) return;
    LastClick = GetTickCount64();
    if (!IsWindow(Calendar)) FindPanels(nullptr, 0, 0, 0);
}
}

void ConnectPanels(HMODULE Module)
{
    AddOn = Module;
    FindPanels(nullptr, 0, 0, 0);
    SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, OnFocus, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
}
