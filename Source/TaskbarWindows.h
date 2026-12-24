#pragma once
#include "Edges.h"
#include <vector>

// Marks a taskbar that the app hides, so that Explorer can show it again when the app closes.
constexpr wchar_t AutoHideProperty[] = L"TaskbarStudio.AutoHide";

inline bool IsTaskbar(HWND Window)
{
    wchar_t Name[64] = L"";
    GetClassNameW(Window, Name, ARRAYSIZE(Name));
    return wcscmp(Name, L"Shell_TrayWnd") == 0 || wcscmp(Name, L"Shell_SecondaryTrayWnd") == 0;
}

inline std::vector<HWND> FindTaskbars()
{
    std::vector<HWND> Windows;
    if (HWND Main = FindWindowW(L"Shell_TrayWnd", nullptr)) Windows.push_back(Main);
    for (HWND Window = nullptr; (Window = FindWindowExW(nullptr, Window, L"Shell_SecondaryTrayWnd", nullptr)) != nullptr;) Windows.push_back(Window);
    return Windows;
}

inline bool IsOnTop(HWND Window) { return (GetWindowLongW(Window, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0; }

inline DWORD GetTaskbarEdge(const RECT& Monitor, const RECT& Taskbar)
{
    return FindNearestEdge(Monitor, { (Taskbar.left + Taskbar.right) / 2, (Taskbar.top + Taskbar.bottom) / 2 });
}
