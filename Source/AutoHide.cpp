#include "AutoHide.h"
#include "FolderWindow.h"
#include "TaskbarWindows.h"
#include <algorithm>
#include <map>

namespace
{
constexpr int EdgeDistance = 3;
constexpr ULONGLONG RetryDelay = 1000;
constexpr int RetryLimit = 3;
constexpr ULONGLONG SpaceDelay = 300;
constexpr ULONGLONG SpaceLimitTime = 30000;

struct ManagedTaskbar
{
    HideTimer Timer;
    bool Wanted = true;
    ULONGLONG RequestTime = 0;
    int Retries = 0;
    ULONGLONG SpaceTime = 0;
    int SpaceChanges = 0;
};

std::vector<HMONITOR> Managed;
std::map<HWND, ManagedTaskbar> Taskbars;

// Start, search, menus and the other panels that belong to a taskbar.
bool IsTaskbarPanel(HWND Window)
{
    wchar_t Name[64] = L"";
    GetClassNameW(GetAncestor(Window, GA_ROOT), Name, ARRAYSIZE(Name));
    const wchar_t* const Panels[] = { L"Windows.UI.Core.CoreWindow", L"XamlExplorerHostIslandWindow", L"TopLevelWindowForOverflowXamlIsland", L"ControlCenterWindow", L"Xaml_WindowedPopupClass", L"TaskListThumbnailWnd", L"#32768", FolderWindowClass };
    return std::any_of(std::begin(Panels), std::end(Panels), [&](const wchar_t* Panel) { return wcscmp(Name, Panel) == 0; });
}

// Games and videos must not be interrupted.
bool IsFullScreen(HWND Window, const RECT& Monitor)
{
    RECT Area;
    wchar_t Name[64] = L"";
    if (!Window || !GetWindowRect(Window, &Area)) return false;
    GetClassNameW(Window, Name, ARRAYSIZE(Name));
    if (wcscmp(Name, L"Progman") == 0 || wcscmp(Name, L"WorkerW") == 0 || (GetWindowLongW(Window, GWL_STYLE) & WS_CAPTION) == WS_CAPTION) return false;
    return Area.left <= Monitor.left && Area.top <= Monitor.top && Area.right >= Monitor.right && Area.bottom >= Monitor.bottom;
}

bool IsAtEdge(POINT Cursor, const RECT& Monitor, DWORD Edge)
{
    const RECT Strip = GetEdgeArea(Monitor, Edge, EdgeDistance);
    return PtInRect(&Strip, Cursor) != FALSE;
}

// Explorer arranges the whole taskbar after each request, so requests must not pile up.
void SetVisible(HWND Taskbar, ManagedTaskbar& Entry, bool Visible)
{
    const ULONGLONG Now = GetTickCount64();
    const bool Reached = Visible == (IsWindowVisible(Taskbar) != FALSE);
    if (Reached || Visible != Entry.Wanted) Entry.Retries = 0;
    if (Visible == Entry.Wanted && (Reached || Now - Entry.RequestTime < RetryDelay || ++Entry.Retries > RetryLimit)) return;
    if (Visible != Entry.Wanted) Entry.SpaceChanges = 0;
    Entry.Wanted = Visible;
    Entry.RequestTime = Now;
    if (Visible)
    {
        ShowWindowAsync(Taskbar, SW_SHOWNA);
        SetWindowPos(Taskbar, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
    }
    else ShowWindowAsync(Taskbar, SW_HIDE);
}

struct SpaceChange
{
    HMONITOR Monitor;
    RECT Work;
    DWORD Edge;
};

BOOL CALLBACK FitWindow(HWND Window, LPARAM Context)
{
    const auto& Change = *reinterpret_cast<const SpaceChange*>(Context);
    RECT Area;
    if (!IsWindowVisible(Window) || !IsZoomed(Window) || MonitorFromWindow(Window, MONITOR_DEFAULTTONEAREST) != Change.Monitor || !GetWindowRect(Window, &Area)) return TRUE;
    Area = FitMaximizedArea(Area, Change.Work, Change.Edge);
    SetWindowPos(Window, nullptr, Area.left, Area.top, Area.right - Area.left, Area.bottom - Area.top, SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
    return TRUE;
}

// Keeps or frees the space of a taskbar. Returns false when nothing had to change.
// There is no broadcast, because Explorer would answer it by taking the space back.
bool SetTaskbarSpace(HWND Taskbar, bool Reserve)
{
    HMONITOR Monitor = MonitorFromWindow(Taskbar, MONITOR_DEFAULTTONEAREST);
    MONITORINFO Info = { sizeof(Info) };
    RECT Area;
    if (!GetWindowRect(Taskbar, &Area) || !GetMonitorInfoW(Monitor, &Info)) return false;
    SpaceChange Change = { Monitor, ChangeTaskbarSpace(Info.rcWork, Info.rcMonitor, Area, Reserve), GetTaskbarEdge(Info.rcMonitor, Area) };
    if (EqualRect(&Change.Work, &Info.rcWork)) return false;
    if (SystemParametersInfoW(SPI_SETWORKAREA, 0, &Change.Work, 0)) EnumWindows(FitWindow, reinterpret_cast<LPARAM>(&Change));
    return true;
}

// Explorer takes the space back when it shows the main taskbar. The limit prevents an endless exchange.
void FreeSpace(HWND Taskbar, ManagedTaskbar& Entry, ULONGLONG Now)
{
    if (Now - Entry.SpaceTime >= SpaceLimitTime) Entry.SpaceChanges = 0;
    if (Entry.Wanted || IsWindowVisible(Taskbar) || Now - Entry.RequestTime < SpaceDelay || Now - Entry.SpaceTime < RetryDelay || Entry.SpaceChanges >= RetryLimit) return;
    if (!SetTaskbarSpace(Taskbar, false)) return;
    Entry.SpaceTime = Now;
    Entry.SpaceChanges++;
}

void UpdateTaskbar(HWND Taskbar, HMONITOR Monitor, ManagedTaskbar& Entry)
{
    MONITORINFO Info = { sizeof(Info) };
    RECT Area;
    POINT Cursor;
    if (!GetMonitorInfoW(Monitor, &Info) || !GetWindowRect(Taskbar, &Area) || !GetCursorPos(&Cursor)) return;

    const ULONGLONG Now = GetTickCount64();
    HWND Active = GetForegroundWindow();
    const bool Here = MonitorFromPoint(Cursor, MONITOR_DEFAULTTONEAREST) == Monitor;
    const bool ActiveHere = Active && MonitorFromWindow(Active, MONITOR_DEFAULTTONEAREST) == Monitor;
    const bool Panel = ActiveHere && IsTaskbarPanel(Active);
    const bool AtEdge = Here && !(ActiveHere && IsFullScreen(Active, Info.rcMonitor)) && IsAtEdge(Cursor, Info.rcMonitor, GetTaskbarEdge(Info.rcMonitor, Area));
    const bool Over = Here && (PtInRect(&Area, Cursor) || IsTaskbarPanel(WindowFromPoint(Cursor)));

    // The Windows key opens Start without the mouse.
    if (Panel) Entry.Timer.Show(Now);
    SetVisible(Taskbar, Entry, Entry.Timer.Update(AtEdge, Over || Panel, Now));
    FreeSpace(Taskbar, Entry, Now);
}
}

RECT ChangeTaskbarSpace(const RECT& Work, const RECT& Monitor, const RECT& Taskbar, bool Reserve)
{
    RECT Area = Work;
    switch (GetTaskbarEdge(Monitor, Taskbar))
    {
    case 0: Area.left = Reserve ? Taskbar.right : Monitor.left; break;
    case 1: Area.top = Reserve ? Taskbar.bottom : Monitor.top; break;
    case 2: Area.right = Reserve ? Taskbar.left : Monitor.right; break;
    default: Area.bottom = Reserve ? Taskbar.top : Monitor.bottom; break;
    }
    return Area;
}

RECT FitMaximizedArea(const RECT& Window, const RECT& Work, DWORD Edge)
{
    // The opposite side did not move, so it shows how wide the frame is.
    RECT Area = Window;
    switch (Edge)
    {
    case 0: Area.left = Work.left - (Window.right - Work.right); break;
    case 1: Area.top = Work.top - (Window.bottom - Work.bottom); break;
    case 2: Area.right = Work.right + (Work.left - Window.left); break;
    default: Area.bottom = Work.bottom + (Work.top - Window.top); break;
    }
    return Area;
}

void SetAutoHideMonitors(const std::vector<HMONITOR>& Monitors)
{
    Managed = Monitors;
    UpdateAutoHide();
}

void UpdateAutoHide()
{
    for (auto Entry = Taskbars.begin(); Entry != Taskbars.end();)
    {
        HWND Taskbar = Entry->first;
        const bool Exists = IsWindow(Taskbar) && IsTaskbar(Taskbar);
        if (Exists && std::find(Managed.begin(), Managed.end(), MonitorFromWindow(Taskbar, MONITOR_DEFAULTTONEAREST)) != Managed.end())
        {
            ++Entry;
            continue;
        }
        if (Exists)
        {
            SetVisible(Taskbar, Entry->second, true);
            RemovePropW(Taskbar, AutoHideProperty);
            SetTaskbarSpace(Taskbar, true);
        }
        Entry = Taskbars.erase(Entry);
    }
    if (Managed.empty()) return;
    for (HWND Taskbar : FindTaskbars())
    {
        HMONITOR Monitor = MonitorFromWindow(Taskbar, MONITOR_DEFAULTTONEAREST);
        if (std::find(Managed.begin(), Managed.end(), Monitor) == Managed.end()) continue;
        if (!Taskbars.count(Taskbar)) SetPropW(Taskbar, AutoHideProperty, reinterpret_cast<HANDLE>(1));
        UpdateTaskbar(Taskbar, Monitor, Taskbars[Taskbar]);
    }
}
