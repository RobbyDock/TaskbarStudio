// Runs inside the Windows processes of the quick settings and the calendar, and tells them the edge of the taskbar they belong to.
#include "PanelEdge.h"
#include <dwmapi.h>
#include <MinHook.h>

namespace
{
decltype(&RegGetValueW) OriginalRegGetValue;

BOOL CALLBACK FindPanel(HWND Window, LPARAM Panel)
{
    wchar_t Name[64] = L"";
    GetClassNameW(Window, Name, ARRAYSIZE(Name));
    if (wcscmp(Name, QuickSettingsClass) != 0 && wcscmp(Name, CalendarClass) != 0) return TRUE;
    *reinterpret_cast<HWND*>(Panel) = Window;
    return FALSE;
}

bool IsShown(HWND Window)
{
    DWORD Cloaked = 0;
    DwmGetWindowAttribute(Window, DWMWA_CLOAKED, &Cloaked, sizeof(Cloaked));
    return IsWindowVisible(Window) && !Cloaked;
}

bool FindPanelEdge(DWORD& Edge)
{
    HWND Panel = nullptr;
    EnumThreadWindows(GetCurrentThreadId(), FindPanel, reinterpret_cast<LPARAM>(&Panel));
    if (!Panel) return false;
    wchar_t Name[64] = L"";
    GetClassNameW(Panel, Name, ARRAYSIZE(Name));
    const bool QuickSettings = wcscmp(Name, QuickSettingsClass) == 0;
    if (QuickSettings && ReadOpeningEdge(QuickSettingsEdge, Edge)) return true;
    if (IsShown(Panel)) return FindTaskbarEdge(MonitorFromWindow(Panel, MONITOR_DEFAULTTONEAREST), Edge);
    // Without the app the quick settings open at the main taskbar.
    if (QuickSettings) return false;

    // The calendar opens where the user clicked.
    POINT Cursor;
    if (!GetCursorPos(&Cursor)) return false;
    const HWND Taskbar = GetAncestor(WindowFromPoint(Cursor), GA_ROOT);
    return FindTaskbarEdge(MonitorFromWindow(Taskbar && IsTaskbar(Taskbar) ? Taskbar : Panel, MONITOR_DEFAULTTONEAREST), Edge);
}

LSTATUS WINAPI RegGetValueHook(HKEY Key, LPCWSTR SubKey, LPCWSTR Value, DWORD Flags, LPDWORD Type, PVOID Data, LPDWORD Size)
{
    const DWORD Capacity = Size ? *Size : 0;
    const LSTATUS Result = OriginalRegGetValue(Key, SubKey, Value, Flags, Type, Data, Size);
    DWORD Edge;
    if (Result == ERROR_SUCCESS && Value && Data && Capacity >= sizeof(DWORD) && _wcsicmp(Value, L"TaskbarLocation") == 0 && FindPanelEdge(Edge)) *static_cast<DWORD*>(Data) = Edge;
    return Result;
}

void Install()
{
    // The hook stays in memory, so the DLL must never unload.
    HMODULE Pinned;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&Install), &Pinned);
    void* Function = reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"kernelbase.dll"), "RegGetValueW"));
    if (!Function || MH_Initialize() != MH_OK) return;
    if (MH_CreateHook(Function, reinterpret_cast<void*>(RegGetValueHook), reinterpret_cast<void**>(&OriginalRegGetValue)) == MH_OK) MH_EnableHook(Function);
}
}

// Runs on the thread of a panel. The first message installs the hook.
extern "C" __declspec(dllexport) LRESULT CALLBACK PanelHookProc(int Code, WPARAM WParam, LPARAM LParam)
{
    static LONG Installed;
    if (Code >= 0 && !InterlockedExchange(&Installed, 1)) Install();
    return CallNextHookEx(nullptr, Code, WParam, LParam);
}
