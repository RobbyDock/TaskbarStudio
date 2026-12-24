#pragma once
#include "TaskbarWindows.h"

// Windows asks for the edge of the main taskbar when one of its panels opens or closes, and slides the panel from there.
// These functions find the edge of the taskbar that the panel really belongs to.
constexpr wchar_t QuickSettingsClass[] = L"ControlCenterWindow";
constexpr wchar_t HiddenIconsClass[] = L"TopLevelWindowForOverflowXamlIsland";
constexpr wchar_t CalendarClass[] = L"Windows.UI.Core.CoreWindow";

// The app sets one of these on the main taskbar while it opens a panel beside another one.
constexpr wchar_t QuickSettingsEdge[] = L"TaskbarStudio.QuickSettingsEdge";
constexpr wchar_t HiddenIconsEdge[] = L"TaskbarStudio.HiddenIconsEdge";

inline void SetOpeningEdge(const wchar_t* Name, DWORD Edge) { SetPropW(FindWindowW(L"Shell_TrayWnd", nullptr), Name, reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(Edge) + 1)); }

inline void ClearOpeningEdge(const wchar_t* Name) { RemovePropW(FindWindowW(L"Shell_TrayWnd", nullptr), Name); }

inline bool ReadOpeningEdge(const wchar_t* Name, DWORD& Edge)
{
    const ULONG_PTR Value = reinterpret_cast<ULONG_PTR>(GetPropW(FindWindowW(L"Shell_TrayWnd", nullptr), Name));
    if (Value < 1 || Value > 4) return false;
    Edge = static_cast<DWORD>(Value - 1);
    return true;
}

// Finds the edge of the taskbar on a display.
inline bool FindTaskbarEdge(HMONITOR Monitor, DWORD& Edge)
{
    MONITORINFO Info = { sizeof(Info) };
    if (!GetMonitorInfoW(Monitor, &Info)) return false;
    for (HWND Taskbar : FindTaskbars())
    {
        RECT Area;
        if (MonitorFromWindow(Taskbar, MONITOR_DEFAULTTONEAREST) != Monitor || !GetWindowRect(Taskbar, &Area)) continue;
        Edge = GetTaskbarEdge(Info.rcMonitor, Area);
        return true;
    }
    return false;
}
