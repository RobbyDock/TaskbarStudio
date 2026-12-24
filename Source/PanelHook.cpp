// Runs inside the Windows processes of the quick settings and the calendar, and tells them the edge of the taskbar they belong to.
#include "PanelEdge.h"
#include <dwmapi.h>
#include <MinHook.h>

namespace
{
decltype(&RegGetValueW) OriginalRegGetValue;

struct PanelSearch
{
    HWND Shown;
    bool QuickSettings;
};

BOOL CALLBACK FindPanel(HWND Window, LPARAM Context)
{
    auto Search = reinterpret_cast<PanelSearch*>(Context);
    wchar_t Name[64] = L"";
    GetClassNameW(Window, Name, ARRAYSIZE(Name));
    const bool QuickSettings = wcscmp(Name, QuickSettingsClass) == 0;
    if (!QuickSettings && wcscmp(Name, CalendarClass) != 0) return TRUE;
    if (QuickSettings) Search->QuickSettings = true;

    // Some windows of these processes are only one pixel in size.
    RECT Area = {};
    DWORD Cloaked = 0;
    GetWindowRect(Window, &Area);
    DwmGetWindowAttribute(Window, DWMWA_CLOAKED, &Cloaked, sizeof(Cloaked));
    if (IsWindowVisible(Window) && !Cloaked && Area.right - Area.left > 1) Search->Shown = Window;
    return TRUE;
}

bool FindPanelEdge(DWORD& Edge)
{
    PanelSearch Search = {};
    EnumThreadWindows(GetCurrentThreadId(), FindPanel, reinterpret_cast<LPARAM>(&Search));
    if (Search.QuickSettings && ReadOpeningEdge(QuickSettingsEdge, Edge)) return true;
    if (Search.Shown) return FindTaskbarEdge(MonitorFromWindow(Search.Shown, MONITOR_DEFAULTTONEAREST), Edge);
    // Without the app the quick settings open at the main taskbar.
    if (Search.QuickSettings) return false;

    // The calendar opens on the display with the mouse pointer. The first time it asks before it has a window.
    POINT Cursor;
    return GetCursorPos(&Cursor) && FindTaskbarEdge(MonitorFromPoint(Cursor, MONITOR_DEFAULTTONEAREST), Edge);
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
