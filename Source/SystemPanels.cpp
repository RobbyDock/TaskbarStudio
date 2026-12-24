#include "SystemPanels.h"
#include "Actions.h"
#include "FolderPlacement.h"
#include "TaskbarSpace.h"
#include "PanelEdge.h"

namespace
{
// Windows puts a panel at the main taskbar while it opens.
constexpr UINT HoldTime = 1000;
// The hidden icons know their edge this long after they show. Then the main taskbar must get its own edge again.
constexpr UINT EdgeTime = 80;

const wchar_t* HeldClass;
FolderPlace HeldPlace;
HWINEVENTHOOK Hook;
UINT_PTR Timer;
UINT_PTR EdgeTimer;

RECT GetWantedArea(HWND Window)
{
    RECT Area = {};
    RECT Taskbar = {};
    GetWindowRect(Window, &Area);
    GetWindowRect(HeldPlace.Taskbar, &Taskbar);
    const SIZE Size = { Area.right - Area.left, Area.bottom - Area.top };
    if (HeldClass == QuickSettingsClass) return PlacePanelAtCorner(Size, HeldPlace.Monitor, Taskbar, HeldPlace.Edge);
    // The window of the hidden icons has its own margin.
    return PlaceBesideTile(HeldPlace.Tile, HeldPlace.Monitor, HeldPlace.Edge, Size, 0);
}

void MovePanel()
{
    HWND Window = FindWindowW(HeldClass, nullptr);
    RECT Area;
    if (!Window || !GetWindowRect(Window, &Area)) return;
    const RECT Wanted = GetWantedArea(Window);
    if (Wanted.left == Area.left && Wanted.top == Area.top) return;
    SetWindowPos(Window, nullptr, Wanted.left, Wanted.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
}

void CALLBACK ReleaseEdge(HWND, UINT, UINT_PTR, DWORD)
{
    KillTimer(nullptr, EdgeTimer);
    EdgeTimer = 0;
    ClearOpeningEdge(HiddenIconsEdge);
}

void CALLBACK OnWindowEvent(HWINEVENTHOOK, DWORD Event, HWND Window, LONG Object, LONG, DWORD, DWORD)
{
    wchar_t Name[64] = L"";
    if (Object != OBJID_WINDOW || !Window || !GetClassNameW(Window, Name, ARRAYSIZE(Name)) || wcscmp(Name, HeldClass) != 0) return;
    if (Event == EVENT_OBJECT_SHOW && HeldClass == HiddenIconsClass) EdgeTimer = SetTimer(nullptr, EdgeTimer, EdgeTime, ReleaseEdge);
    MovePanel();
}

void CALLBACK Release(HWND, UINT, UINT_PTR, DWORD)
{
    KillTimer(nullptr, Timer);
    UnhookWinEvent(Hook);
    ClearOpeningEdge(QuickSettingsEdge);
    ClearOpeningEdge(HiddenIconsEdge);
    Timer = 0;
    Hook = nullptr;
}

// Keeps a panel beside the taskbar while it opens. After that Windows may move it again.
void HoldPanel(const wchar_t* Class, const FolderPlace& Place)
{
    HeldClass = Class;
    HeldPlace = Place;
    if (!Hook) Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_LOCATIONCHANGE, nullptr, OnWindowEvent, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    Timer = SetTimer(nullptr, Timer, HoldTime, Release);
    SetOpeningEdge(Class == QuickSettingsClass ? QuickSettingsEdge : HiddenIconsEdge, Place.Edge);
    MovePanel();
}

// Presses the arrow for the hidden icons on the main taskbar.
bool PressHiddenIcons()
{
    using Microsoft::WRL::ComPtr;
    const auto Reader = CreateTaskbarReader();
    HWND Taskbar = FindWindowW(L"Shell_TrayWnd", nullptr);
    ComPtr<IUIAutomationElement> Root;
    ComPtr<IUIAutomationElement> Button;
    ComPtr<IUIAutomationCondition> Condition;
    ComPtr<IUIAutomationInvokePattern> Press;
    VARIANT Name;
    VariantInit(&Name);
    Name.vt = VT_BSTR;
    Name.bstrVal = SysAllocString(L"SystemTray.NormalButton");
    // The arrow is the first of these buttons.
    const bool Done = Reader && Taskbar && SUCCEEDED(Reader->ElementFromHandle(Taskbar, &Root)) && Root &&
        SUCCEEDED(Reader->CreatePropertyCondition(UIA_ClassNamePropertyId, Name, &Condition)) &&
        SUCCEEDED(Root->FindFirst(TreeScope_Descendants, Condition.Get(), &Button)) && Button &&
        SUCCEEDED(Button->GetCurrentPatternAs(UIA_InvokePatternId, IID_PPV_ARGS(&Press))) && Press && SUCCEEDED(Press->Invoke());
    VariantClear(&Name);
    return Done;
}
}

RECT PlacePanelAtCorner(SIZE Size, const RECT& Monitor, const RECT& Taskbar, DWORD Edge)
{
    const long Left = Edge == 0 ? Taskbar.right : (Edge == 2 ? Taskbar.left : Monitor.right) - Size.cx;
    const long Bottom = Edge == 3 ? Taskbar.top : Monitor.bottom;
    return { Left, Bottom - Size.cy, Left + Size.cx, Bottom };
}

void ToggleQuickSettings(const FolderPlace& Place)
{
    HoldPanel(QuickSettingsClass, Place);
    // Win+A also closes the panel.
    PressKeys({ VK_LWIN, 'A' });
}

void CloseQuickSettings()
{
    HWND Window = FindWindowW(QuickSettingsClass, nullptr);
    if (Window && IsWindowVisible(Window)) PostMessageW(Window, WM_CLOSE, 0, 0);
}

void ToggleHiddenIcons(const FolderPlace& Place)
{
    CloseQuickSettings();
    HoldPanel(HiddenIconsClass, Place);
    PressHiddenIcons();
}
