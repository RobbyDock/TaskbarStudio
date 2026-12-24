#include "Actions.h"
#include "Shared.h"
#include "Shortcuts.h"
#include <dwmapi.h>
#include <endpointvolume.h>
#include <mmdeviceapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <wrl/client.h>
#include <algorithm>
#include <cstdlib>
#include <thread>

namespace
{
// Explorer's command for showing or restoring the desktop.
constexpr WPARAM ToggleDesktopCommand = 407;
// Explorer's command for the desktop icons.
constexpr WPARAM ToggleIconsCommand = 0x7402;
constexpr DWORD ScreensOffDelay = 700;
constexpr wchar_t ThemeKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize";

constexpr ActionInfo Actions[] = {
    { L"", L"Nothing", L"", false },
    { L"\uE8FC", L"Show desktop", L"Hide or restore all windows", false },
    { L"\uE7C4", L"Task view", L"See your windows and desktops", false },
    { L"\uE9D9", L"Task Manager", L"See what is running", false },
    { L"\uE722", L"Take a screenshot", L"Open the snipping bar", false },
    { L"\uE793", L"Switch light and dark", L"Change the theme of Windows and apps", false },
    { L"\uE72E", L"Lock this PC", L"Go to the lock screen", false },
    { L"\uE7FB", L"Bring all windows here", L"Move the windows of the other displays to this one", false },
    { L"\uE9E9", L"Move all to the outer edges", L"Put every taskbar on the far side of its display", false },
    { L"\uE90E", L"Move all to the bottom", L"Put every taskbar in the usual place", false },
    { L"\uE7AD", L"Move to the next edge", L"Move this taskbar around the display", false },
    { L"\uED1A", L"Hide this taskbar automatically", L"Touch the edge to show it again", true },
    { L"\uE9D2", L"Status strip", L"Show live numbers on this taskbar", true },
    { L"\uE781", L"Edge light", L"Turn the light of this taskbar on or off", true },
    { L"\uE916", L"Focus timer", L"See the time that is left as a line on the taskbars", true },
    { L"\uE72E", L"Lock the taskbars", L"Stop the taskbars from moving by accident", true },
    { L"\uEC32", L"Keep this PC awake", L"The PC and its screens stay on until you turn this off", true },
    { L"\uE74F", L"Mute the sound", L"Turn off your speakers or headphones", true },
    { L"\uEC54", L"Mute the microphone", L"Turn the microphone off for every app", true },
    { L"\uF0E3", L"Clipboard history", L"Paste something that you copied earlier", false },
    { L"\uE76E", L"Emoji and symbols", L"Open the emoji panel", false },
    { L"\uE9E9", L"Quick settings", L"Open network, sound and other switches", false },
    { L"\uE7E8", L"Turn off the screens", L"Move the mouse to turn them on again", false },
    { L"\uE921", L"Clear this display", L"Minimize the windows on this display only", false },
    { L"\uE8AB", L"Swap with the next display", L"Make the windows of the two displays change places", false },
    { L"\uE840", L"Keep the front window on top", L"Pin or release the front window on this display", false },
    { L"\uE7B3", L"Show hidden files", L"For File Explorer and the desktop", true },
    { L"\uE8AC", L"Show file extensions", L"Show endings such as .txt in file names", true },
    { L"\uE80A", L"Show desktop icons", L"Hide them for a clean desktop", true },
    { L"\uE896", L"Open Downloads", L"Go straight to your downloaded files", false },
    { L"\uE74D", L"Empty the Recycle Bin", L"Windows asks before it deletes anything", false },
    { L"\uE72C", L"Restart File Explorer", L"Helps when the taskbar misbehaves. Closes open folder windows", false },
};
static_assert(ARRAYSIZE(Actions) == ActionCount);

void SwitchTheme()
{
    DWORD Light = 1;
    DWORD Size = sizeof(Light);
    RegGetValueW(HKEY_CURRENT_USER, ThemeKey, L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &Light, &Size);
    const DWORD Next = !Light;
    for (const wchar_t* Name : { L"AppsUseLightTheme", L"SystemUsesLightTheme" }) RegSetKeyValueW(HKEY_CURRENT_USER, ThemeKey, Name, REG_DWORD, &Next, sizeof(Next));
    // SendNotifyMessage cannot pass a string to other processes.
    DWORD_PTR Result;
    SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, reinterpret_cast<LPARAM>(L"ImmersiveColorSet"), SMTO_ABORTIFHUNG, 200, &Result);
}

// Whether this counts as an open app window.
bool IsOpenWindow(HWND Window)
{
    BOOL Cloaked = FALSE;
    DwmGetWindowAttribute(Window, DWMWA_CLOAKED, &Cloaked, sizeof(Cloaked));
    if (Cloaked || !IsWindowVisible(Window) || IsIconic(Window) || IsHungAppWindow(Window) || GetWindow(Window, GW_OWNER) || !GetWindowTextLengthW(Window) ||
        (GetWindowLongW(Window, GWL_EXSTYLE) & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)))
    {
        return false;
    }
    wchar_t Name[64] = L"";
    GetClassNameW(Window, Name, ARRAYSIZE(Name));
    return wcscmp(Name, L"Progman") != 0 && wcscmp(Name, L"WorkerW") != 0;
}

BOOL CALLBACK AddOpenWindow(HWND Window, LPARAM Context)
{
    if (IsOpenWindow(Window)) reinterpret_cast<std::vector<HWND>*>(Context)->push_back(Window);
    return TRUE;
}

// Lists open windows, front to back. Without a display it lists all of them.
std::vector<HWND> FindOpenWindows(HMONITOR Monitor)
{
    std::vector<HWND> Windows;
    EnumWindows(AddOpenWindow, reinterpret_cast<LPARAM>(&Windows));
    if (Monitor) std::erase_if(Windows, [&](HWND Window) { return MonitorFromWindow(Window, MONITOR_DEFAULTTONEAREST) != Monitor; });
    return Windows;
}

void MoveWindowToDisplay(HWND Window, HMONITOR Target)
{
    const HMONITOR Source = MonitorFromWindow(Window, MONITOR_DEFAULTTONEAREST);
    if (Source == Target) return;
    MONITORINFO From = { sizeof(From) };
    MONITORINFO To = { sizeof(To) };
    RECT Area;
    const bool Maximized = IsZoomed(Window) != FALSE;
    if (Maximized) ShowWindow(Window, SW_SHOWNOACTIVATE);
    if (!GetMonitorInfoW(Source, &From) || !GetMonitorInfoW(Target, &To) || !GetWindowRect(Window, &Area)) return;
    const RECT Next = MoveToDisplay(Area, From.rcWork, To.rcWork);
    SetWindowPos(Window, nullptr, Next.left, Next.top, Next.right - Next.left, Next.bottom - Next.top, SWP_NOZORDER | SWP_NOACTIVATE);
    if (Maximized) ShowWindow(Window, SW_MAXIMIZE);
}

BOOL CALLBACK AddDisplay(HMONITOR Monitor, HDC, LPRECT, LPARAM Context)
{
    reinterpret_cast<std::vector<HMONITOR>*>(Context)->push_back(Monitor);
    return TRUE;
}

void SwapDisplays(HMONITOR Monitor)
{
    std::vector<HMONITOR> Displays;
    EnumDisplayMonitors(nullptr, nullptr, AddDisplay, reinterpret_cast<LPARAM>(&Displays));
    const auto Here = std::find(Displays.begin(), Displays.end(), Monitor);
    if (Here == Displays.end() || Displays.size() < 2) return;
    const HMONITOR Next = Here + 1 == Displays.end() ? Displays[0] : *(Here + 1);
    const std::vector<HWND> Leaving = FindOpenWindows(Monitor);
    const std::vector<HWND> Coming = FindOpenWindows(Next);
    for (HWND Window : Leaving) MoveWindowToDisplay(Window, Next);
    for (HWND Window : Coming) MoveWindowToDisplay(Window, Monitor);
}

void ToggleOnTop(HMONITOR Monitor)
{
    const std::vector<HWND> Windows = FindOpenWindows(Monitor);
    if (Windows.empty()) return;
    const bool Pinned = GetWindowLongW(Windows[0], GWL_EXSTYLE) & WS_EX_TOPMOST;
    SetWindowPos(Windows[0], Pinned ? HWND_NOTOPMOST : HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

Microsoft::WRL::ComPtr<IAudioEndpointVolume> OpenVolume(bool Microphone)
{
    Microsoft::WRL::ComPtr<IMMDeviceEnumerator> Devices;
    Microsoft::WRL::ComPtr<IMMDevice> Device;
    Microsoft::WRL::ComPtr<IAudioEndpointVolume> Volume;
    if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&Devices))) && SUCCEEDED(Devices->GetDefaultAudioEndpoint(Microphone ? eCapture : eRender, Microphone ? eCommunications : eConsole, &Device)))
    {
        Device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(Volume.GetAddressOf()));
    }
    return Volume;
}

bool IsMuted(bool Microphone)
{
    BOOL Muted = FALSE;
    const auto Volume = OpenVolume(Microphone);
    return Volume && SUCCEEDED(Volume->GetMute(&Muted)) && Muted;
}

void ToggleMute(bool Microphone)
{
    if (const auto Volume = OpenVolume(Microphone)) Volume->SetMute(!IsMuted(Microphone), nullptr);
}

bool IsFileOptionOn(DWORD Option)
{
    SHELLSTATEW State = {};
    SHGetSetSettings(&State, Option, FALSE);
    return Option == SSF_SHOWEXTENSIONS ? State.fShowExtensions : State.fShowAllObjects;
}

void ToggleFileOption(DWORD Option)
{
    SHELLSTATEW State = {};
    const bool On = !IsFileOptionOn(Option);
    if (Option == SSF_SHOWEXTENSIONS) State.fShowExtensions = On;
    else State.fShowAllObjects = On;
    SHGetSetSettings(&State, Option, TRUE);
    // Refresh the File Explorer windows that are open.
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
}

BOOL CALLBACK FindDesktopView(HWND Window, LPARAM Result)
{
    HWND View = FindWindowExW(Window, nullptr, L"SHELLDLL_DefView", nullptr);
    if (View) *reinterpret_cast<HWND*>(Result) = View;
    return !View;
}

HWND GetDesktopView()
{
    HWND View = nullptr;
    EnumWindows(FindDesktopView, reinterpret_cast<LPARAM>(&View));
    return View;
}

bool KeepsAwake;

// Windows forgets this when the app closes.
void ToggleAwake()
{
    KeepsAwake = !KeepsAwake;
    SetThreadExecutionState(ES_CONTINUOUS | (KeepsAwake ? ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED : 0));
}

// Any mouse movement would wake the screens, so let the click settle first.
void TurnScreensOff()
{
    std::thread([]
    {
        Sleep(ScreensOffDelay);
        DWORD_PTR Result;
        SendMessageTimeoutW(FindWindowW(AppWindowClassName, nullptr), WM_SYSCOMMAND, SC_MONITORPOWER, 2, SMTO_ABORTIFHUNG, 2000, &Result);
    }).detach();
}

// Windows starts Explorer again when the taskbar closes this way.
void RestartExplorer()
{
    DWORD Process = 0;
    GetWindowThreadProcessId(FindWindowW(L"Shell_TrayWnd", nullptr), &Process);
    if (HANDLE Explorer = Process ? OpenProcess(PROCESS_TERMINATE, FALSE, Process) : nullptr)
    {
        TerminateProcess(Explorer, 1);
        CloseHandle(Explorer);
    }
}
}

const ActionInfo& GetActionInfo(int Id) { return Actions[Id > 0 && Id < ActionCount ? Id : 0]; }

const std::vector<ActionGroup>& GetActionGroups()
{
    static const std::vector<ActionGroup> Groups = {
        { L"Windows and displays", L"Show the desktop, move windows between displays or keep one on top", L"\uE7F4", { ActionDesktop, ActionTaskView, ActionGather, ActionClearDisplay, ActionSwapDisplays, ActionOnTop } },
        { L"Quick tools", L"Screenshots, clipboard history, emoji and a focus timer", L"\uE90F", { ActionScreenshot, ActionClipboard, ActionEmoji, ActionQuickSettings, ActionTaskManager, ActionFocus } },
        { L"Sound, screen and power", L"Mute, keep the PC awake or turn off the screens", L"\uE7E8", { ActionMute, ActionMuteMicrophone, ActionKeepAwake, ActionScreensOff, ActionTheme, ActionLockPc } },
        { L"Files and desktop", L"Downloads, Recycle Bin, hidden files and desktop icons", L"\uE8B7", { ActionDownloads, ActionRecycleBin, ActionDesktopIcons, ActionHiddenFiles, ActionExtensions, ActionRestartExplorer } },
        { L"Taskbars", L"Move, hide or light up the taskbars", L"\uE90E", { ActionOuterEdges, ActionAllBottom, ActionNextEdge, ActionAutoHide, ActionStrip, ActionLight } },
    };
    return Groups;
}

bool IsWindowsActionOn(int Id)
{
    switch (Id)
    {
    case ActionKeepAwake: return KeepsAwake;
    case ActionMute: return IsMuted(false);
    case ActionMuteMicrophone: return IsMuted(true);
    case ActionHiddenFiles: return IsFileOptionOn(SSF_SHOWALLOBJECTS);
    case ActionExtensions: return IsFileOptionOn(SSF_SHOWEXTENSIONS);
    case ActionDesktopIcons:
    {
        HWND View = GetDesktopView();
        return View && IsWindowVisible(FindWindowExW(View, nullptr, L"SysListView32", nullptr));
    }
    default: return false;
    }
}

bool RunWindowsAction(int Id, HMONITOR Monitor)
{
    switch (Id)
    {
    case ActionDesktop: PostMessageW(FindWindowW(L"Shell_TrayWnd", nullptr), WM_COMMAND, ToggleDesktopCommand, 0); return true;
    case ActionTaskView: PressKeys({ VK_LWIN, VK_TAB }); return true;
    case ActionTaskManager: RunSteps({ L"%SystemRoot%\\System32\\Taskmgr.exe" }); return true;
    case ActionScreenshot: RunSteps({ L"ms-screenclip:" }); return true;
    case ActionTheme: SwitchTheme(); return true;
    case ActionLockPc: LockWorkStation(); return true;
    case ActionGather: for (HWND Window : FindOpenWindows(nullptr)) MoveWindowToDisplay(Window, Monitor); return true;
    case ActionKeepAwake: ToggleAwake(); return true;
    case ActionMute: ToggleMute(false); return true;
    case ActionMuteMicrophone: ToggleMute(true); return true;
    case ActionClipboard: PressKeys({ VK_LWIN, L'V' }); return true;
    case ActionEmoji: PressKeys({ VK_LWIN, VK_OEM_PERIOD }); return true;
    case ActionQuickSettings: PressKeys({ VK_LWIN, L'A' }); return true;
    case ActionScreensOff: TurnScreensOff(); return true;
    case ActionClearDisplay: for (HWND Window : FindOpenWindows(Monitor)) ShowWindowAsync(Window, SW_SHOWMINNOACTIVE); return true;
    case ActionSwapDisplays: SwapDisplays(Monitor); return true;
    case ActionOnTop: ToggleOnTop(Monitor); return true;
    case ActionHiddenFiles: ToggleFileOption(SSF_SHOWALLOBJECTS); return true;
    case ActionExtensions: ToggleFileOption(SSF_SHOWEXTENSIONS); return true;
    case ActionDesktopIcons: PostMessageW(GetDesktopView(), WM_COMMAND, ToggleIconsCommand, 0); return true;
    case ActionDownloads: RunSteps({ L"shell:Downloads" }); return true;
    case ActionRecycleBin: std::thread([] { SHEmptyRecycleBinW(nullptr, nullptr, 0); }).detach(); return true;
    case ActionRestartExplorer: RestartExplorer(); return true;
    default: return false;
    }
}

void PressKeys(const std::vector<WORD>& Keys)
{
    std::vector<INPUT> Inputs;
    const auto Add = [&](WORD Key, DWORD Flags)
    {
        INPUT Input = {};
        Input.type = INPUT_KEYBOARD;
        Input.ki.wVk = Key;
        Input.ki.dwFlags = Flags | (Key == VK_LEFT || Key == VK_RIGHT || Key == VK_LWIN ? KEYEVENTF_EXTENDEDKEY : 0);
        Inputs.push_back(Input);
    };
    for (const WORD Key : Keys) Add(Key, 0);
    for (auto Key = Keys.rbegin(); Key != Keys.rend(); ++Key) Add(*Key, KEYEVENTF_KEYUP);
    SendInput(static_cast<UINT>(Inputs.size()), Inputs.data(), sizeof(INPUT));
}

void SwitchDesktop(int Steps) { PressKeys({ VK_LWIN, VK_CONTROL, static_cast<WORD>(Steps > 0 ? VK_LEFT : VK_RIGHT) }); }

RECT MoveToDisplay(const RECT& Window, const RECT& From, const RECT& To)
{
    const long Width = std::min(Window.right - Window.left, To.right - To.left);
    const long Height = std::min(Window.bottom - Window.top, To.bottom - To.top);
    const auto Map = [](long Start, long Size, long FromStart, long FromEnd, long ToStart, long ToEnd)
    {
        const long Free = std::max(1L, FromEnd - FromStart - Size);
        const double Place = std::clamp(static_cast<double>(Start - FromStart) / Free, 0.0, 1.0);
        return ToStart + static_cast<long>(Place * (ToEnd - ToStart - Size));
    };
    const long Left = Map(Window.left, Width, From.left, From.right, To.left, To.right);
    const long Top = Map(Window.top, Height, From.top, From.bottom, To.top, To.bottom);
    return { Left, Top, Left + Width, Top + Height };
}

std::vector<DWORD> GetOuterEdges(const std::vector<RECT>& Monitors)
{
    RECT Desktop = {};
    for (const RECT& Monitor : Monitors) UnionRect(&Desktop, &Desktop, &Monitor);
    const long CenterX = (Desktop.left + Desktop.right) / 2;
    const long CenterY = (Desktop.top + Desktop.bottom) / 2;
    std::vector<DWORD> Edges;
    for (const RECT& Monitor : Monitors)
    {
        const long X = (Monitor.left + Monitor.right) / 2 - CenterX;
        const long Y = (Monitor.top + Monitor.bottom) / 2 - CenterY;
        if (std::abs(X) >= std::abs(Y) && X != 0) Edges.push_back(X < 0 ? 0 : 2);
        else Edges.push_back(Y < 0 ? 1 : 3);
    }
    return Edges;
}
