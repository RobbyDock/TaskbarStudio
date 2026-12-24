#include "TaskbarDrag.h"
#include "Overlay.h"
#include "TaskbarSpace.h"
#include "TaskbarWindows.h"
#include "Theme.h"
#include <dwmapi.h>
#include <shellscalingapi.h>
#include <cstdlib>

using Microsoft::WRL::ComPtr;

namespace
{
constexpr wchar_t PreviewClassName[] = L"TaskbarStudio.DropPreview";
constexpr UINT WheelRestTime = 500;

enum class DragState { Idle, Pressed, Dragging };

HWND Preview;
TaskbarMouseHandlers Handlers;
ComPtr<IUIAutomation> Automation;
DragState State;
HWND Taskbar;
HMONITOR TaskbarMonitor;
RECT MonitorArea;
RECT TaskbarArea;
POINT PressPoint;
DWORD StartEdge;
DWORD TargetEdge;
ULONGLONG LastPressTime;
POINT LastPressPoint;
int WheelRemainder;

// The controls of a taskbar, and where the taskbar was at that time.
struct ControlMap
{
    HWND Window = nullptr;
    RECT Area = {};
    std::vector<RECT> Controls;
};
ControlMap WheelMap;
UINT_PTR WheelTimer;

bool ReadControlMap(HWND Window, ControlMap& Map)
{
    Map.Window = Window;
    Map.Controls.clear();
    return GetWindowRect(Window, &Map.Area) && ReadTaskbarControls(Automation.Get(), Window, Map.Controls);
}

bool IsFree(const ControlMap& Map, POINT Point)
{
    return std::none_of(Map.Controls.begin(), Map.Controls.end(), [&](const RECT& Area) { return PtInRect(&Area, Point); });
}

// Checks that no button or other control is under the point.
bool IsEmptySpace(HWND Window, POINT Point)
{
    ControlMap Map;
    return ReadControlMap(Window, Map) && IsFree(Map, Point);
}

void CALLBACK RefreshWheelMap(HWND, UINT, UINT_PTR, DWORD)
{
    KillTimer(nullptr, WheelTimer);
    WheelTimer = 0;
    if (WheelMap.Window && !ReadControlMap(WheelMap.Window, WheelMap)) WheelMap = {};
}

// Reading the controls is slow, so the wheel uses the last ones and they are read again when it rests.
bool IsWheelOnEmptySpace(HWND Window, POINT Point)
{
    RECT Area;
    if (!GetWindowRect(Window, &Area)) return false;
    if ((Window != WheelMap.Window || !EqualRect(&Area, &WheelMap.Area)) && !ReadControlMap(Window, WheelMap))
    {
        WheelMap = {};
        return false;
    }
    WheelTimer = SetTimer(nullptr, WheelTimer, WheelRestTime, RefreshWheelMap);
    return IsFree(WheelMap, Point);
}

HWND FindTaskbarAt(POINT Point)
{
    HWND Window = WindowFromPoint(Point);
    wchar_t Name[64] = L"";
    GetClassNameW(Window, Name, ARRAYSIZE(Name));
    for (const wchar_t* Tile : { FolderTileClass, MediaTileClass, TrayTileClass, ShelfTileClass }) if (wcscmp(Name, Tile) == 0) return nullptr;
    Window = GetAncestor(Window, GA_ROOT);
    return Window && IsTaskbar(Window) ? Window : nullptr;
}

void ShowPreview()
{
    const int Thickness = std::min(TaskbarArea.right - TaskbarArea.left, TaskbarArea.bottom - TaskbarArea.top);
    const RECT Area = GetEdgeArea(MonitorArea, TargetEdge, Thickness);
    SetWindowPos(Preview, HWND_TOPMOST, Area.left, Area.top, Area.right - Area.left, Area.bottom - Area.top, SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

void EndDrag()
{
    State = DragState::Idle;
    ShowWindow(Preview, SW_HIDE);
}

void SendGesture(TaskbarGesture Gesture, int Steps)
{
    POINT Point;
    GetCursorPos(&Point);
    HWND Window = Handlers.Gesture ? FindTaskbarAt(Point) : nullptr;
    if (!Window) return;
    if (Gesture == TaskbarGesture::Scroll ? !IsWheelOnEmptySpace(Window, Point) : !IsEmptySpace(Window, Point)) return;
    Handlers.Gesture(MonitorFromWindow(Window, MONITOR_DEFAULTTONEAREST), Gesture, Steps);
}

void OnPress()
{
    EndDrag();
    GetCursorPos(&PressPoint);
    HWND Window = FindTaskbarAt(PressPoint);
    const ULONGLONG Now = GetTickCount64();
    const bool Double = Window && Now - LastPressTime <= GetDoubleClickTime() &&
        std::abs(PressPoint.x - LastPressPoint.x) <= GetSystemMetrics(SM_CXDOUBLECLK) && std::abs(PressPoint.y - LastPressPoint.y) <= GetSystemMetrics(SM_CYDOUBLECLK);
    LastPressTime = Double || !Window ? 0 : Now;
    LastPressPoint = PressPoint;
    if (Double)
    {
        SendGesture(TaskbarGesture::DoubleClick, 0);
        return;
    }
    if (!Window || !Handlers.Drop || !GetWindowRect(Window, &TaskbarArea)) return;

    MONITORINFO Info = { sizeof(Info) };
    TaskbarMonitor = MonitorFromPoint(PressPoint, MONITOR_DEFAULTTONEAREST);
    if (!GetMonitorInfoW(TaskbarMonitor, &Info)) return;
    MonitorArea = Info.rcMonitor;
    Taskbar = Window;
    StartEdge = TargetEdge = GetTaskbarEdge(MonitorArea, TaskbarArea);
    State = DragState::Pressed;
}

void OnMove()
{
    POINT Point;
    GetCursorPos(&Point);
    if (State == DragState::Pressed)
    {
        UINT DpiX = 96;
        UINT DpiY = 96;
        GetDpiForMonitor(TaskbarMonitor, MDT_EFFECTIVE_DPI, &DpiX, &DpiY);
        const long Threshold = MulDiv(12, static_cast<int>(DpiX), 96);
        if (std::abs(Point.x - PressPoint.x) < Threshold && std::abs(Point.y - PressPoint.y) < Threshold) return;
        if (!IsEmptySpace(Taskbar, PressPoint))
        {
            State = DragState::Idle;
            return;
        }
        State = DragState::Dragging;
        ShowPreview();
    }
    if (GetAsyncKeyState(VK_ESCAPE) & 0x8000)
    {
        EndDrag();
        return;
    }
    const DWORD Edge = FindNearestEdge(MonitorArea, Point);
    if (Edge != TargetEdge)
    {
        TargetEdge = Edge;
        ShowPreview();
    }
}

void OnRelease()
{
    const bool Moved = State == DragState::Dragging && TargetEdge != StartEdge && !(GetAsyncKeyState(VK_ESCAPE) & 0x8000);
    EndDrag();
    if (Moved && Handlers.Drop) Handlers.Drop(TaskbarMonitor, TargetEdge);
}

// Touchpads send small parts of a wheel step.
void OnWheel(int Delta)
{
    POINT Point;
    GetCursorPos(&Point);
    if (!Handlers.Gesture || !FindTaskbarAt(Point))
    {
        WheelRemainder = 0;
        return;
    }
    WheelRemainder += Delta;
    const int Steps = WheelRemainder / WHEEL_DELTA;
    if (!Steps) return;
    WheelRemainder %= WHEEL_DELTA;
    SendGesture(TaskbarGesture::Scroll, Steps);
}
}

bool StartTaskbarMouse(HINSTANCE Instance, HWND Owner, TaskbarMouseHandlers NewHandlers)
{
    if (!Automation) Automation = CreateTaskbarReader();
    if (!Automation) return false;
    if (!Preview)
    {
        WNDCLASSW Class = {};
        Class.lpfnWndProc = DefWindowProcW;
        Class.hInstance = Instance;
        Class.hbrBackground = CreateSolidBrush(GetAccentColor(IsLightTheme()));
        Class.lpszClassName = PreviewClassName;
        RegisterClassW(&Class);
        Preview = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE, PreviewClassName, L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, Instance, nullptr);
        if (!Preview) return false;
        SetLayeredWindowAttributes(Preview, 0, 150, LWA_ALPHA);
    }
    EndDrag();
    Handlers = std::move(NewHandlers);
    RAWINPUTDEVICE Mouse = { 1, 2, RIDEV_INPUTSINK, Owner };
    return RegisterRawInputDevices(&Mouse, 1, sizeof(Mouse)) != FALSE;
}

void StopTaskbarMouse()
{
    RAWINPUTDEVICE Mouse = { 1, 2, RIDEV_REMOVE, nullptr };
    RegisterRawInputDevices(&Mouse, 1, sizeof(Mouse));
    if (Preview) EndDrag();
}

void HandleTaskbarMouseInput(LPARAM Input)
{
    RAWINPUT Data;
    UINT Size = sizeof(Data);
    if (GetRawInputData(reinterpret_cast<HRAWINPUT>(Input), RID_INPUT, &Data, &Size, sizeof(RAWINPUTHEADER)) == static_cast<UINT>(-1) || Data.header.dwType != RIM_TYPEMOUSE) return;

    // Raw input reports physical buttons.
    const bool Swapped = GetSystemMetrics(SM_SWAPBUTTON) != 0;
    const USHORT Buttons = Data.data.mouse.usButtonFlags;
    if (Buttons & (Swapped ? RI_MOUSE_RIGHT_BUTTON_DOWN : RI_MOUSE_LEFT_BUTTON_DOWN)) OnPress();
    else if (Buttons & (Swapped ? RI_MOUSE_RIGHT_BUTTON_UP : RI_MOUSE_LEFT_BUTTON_UP)) OnRelease();
    else if (Buttons & RI_MOUSE_MIDDLE_BUTTON_UP) SendGesture(TaskbarGesture::MiddleClick, 0);
    else if (Buttons & RI_MOUSE_WHEEL) OnWheel(static_cast<SHORT>(Data.data.mouse.usButtonData));
    else if (State != DragState::Idle) OnMove();
    else if (!Buttons && Handlers.Move) Handlers.Move();
}
