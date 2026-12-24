#include "Shelf.h"
#include "Actions.h"
#include "FolderApps.h"
#include "Overlay.h"
#include "StepIcon.h"
#include "TaskbarWindows.h"
#include <algorithm>

namespace
{
constexpr UINT DragInterval = 15;
constexpr UINT CheckInterval = 1000;
// Minimizing takes a moment.
constexpr ULONGLONG ParkTime = 1500;
constexpr UINT HitTestTime = 50;
// The slot shows when the mouse is this close to a taskbar.
constexpr int NearDistance = 120;
// Windows snaps a window when the mouse is this close to the side of a display.
constexpr int SnapDistance = 8;

struct ParkedWindow
{
    PreviewItem Preview;
    HMONITOR Monitor;
    IconPainter Paint;
    ULONGLONG Time;
};

struct WindowDrag
{
    HWND Window = nullptr;
    WINDOWPLACEMENT Start = {};
    // The display whose taskbar shows the slot.
    HMONITOR Target = nullptr;
    bool Over = false;
};

bool Running;
HWND OwnerWindow;
UINT OwnerMessage;
HWINEVENTHOOK MoveHook;
HWINEVENTHOOK MinimizeHook;
UINT_PTR DragTimer;
UINT_PTR CheckTimer;
WindowDrag Drag;
std::vector<ParkedWindow> Parked;

HWND FindTaskbarOn(HMONITOR Monitor)
{
    for (HWND Taskbar : FindTaskbars()) if (IsWindowVisible(Taskbar) && MonitorFromWindow(Taskbar, MONITOR_DEFAULTTONEAREST) == Monitor) return Taskbar;
    return nullptr;
}

void ShowShelf()
{
    std::vector<ShelfTile> Tiles;
    const auto Find = [&](HMONITOR Monitor) -> ShelfTile&
    {
        const auto Known = std::find_if(Tiles.begin(), Tiles.end(), [&](const ShelfTile& Tile) { return Tile.Monitor == Monitor; });
        return Known == Tiles.end() ? Tiles.emplace_back(ShelfTile{ Monitor }) : *Known;
    };
    for (ParkedWindow& Item : Parked)
    {
        MONITORINFO Info = { sizeof(Info) };
        // The display may have been disconnected.
        if (!GetMonitorInfoW(Item.Monitor, &Info) || !FindTaskbarOn(Item.Monitor)) Item.Monitor = MonitorFromPoint({}, MONITOR_DEFAULTTOPRIMARY);
        Find(Item.Monitor).Icons.push_back({ Item.Preview.Window, Item.Paint });
    }
    if (Drag.Target)
    {
        ShelfTile& Tile = Find(Drag.Target);
        Tile.Slot = true;
        Tile.Over = Drag.Over;
    }
    SetOverlayShelf(Tiles, OwnerWindow, OwnerMessage);
}

void ShareWindows()
{
    std::vector<HWND> Windows;
    for (const ParkedWindow& Item : Parked) Windows.push_back(Item.Preview.Window);
    SetParkedWindows(Windows);
    ShowShelf();
}

void CALLBACK CheckWindows(HWND, UINT, UINT_PTR, DWORD)
{
    const ULONGLONG Now = GetTickCount64();
    const size_t Gone = std::erase_if(Parked, [&](const ParkedWindow& Item)
    {
        HWND Window = Item.Preview.Window;
        return !IsWindow(Window) || !IsWindowVisible(Window) || (!IsIconic(Window) && Now - Item.Time > ParkTime);
    });
    if (Gone) ShareWindows();
    if (!Parked.empty()) return;
    KillTimer(nullptr, CheckTimer);
    CheckTimer = 0;
}

// The saved place of a window does not count the space of the taskbar.
RECT ShiftPlace(RECT Area, const MONITORINFO& Info, int Direction)
{
    OffsetRect(&Area, Direction * (Info.rcWork.left - Info.rcMonitor.left), Direction * (Info.rcWork.top - Info.rcMonitor.top));
    return Area;
}

void Park(const WindowDrag& Dropped)
{
    WINDOWPLACEMENT Next = Dropped.Start;
    MONITORINFO From = { sizeof(From) };
    MONITORINFO To = { sizeof(To) };
    // A maximized window can have its normal place on another display.
    const HMONITOR Source = MonitorFromRect(&Next.rcNormalPosition, MONITOR_DEFAULTTONEAREST);
    if (Source != Dropped.Target && GetMonitorInfoW(Source, &From) && GetMonitorInfoW(Dropped.Target, &To))
    {
        Next.rcNormalPosition = ShiftPlace(MoveToDisplay(ShiftPlace(Next.rcNormalPosition, From, 1), From.rcWork, To.rcWork), To, -1);
    }
    wchar_t Title[128] = L"";
    InternalGetWindowText(Dropped.Window, Title, ARRAYSIZE(Title));
    const std::wstring Step = FindWindowStep(Dropped.Window);
    Next.flags = WPF_ASYNCWINDOWPLACEMENT | (Next.showCmd == SW_SHOWMAXIMIZED ? WPF_RESTORETOMAXIMIZED : 0);
    Next.showCmd = SW_MINIMIZE;
    // Fails for programs that run as administrator.
    if (!SetWindowPlacement(Dropped.Window, &Next)) return;
    std::erase_if(Parked, [&](const ParkedWindow& Item) { return Item.Preview.Window == Dropped.Window; });
    Parked.push_back({ { Dropped.Window, Title, Step }, Dropped.Target, [Step](int Size) { return LoadStepIcon(Step, Size); }, GetTickCount64() });
    if (!CheckTimer) CheckTimer = SetTimer(nullptr, 0, CheckInterval, CheckWindows);
}

bool IsAtDisplaySide(HMONITOR Monitor, POINT Cursor, UINT Dpi)
{
    MONITORINFO Info = { sizeof(Info) };
    if (!GetMonitorInfoW(Monitor, &Info)) return false;
    const int Snap = -MulDiv(SnapDistance, static_cast<int>(Dpi), 96);
    InflateRect(&Info.rcMonitor, Snap, Snap);
    return !PtInRect(&Info.rcMonitor, Cursor);
}

// Finds the taskbar near the mouse and whether a window can drop there. At the side of the display only the slot counts, so snapping still works.
void FollowMouse()
{
    POINT Cursor;
    RECT Area;
    RECT Slot;
    GetCursorPos(&Cursor);
    const HMONITOR Monitor = MonitorFromPoint(Cursor, MONITOR_DEFAULTTONEAREST);
    HWND Taskbar = FindTaskbarOn(Monitor);
    HMONITOR Target = nullptr;
    bool Over = false;
    if (Taskbar && GetWindowRect(Taskbar, &Area))
    {
        const UINT Dpi = GetDpiForWindow(Taskbar);
        const bool OnBar = PtInRect(&Area, Cursor) && !IsAtDisplaySide(Monitor, Cursor, Dpi);
        const int Near = MulDiv(NearDistance, static_cast<int>(Dpi), 96);
        InflateRect(&Area, Near, Near);
        if (PtInRect(&Area, Cursor)) Target = Monitor;
        // Without room for the slot there is no place for the window.
        Over = Target && FindShelfSlot(Taskbar, Slot) && (OnBar || PtInRect(&Slot, Cursor));
    }
    if (Target == Drag.Target && Over == Drag.Over) return;
    Drag.Target = Target;
    Drag.Over = Over;
    ShowShelf();
}

void EndDrag(bool Drop)
{
    if (!Drag.Window) return;
    KillTimer(nullptr, DragTimer);
    DragTimer = 0;
    FollowMouse();
    const WindowDrag Ended = Drag;
    Drag = {};
    const bool Parks = Drop && Ended.Over && IsWindow(Ended.Window) && !(GetAsyncKeyState(VK_ESCAPE) & 0x8000);
    if (Parks) Park(Ended);
    if (Parks) ShareWindows();
    else if (Ended.Target) ShowShelf();
}

void CALLBACK OnDragTimer(HWND, UINT, UINT_PTR, DWORD)
{
    if (IsWindow(Drag.Window)) FollowMouse();
    else EndDrag(false);
}

void BeginDrag(HWND Window)
{
    EndDrag(false);
    POINT Cursor;
    GetCursorPos(&Cursor);
    const bool Pressed = GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON) & 0x8000;
    if (!Pressed || !HasTaskbarButton(Window) || !(GetWindowLongW(Window, GWL_STYLE) & WS_MINIMIZEBOX)) return;
    // Resizing sends the same event.
    DWORD_PTR Part = HTNOWHERE;
    if (!SendMessageTimeoutW(Window, WM_NCHITTEST, 0, MAKELPARAM(Cursor.x, Cursor.y), SMTO_ABORTIFHUNG, HitTestTime, &Part) || (Part >= HTSIZEFIRST && Part <= HTSIZELAST)) return;
    WindowDrag Next;
    Next.Window = Window;
    Next.Start.length = sizeof(Next.Start);
    if (!GetWindowPlacement(Window, &Next.Start)) return;
    Drag = Next;
    DragTimer = SetTimer(nullptr, 0, DragInterval, OnDragTimer);
}

void CALLBACK OnWindowEvent(HWINEVENTHOOK, DWORD Event, HWND Window, LONG Object, LONG, DWORD, DWORD)
{
    if (!Running || Object != OBJID_WINDOW || !Window) return;
    if (Event == EVENT_SYSTEM_MOVESIZESTART) BeginDrag(Window);
    else if (Event == EVENT_SYSTEM_MOVESIZEEND && Window == Drag.Window) EndDrag(true);
    else if (Event == EVENT_SYSTEM_MINIMIZEEND && std::erase_if(Parked, [&](const ParkedWindow& Item) { return Item.Preview.Window == Window; })) ShareWindows();
}
}

void UpdateShelf(bool Enabled, HWND Owner, UINT ClickMessage)
{
    OwnerWindow = Owner;
    OwnerMessage = ClickMessage;
    if (!Enabled)
    {
        StopShelf();
        return;
    }
    if (!Running)
    {
        Running = true;
        MoveHook = SetWinEventHook(EVENT_SYSTEM_MOVESIZESTART, EVENT_SYSTEM_MOVESIZEEND, nullptr, OnWindowEvent, 0, 0, WINEVENT_OUTOFCONTEXT);
        MinimizeHook = SetWinEventHook(EVENT_SYSTEM_MINIMIZEEND, EVENT_SYSTEM_MINIMIZEEND, nullptr, OnWindowEvent, 0, 0, WINEVENT_OUTOFCONTEXT);
    }
    ShowShelf();
}

void StopShelf()
{
    if (!Running) return;
    EndDrag(false);
    Running = false;
    if (MoveHook) UnhookWinEvent(MoveHook);
    if (MinimizeHook) UnhookWinEvent(MinimizeHook);
    if (CheckTimer) KillTimer(nullptr, CheckTimer);
    CheckTimer = 0;
    Parked.clear();
    ShareWindows();
}

void RestoreParkedWindow(HWND Window)
{
    if (std::any_of(Parked.begin(), Parked.end(), [&](const ParkedWindow& Item) { return Item.Preview.Window == Window; })) SwitchToApp(Window);
}

bool FindParkedWindow(POINT Point, PreviewItem& Item, RECT& Area)
{
    HWND Window = nullptr;
    if (!FindShelfWindow(Point, Window, Area)) return false;
    const auto Known = std::find_if(Parked.begin(), Parked.end(), [&](const ParkedWindow& Other) { return Other.Preview.Window == Window; });
    if (Known == Parked.end()) return false;
    Item = Known->Preview;
    return true;
}
