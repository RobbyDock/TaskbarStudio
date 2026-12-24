#pragma once
#include "Shortcuts.h"

// How an app or a whole folder shows on the taskbar. The highest state of the items counts for the folder.
enum class AppState { Closed, Running, Active, Attention };

// Marks a window without a taskbar button, so that Explorer can add the button again when the app closes.
constexpr wchar_t FolderAppProperty[] = L"TaskbarStudio.FolderApp";

struct AppWindow
{
    HWND Window;
    std::wstring Title;
};

// Whether a program shows the windows of another one, such as SteamWebHelper for Steam.
// It is in the same folder or below it, and its name starts with the name of the other one.
inline bool IsHelperProgram(const std::wstring& Main, const std::wstring& Program)
{
    constexpr size_t ShortestName = 4;
    const size_t Slash = Main.find_last_of(L'\\');
    const size_t Dot = Main.find_last_of(L'.');
    const size_t NameStart = Program.find_last_of(L'\\');
    if (Slash == std::wstring::npos || Dot == std::wstring::npos || NameStart == std::wstring::npos || Dot < Slash + 1 + ShortestName || NameStart < Slash) return false;
    const size_t Length = Dot - Slash;
    return _wcsnicmp(Main.c_str(), Program.c_str(), Slash + 1) == 0 && _wcsnicmp(Main.c_str() + Slash, Program.c_str() + NameStart, Length) == 0;
}

// Moves the windows of apps in these folders from the taskbar into their folder.
// Owner gets Message when the state of an item changes.
void WatchFolderApps(const std::vector<Shortcut>& Folders, HWND Owner, UINT Message);

// Leaves the taskbar buttons alone for a moment. Explorer can crash when a button goes away while it builds a taskbar.
void HoldFolderApps(DWORD Time);

// Gives every window its own taskbar button again. Returns true when there were any.
bool StopFolderApps();

AppState GetStepState(const std::wstring& Step);
AppState GetFolderState(const Shortcut& Folder);

// Lists the open windows of an item. The one that was used last comes first.
std::vector<AppWindow> FindStepWindows(const std::wstring& Step);

// Puts the windows in the order in which they were opened, like the taskbar.
void SortByAge(std::vector<AppWindow>& Windows);
void SwitchToApp(HWND Window);

// Whether a window was in use before the user pressed the taskbar, which takes the focus.
bool WasActive(HWND Window);

// Takes these windows off the taskbar too, until the next call.
void SetParkedWindows(const std::vector<HWND>& Windows);

// Whether Windows gives this window a taskbar button.
bool HasTaskbarButton(HWND Window);

// Gets the step that opens the app of a window. It has the icon of the app.
std::wstring FindWindowStep(HWND Window);
