// The tray app. Keeps the settings for each display and passes them to the DLLs in Explorer and Start.
#include "Shared.h"
#include "Actions.h"
#include "AppId.h"
#include "AutoHide.h"
#include "Backup.h"
#include "FunctionNames.h"
#include "CrashGuard.h"
#include "ExplorerLink.h"
#include "FolderApps.h"
#include "FolderLinks.h"
#include "FolderWindow.h"
#include "Media.h"
#include "MediaCard.h"
#include "MenuState.h"
#include "Overlay.h"
#include "PanelLink.h"
#include "RetryDelay.h"
#include "SavedState.h"
#include "SettingsStore.h"
#include "SettingsWindow.h"
#include "Shortcuts.h"
#include "SiteIcons.h"
#include "Sound.h"
#include "StartMenuLink.h"
#include "StartRecord.h"
#include "StepIcon.h"
#include "Symbols.h"
#include "SystemPanels.h"
#include "TaskbarDrag.h"
#include "TaskbarSpace.h"
#include "TaskbarWindows.h"
#include "Theme.h"
#include "VolumeMeter.h"
#include "Shelf.h"
#include "WindowPreview.h"
#include "WindowsVersion.h"
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <algorithm>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace
{
constexpr wchar_t AppName[] = L"Taskbar Studio";
constexpr wchar_t ExplorerKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced";
constexpr wchar_t RunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t SearchKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Search";
constexpr wchar_t BackgroundArgument[] = L"--background";

// Explorer's private message for a changed taskbar setting. 6 is the location.
constexpr UINT TaskbarSettingMessage = 0x5CA;
constexpr WPARAM TaskbarSettingLocation = 6;

constexpr UINT TrayIconMessage = WM_APP + 1;
constexpr UINT OffsetsReadyMessage = WM_APP + 2;
constexpr UINT StartExitMessage = WM_APP + 3;
constexpr UINT ExplorerMessage = WM_APP + 4;
constexpr UINT FolderMessage = WM_APP + 5;
constexpr UINT FolderDropMessage = WM_APP + 6;
constexpr UINT FolderStateMessage = WM_APP + 7;
constexpr UINT SiteIconMessage = WM_APP + 8;
constexpr UINT MediaMessage = WM_APP + 9;
constexpr UINT MediaClickMessage = WM_APP + 10;
constexpr UINT TrayClickMessage = WM_APP + 11;
constexpr UINT ShelfClickMessage = WM_APP + 12;
constexpr UINT HoverInterval = 60;
constexpr UINT_PTR ApplyTimer = 1;
constexpr UINT_PTR StartTimer = 2;
constexpr UINT_PTR MenuTimer = 3;
constexpr UINT_PTR AutoHideTimer = 4;
constexpr UINT_PTR FocusTimer = 5;
constexpr UINT_PTR FolderTimer = 6;
constexpr UINT_PTR PinTimer = 7;
constexpr UINT_PTR StateTimer = 8;
constexpr UINT_PTR RetryTimer = 9;
constexpr UINT_PTR CheckTimer = 10;
constexpr UINT ApplyDelay = 700;
constexpr UINT StartDelay = 500;
constexpr UINT MenuDelay = 1000;
constexpr UINT CheckDelay = 4000;
constexpr DWORD RebuildTime = 2000;
constexpr DWORD ButtonTime = 700;
constexpr int MenuAttemptLimit = 5;
constexpr UINT FolderInterval = 120;
// Explorer can lose the icons of the pinned folders while Windows signs in, so it is asked more than once.
constexpr UINT PinDelays[] = { 8000, 30000, 120000 };
constexpr UINT StateInterval = 2000;
constexpr int WatchedActions[] = { ActionMute, ActionMuteMicrophone, ActionHiddenFiles, ActionExtensions, ActionDesktopIcons };
constexpr ULONGLONG FolderHoverTime = 400;
constexpr int FolderHoverRange = 12;
constexpr int ButtonDragDistance = 4;

constexpr UINT CommandOpen = 1;
constexpr UINT CommandExit = 2;

// Taskbar settings of Windows. The first ones can differ per display.
enum GlobalSetting { SettingShowOnAll = DisplaySettingCount, SettingAppsOn, SettingLabelsMain, SettingLabelsOther, SettingSeconds, SettingCount };
enum Option { OptionEnabled = 100, OptionDrag, OptionStartup, OptionAutoHide, OptionLock, OptionFocusLength, OptionSpeakers, OptionTray, OptionShelf, OptionSaveSetup, OptionOpenSetup, OptionUndoSetup, OptionWindowsPage };

// The app's own settings that can differ per display.
constexpr int FirstExtra = 200;
enum Extra { ExtraAutoHide = FirstExtra, ExtraLight, ExtraTint, ExtraStrip, ExtraFolders, ExtraLightPaint, ExtraLightIntensity, ExtraLightSide, ExtraLightCustom, ExtraTintCustom, ExtraMedia, ExtraEnd };
struct ExtraInfo
{
    const wchar_t* Section;
    int Highest;
    int Default;
};
constexpr int DefaultColor = RGB(0x2F, 0xA8, 0xFF);
constexpr ExtraInfo Extras[] = {
    { L"AutoHide", 1, 0 }, { L"EdgeLight", LightCount - 1, 0 }, { L"Tint", TintCount - 1, 0 }, { L"StatusStrip", StripCount - 1, 0 }, { L"Folders", 1, 1 },
    { L"EdgeLightColor", PaintCount - 1, PaintAccent }, { L"EdgeLightIntensity", LightPercent, 30 }, { L"EdgeLightSide", SideCount - 1, SideDesktop },
    { L"EdgeLightCustom", 0xFFFFFF, DefaultColor }, { L"TintCustom", 0xFFFFFF, DefaultColor },
    { L"Media", 1, 0 },
};
static_assert(ARRAYSIZE(Extras) == ExtraEnd - FirstExtra);

// Mouse gestures on an empty part of a taskbar.
constexpr int FirstGesture = 300;
enum GestureSetting { GestureMiddleClick = FirstGesture, GestureDoubleClick, GestureScroll, GestureEnd };
constexpr const wchar_t* GestureNames[] = { L"MiddleClick", L"DoubleClick", L"Scroll" };
enum ScrollMode { ScrollNothing, ScrollVolume, ScrollDesktops, ScrollCount };

// Built-in actions keep their own number in the menu. The user's shortcuts come after them.
constexpr int FirstMenuAction = 400;
constexpr int FirstShortcut = 1000;
constexpr int HighestCommand = FirstShortcut + ShortcutStore::HighestId;
constexpr wchar_t FolderPage[] = L"Folders";
constexpr wchar_t ShortcutPage[] = L"Shortcuts";
constexpr wchar_t GestureSection[] = L"Gestures";
constexpr wchar_t MenuSection[] = L"Menu";
constexpr wchar_t FocusSection[] = L"Focus";
constexpr wchar_t SoundSection[] = L"SoundDevice";
constexpr wchar_t RecentSection[] = L"RecentColors";
constexpr int MaxRecentColors = 5;
// Groups of ready-made menu items.
constexpr int FirstMenuGroup = 500;
constexpr int DefaultFocusMinutes = 25;
constexpr int LongestFocus = 240;

struct SettingInfo
{
    const wchar_t* Key;
    const wchar_t* Name;
    int Default;
    int Highest;
};

constexpr SettingInfo Settings[] = {
    { ExplorerKey, L"TaskbarLocation", ABE_BOTTOM, ABE_BOTTOM },
    { ExplorerKey, L"TaskbarAl", 1, 1 },
    { ExplorerKey, L"TaskbarSize", 0, 1 },
    { ExplorerKey, L"IconSizePreference", 2, 2 },
    { SearchKey, L"SearchboxTaskbarMode", 2, 3 },
    { ExplorerKey, L"ShowTaskViewButton", 1, 1 },
    { ExplorerKey, L"TaskbarBadges", 1, 1 },
    { ExplorerKey, L"TaskbarFlashing", 1, 1 },
    { ExplorerKey, L"TaskbarSn", 1, 1 },
    { ExplorerKey, L"TaskbarSd", 1, 1 },
    { ExplorerKey, L"MMTaskbarEnabled", 1, 1 },
    { ExplorerKey, L"MMTaskbarMode", 0, 2 },
    { ExplorerKey, L"TaskbarGlomLevel", 0, 2 },
    { ExplorerKey, L"MMTaskbarGlomLevel", 0, 2 },
    { ExplorerKey, L"ShowSecondsInSystemClock", 0, 1 },
};
static_assert(ARRAYSIZE(Settings) == SettingCount);

const std::vector<const wchar_t*> TaskbarNames = TaskbarFunctionNames();
const std::vector<const wchar_t*> ViewNames = ViewFunctionNames();

struct MonitorEntry
{
    HMONITOR Handle;
    std::wstring DeviceId;
    std::wstring Number;
    RECT Bounds;
    bool Primary;
};

struct ResolveResult
{
    ResolveStatus Status;
    ModuleOffsets Taskbar;
    ModuleOffsets View;
    std::wstring Error;
};

HINSTANCE Instance;
HWND MainWindow;
UINT TaskbarCreatedMessage;
UINT RequestMessage;
std::wstring AppPath;
std::wstring AppFolder;
std::wstring DataFolder;
SettingsStore Store;
ShortcutStore UserShortcuts;
ShortcutStore UserFolders;
FolderLinks Links;
size_t PinRefreshes;
Microsoft::WRL::ComPtr<IUIAutomation> TaskbarReader;
std::wstring StatusText;
HICON TrayIcon;
HMODULE ExplorerModule;
HMODULE StartModule;
SharedState* Shared;
MenuState* SharedMenu;
ULONGLONG FocusEnd;
ModuleOffsets TaskbarOffsets;
ModuleOffsets ViewOffsets;
bool OffsetsReady;
bool Resolving;
// Failed downloads so far. The timer starts the next try.
int FailedDownloads;
bool WaitToResolve;
// Set when Explorer kept closing with this version of the taskbar.
bool Paused;
bool PlacesCorrected;
int LastWindowsValues[SettingCount];
bool OffsetsRefreshed;
int MenuAttempts;
CrashGuard Guard;
WindowsSupport Support;
std::vector<SoundDevice> Speakers;
UINT_PTR HoverTimer;

BOOL CALLBACK AddMonitor(HMONITOR Monitor, HDC, LPRECT, LPARAM Context)
{
    auto Monitors = reinterpret_cast<std::vector<MonitorEntry>*>(Context);
    MONITORINFOEXW Info = {};
    Info.cbSize = sizeof(Info);
    wchar_t DeviceId[128];
    if (GetMonitorInfoW(Monitor, &Info) && GetMonitorDeviceId(Monitor, DeviceId) && Monitors->size() < MaxMonitors)
    {
        const wchar_t* Number = wcsstr(Info.szDevice, L"DISPLAY");
        Monitors->push_back({ Monitor, DeviceId, Number ? Number + 7 : L"?", Info.rcMonitor, (Info.dwFlags & MONITORINFOF_PRIMARY) != 0 });
    }
    return TRUE;
}

std::vector<MonitorEntry> GetMonitors()
{
    std::vector<MonitorEntry> Monitors;
    EnumDisplayMonitors(nullptr, nullptr, AddMonitor, reinterpret_cast<LPARAM>(&Monitors));
    return Monitors;
}

bool IsEnabled() { return !Paused && Store.ReadFlag(L"Enabled"); }

int ReadWindowsValue(int Id)
{
    const SettingInfo& Setting = Settings[Id];
    DWORD Value = 0;
    DWORD Size = sizeof(Value);
    if (RegGetValueW(HKEY_CURRENT_USER, Setting.Key, Setting.Name, RRF_RT_REG_DWORD, nullptr, &Value, &Size) != ERROR_SUCCESS || Value > static_cast<DWORD>(Setting.Highest)) return Setting.Default;
    return static_cast<int>(Value);
}

void WriteWindowsValue(int Id, int Value)
{
    const SettingInfo& Setting = Settings[Id];
    const DWORD Data = static_cast<DWORD>(Value);
    if (RegSetKeyValueW(HKEY_CURRENT_USER, Setting.Key, Setting.Name, REG_DWORD, &Data, sizeof(Data)) != ERROR_SUCCESS) return;
    LastWindowsValues[Id] = Value;
    HWND Taskbar = FindWindowW(L"Shell_TrayWnd", nullptr);
    if (!Taskbar) return;
    DWORD_PTR Result;
    if (Id == SettingEdge) SendMessageTimeoutW(Taskbar, TaskbarSettingMessage, TaskbarSettingLocation, Value, SMTO_ABORTIFHUNG, 5000, &Result);
    else SendMessageTimeoutW(Taskbar, WM_SETTINGCHANGE, 0, reinterpret_cast<LPARAM>(L"TraySettings"), SMTO_ABORTIFHUNG, 5000, &Result);
}

const wchar_t* GetSection(int Id) { return Id < DisplaySettingCount ? DisplaySettingSection(Id) : Settings[Id].Name; }

// Returns false when the display follows the Windows setting.
bool ReadOverride(int Id, const std::wstring& DeviceId, int& Value)
{
    return Store.ReadValue(GetSection(Id), DeviceId, Settings[Id].Highest, Value);
}

void WriteOverride(int Id, const std::wstring& DeviceId, int Value)
{
    Store.WriteValue(GetSection(Id), DeviceId, Value);
}

void ClearOverride(int Id, const std::wstring& DeviceId)
{
    Store.ClearValue(GetSection(Id), DeviceId);
}

int ReadValue(int Id, const MonitorEntry& Monitor)
{
    int Value = ReadWindowsValue(Id);
    if (Id < DisplaySettingCount && !Monitor.Primary && IsEnabled()) ReadOverride(Id, Monitor.DeviceId, Value);
    return Value;
}

void ShowNotification(const std::wstring& Text, DWORD Icon = NIIF_WARNING)
{
    NOTIFYICONDATAW Data = { sizeof(Data) };
    Data.hWnd = MainWindow;
    Data.uID = 1;
    Data.uFlags = NIF_INFO;
    Data.dwInfoFlags = Icon;
    wcscpy_s(Data.szInfoTitle, AppName);
    wcsncpy_s(Data.szInfo, Text.c_str(), _TRUNCATE);
    Shell_NotifyIconW(NIM_MODIFY, &Data);
}

void SetStatus(const std::wstring& Text, bool Problem)
{
    if (Problem && Text != StatusText) ShowNotification(Text);
    StatusText = Text;
    RefreshSettingsWindow();
}

void AddTrayIcon()
{
    NOTIFYICONDATAW Data = { sizeof(Data) };
    Data.hWnd = MainWindow;
    Data.uID = 1;
    Data.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    Data.uCallbackMessage = TrayIconMessage;
    Data.hIcon = TrayIcon;
    wcscpy_s(Data.szTip, AppName);
    Shell_NotifyIconW(NIM_ADD, &Data);
}

void RemoveTrayIcon()
{
    NOTIFYICONDATAW Data = { sizeof(Data) };
    Data.hWnd = MainWindow;
    Data.uID = 1;
    Shell_NotifyIconW(NIM_DELETE, &Data);
}

HICON CreateTrayIcon()
{
    constexpr int Size = 32;
    HDC Screen = GetDC(nullptr);
    HDC Context = CreateCompatibleDC(Screen);
    BITMAPINFO Info = {};
    Info.bmiHeader = { sizeof(BITMAPINFOHEADER), Size, -Size, 1, 32, BI_RGB };
    DWORD* Pixels = nullptr;
    HBITMAP Color = CreateDIBSection(Context, &Info, DIB_RGB_COLORS, reinterpret_cast<void**>(&Pixels), nullptr, 0);
    HBITMAP Mask = CreateBitmap(Size, Size, 1, 1, nullptr);
    HICON Icon = nullptr;
    if (Color && Mask && Pixels)
    {
        for (int Y = 0; Y < Size; Y++)
        {
            for (int X = 0; X < Size; X++)
            {
                const bool Panel = Y >= 6 && Y < 26 && ((X >= 1 && X < 15) || (X >= 17 && X < 31));
                const bool Bar = Panel && (X < 5 || X >= 27);
                Pixels[Y * Size + X] = Bar ? 0xFF2F8CFF : Panel ? 0xFFE6E9EF : 0;
            }
        }
        ICONINFO IconInfo = { TRUE, 0, 0, Mask, Color };
        Icon = CreateIconIndirect(&IconInfo);
    }
    if (Color) DeleteObject(Color);
    if (Mask) DeleteObject(Mask);
    DeleteDC(Context);
    ReleaseDC(nullptr, Screen);
    return Icon ? Icon : LoadIconW(nullptr, IDI_APPLICATION);
}

// The first run on a Windows build downloads its symbols, so it must not block the app.
void ResolveInBackground()
{
    if (Resolving || WaitToResolve) return;
    Resolving = true;
    SetStatus(L"Preparing for this Windows version...", false);
    std::thread([Modules = FindTaskbarModules(), Folder = DataFolder, Owner = MainWindow]
    {
        auto Result = new ResolveResult();
        Result->Status = ResolveOffsets(Folder, Modules.Taskbar, TaskbarNames, RequiredTaskbarFunctionCount, Result->Taskbar, Result->Error);

        // The right-click menu is optional.
        std::wstring Ignored;
        if (Result->Status == ResolveStatus::Found && ResolveOffsets(Folder, Modules.View, ViewNames, ViewFunctionCount, Result->View, Ignored) != ResolveStatus::Found) Result->View = {};
        if (!PostMessageW(Owner, OffsetsReadyMessage, 0, reinterpret_cast<LPARAM>(Result))) delete Result;
    }).detach();
}

void ReadKnownOffsets()
{
    const TaskbarModules Modules = FindTaskbarModules();
    OffsetsReady = ReadCachedOffsets(DataFolder, Modules.Taskbar, TaskbarNames, RequiredTaskbarFunctionCount, TaskbarOffsets);
    const bool MenuReady = ReadCachedOffsets(DataFolder, Modules.View, ViewNames, ViewFunctionCount, ViewOffsets);
    if (OffsetsReady && !MenuReady) ResolveInBackground();
}

constexpr wchar_t PausedText[] = L"Turned off because Explorer kept closing, or because you held Ctrl and Shift while it started. To try again, turn on Allow different settings per display under Multiple displays.";

// Try again after an update.
void UpdatePause()
{
    Paused = OffsetsReady && GetStartLevel(ReadStartRecord(), TaskbarOffsets.TimeDateStamp) >= StartOff;
    if (Paused) SetStatus(PausedText, true);
}

void ClearPause()
{
    Paused = false;
    RegDeleteKeyValueW(HKEY_CURRENT_USER, StartRecordKey, L"Starts");
}

// Lists the connected displays first, then the others that have settings.
std::vector<std::wstring> GetKnownDevices(const std::vector<MonitorEntry>& Monitors)
{
    std::vector<std::wstring> Devices;
    const auto Add = [&](const std::wstring& Device)
    {
        const bool Known = std::any_of(Devices.begin(), Devices.end(), [&](const std::wstring& Other) { return _wcsicmp(Other.c_str(), Device.c_str()) == 0; });
        if (!Known && Devices.size() < MaxMonitors && Device.size() < ARRAYSIZE(MonitorSettings::DeviceId)) Devices.push_back(Device);
    };
    for (const MonitorEntry& Monitor : Monitors) Add(Monitor.DeviceId);

    std::vector<const wchar_t*> Sections;
    for (int Id = 0; Id < DisplaySettingCount; Id++) Sections.push_back(GetSection(Id));
    for (const std::wstring& Device : Store.ReadDevices(Sections)) Add(Device);
    return Devices;
}

// Shares everything a new Explorer needs to start with the right settings.
void ShareSettings(bool Enabled, bool Rebuild, const std::vector<MonitorEntry>& Monitors)
{
    Shared->Version = 0;
    Shared->Enabled = Enabled;
    Shared->Rebuild = Rebuild;
    Shared->Taskbar = TaskbarOffsets;
    Shared->View = ViewOffsets;
    Shared->MonitorCount = 0;
    for (const std::wstring& Device : GetKnownDevices(Monitors))
    {
        MonitorSettings& Target = Shared->Monitors[Shared->MonitorCount++];
        wcscpy_s(Target.DeviceId, Device.c_str());
        for (int Id = 0; Id < DisplaySettingCount; Id++)
        {
            int Value = NoOverride;
            if (!ReadOverride(Id, Device, Value) && Id == SettingCorner) Value = ReadWindowsValue(Id);
            Target.Values[Id] = Value;
        }
    }
    Shared->Version = SharedVersion;
}

bool IsStartupEnabled();

// Leaves the settings for an Explorer that starts before the app. A portable copy has no add-on.
void SaveForExplorer()
{
    const std::wstring Path = GetSavedStatePath(DataFolder);
    if (OffsetsReady && Shared->Enabled && IsEnabled() && IsStartupEnabled() && DataFolder != AppFolder + L"\\Data") SaveState(Path, *Shared);
    else DeleteFileW(Path.c_str());
}

// Finds a display whose taskbar isn't on the side the user chose.
std::wstring FindWrongDisplay()
{
    const std::vector<HWND> Taskbars = FindTaskbars();
    for (const MonitorEntry& Monitor : GetMonitors())
    {
        for (HWND Taskbar : Taskbars)
        {
            RECT Area;
            if (MonitorFromWindow(Taskbar, MONITOR_DEFAULTTONEAREST) != Monitor.Handle || !GetWindowRect(Taskbar, &Area) || IsRectEmpty(&Area)) continue;
            if (GetTaskbarEdge(Monitor.Bounds, Area) != static_cast<DWORD>(ReadValue(SettingEdge, Monitor))) return Monitor.Number;
        }
    }
    return L"";
}

// Rebuild is needed when a setting changed after the taskbars were created.
void Apply(bool Enabled, bool Rebuild = true)
{
    if (Support != WindowsSupport::Ready)
    {
        SetStatus(GetSupportText(Support), true);
        return;
    }
    if (!OffsetsReady)
    {
        if (Enabled) ResolveInBackground();
        return;
    }

    // The primary taskbar uses the normal Windows setting.
    const std::vector<MonitorEntry> Monitors = GetMonitors();
    for (const MonitorEntry& Monitor : Monitors)
    {
        for (int Id = 0; Id < DisplaySettingCount && Enabled && Monitor.Primary; Id++)
        {
            int Value;
            if (ReadOverride(Id, Monitor.DeviceId, Value) && Value != ReadWindowsValue(Id)) WriteWindowsValue(Id, Value);
        }
    }
    ShareSettings(Enabled, Rebuild, Monitors);
    if (Enabled) SaveForExplorer();

    HWND Taskbar = FindWindowW(L"Shell_TrayWnd", nullptr);
    if (!Taskbar) return;
    Guard.OnConnect(GetTickCount64());
    HoldFolderApps(RebuildTime);
    const HookStatus Status = SendToExplorer(ExplorerModule, Taskbar, *Shared);
    if (!Shared->Rebuild) HoldFolderApps(0);
    if (!Enabled)
    {
        SetStatus(L"All displays use the same settings.", false);
        return;
    }
    if (Status == HookStatus::TaskbarMismatch && !OffsetsRefreshed)
    {
        OffsetsRefreshed = true;
        OffsetsReady = false;
        ResolveInBackground();
        return;
    }
    switch (Status)
    {
    case HookStatus::Active:
        // Explorer loads the menu a little later than the taskbar.
        if (!Shared->MenuActive && MenuAttempts++ < MenuAttemptLimit) SetTimer(MainWindow, MenuTimer, MenuDelay, nullptr);
        SetTimer(MainWindow, CheckTimer, CheckDelay, nullptr);
        if (GetStartLevel(ReadStartRecord(), TaskbarOffsets.TimeDateStamp) == StartReduced) SetStatus(L"Only the taskbar sides are on, because Explorer kept closing. To try the rest again, turn Allow different settings per display off and on under Multiple displays.", false);
        else SetStatus(Shared->MenuActive || MenuAttempts <= MenuAttemptLimit ? L"" : L"The right-click menu is not available on this Windows version.", false);
        break;
    case HookStatus::TaskbarMismatch: SetStatus(L"Windows was updated. Restart to continue.", true); break;
    case HookStatus::VersionMismatch: SetStatus(L"Restart Windows to finish the update.", true); break;
    case HookStatus::NoReply: SetStatus(L"Explorer did not respond.", true); break;
    default: SetStatus(L"Could not connect to Explorer.", true); break;
    }
}

// Checks that the taskbars really moved. Tries once more before telling the user.
void CheckPlaces()
{
    if (!IsEnabled() || Resolving) return;
    const std::wstring Number = FindWrongDisplay();
    if (Number.empty())
    {
        PlacesCorrected = false;
        return;
    }
    if (!PlacesCorrected)
    {
        PlacesCorrected = true;
        Apply(true);
        return;
    }
    SetStatus(L"The taskbar on display " + Number + L" did not move to the side you chose. A Windows update may have changed how it works.", true);
}

// Changes one display, or all displays when the ID is empty.
void SetTaskbarValue(int Id, const std::wstring& DeviceId, int Value)
{
    if (Id >= DisplaySettingCount || !IsEnabled())
    {
        WriteWindowsValue(Id, Value);
        RefreshSettingsWindow();
        return;
    }
    PlacesCorrected = false;
    const std::vector<MonitorEntry> Monitors = GetMonitors();
    int Stored;
    if (DeviceId.empty())
    {
        bool Changed = false;
        for (const MonitorEntry& Monitor : Monitors)
        {
            if (!ReadOverride(Id, Monitor.DeviceId, Stored)) continue;
            ClearOverride(Id, Monitor.DeviceId);
            Changed = true;
        }
        WriteWindowsValue(Id, Value);
        if (Changed || Id == SettingCorner) Apply(true);
        return;
    }
    const int WindowsValue = ReadWindowsValue(Id);
    for (const MonitorEntry& Monitor : Monitors)
    {
        if (!ReadOverride(Id, Monitor.DeviceId, Stored)) WriteOverride(Id, Monitor.DeviceId, WindowsValue);
    }
    WriteOverride(Id, DeviceId, Value);
    Apply(true);
}

void SetEdge(HMONITOR Handle, DWORD Edge)
{
    for (const MonitorEntry& Monitor : GetMonitors())
    {
        if (Monitor.Handle != Handle) continue;
        SetTaskbarValue(SettingEdge, Monitor.DeviceId, static_cast<int>(Edge));
        break;
    }
}

// Follows changes made in the Windows Settings app.
void OnWindowsSettingChanged()
{
    bool Changed = false;
    for (int Id = 0; Id < SettingCount; Id++)
    {
        const int Value = ReadWindowsValue(Id);
        if (Value == LastWindowsValues[Id]) continue;
        LastWindowsValues[Id] = Value;
        Changed = true;
        if (Id >= DisplaySettingCount || !IsEnabled()) continue;
        for (const MonitorEntry& Monitor : GetMonitors())
        {
            int Stored;
            if (Monitor.Primary && ReadOverride(Id, Monitor.DeviceId, Stored)) WriteOverride(Id, Monitor.DeviceId, Value);
        }
        if (Id == SettingEdge || Id == SettingCorner) SetTimer(MainWindow, ApplyTimer, 500, nullptr);
    }
    if (Changed) RefreshSettingsWindow();
}

bool IsStartupEnabled()
{
    return RegGetValueW(HKEY_CURRENT_USER, RunKey, AppName, RRF_RT_REG_SZ, nullptr, nullptr, nullptr) == ERROR_SUCCESS;
}

void SetStartup(bool Enabled)
{
    if (!Enabled)
    {
        RegDeleteKeyValueW(HKEY_CURRENT_USER, RunKey, AppName);
        return;
    }
    const std::wstring Command = L"\"" + AppPath + L"\" " + BackgroundArgument;
    RegSetKeyValueW(HKEY_CURRENT_USER, RunKey, AppName, REG_SZ, Command.c_str(), static_cast<DWORD>((Command.size() + 1) * sizeof(wchar_t)));
}

// Startup is on by default. Later runs respect the choice and only fix the path.
void PrepareStartup()
{
    const bool FirstRun = !Store.ReadFlag(L"Configured", false);
    if (FirstRun) Store.WriteFlag(L"Configured", true);
    if (FirstRun || IsStartupEnabled()) SetStartup(true);
}

bool IsAutoHideOn()
{
    APPBARDATA Data = { sizeof(Data) };
    return (SHAppBarMessage(ABM_GETSTATE, &Data) & ABS_AUTOHIDE) != 0;
}

void SetAutoHide(bool Enabled)
{
    APPBARDATA Data = { sizeof(Data) };
    Data.hWnd = FindWindowW(L"Shell_TrayWnd", nullptr);
    Data.lParam = Enabled ? ABS_AUTOHIDE : 0;
    SHAppBarMessage(ABM_SETSTATE, &Data);
}

bool IsLocked() { return Store.ReadFlag(L"Locked", false); }

bool HasOldTint(int Tint) { return Tint >= TintRed && Tint <= TintPurple; }
bool HasOldPaint(int Paint) { return Paint >= PaintRed && Paint <= PaintWhite; }

int ReadExtra(int Id, const std::wstring& DeviceId)
{
    const auto Read = [&](int Other)
    {
        const ExtraInfo& Info = Extras[Other - FirstExtra];
        int Value = Info.Default;
        Store.ReadValue(Info.Section, DeviceId, Info.Highest, Value);
        return Value;
    };
    const int Value = Read(Id);
    switch (Id)
    {
    case ExtraTint: return HasOldTint(Value) ? static_cast<int>(TintCustom) : Value;
    case ExtraTintCustom: return HasOldTint(Read(ExtraTint)) ? static_cast<int>(GetTintColor(Read(ExtraTint))) : Value;
    case ExtraLightCustom: return HasOldPaint(Read(ExtraLightPaint)) ? static_cast<int>(GetLightColors(Read(ExtraLightPaint), 0)[0]) : Value;
    case ExtraLightPaint:
        if (HasOldPaint(Value)) return PaintCustom;
        // Only a load can go from green to red.
        return Value == PaintLevel && Read(ExtraLight) != LightCpu && Read(ExtraLight) != LightMemory ? static_cast<int>(PaintAccent) : Value;
    default: return Value;
    }
}

LightStyle ReadLightStyle(const std::wstring& DeviceId)
{
    const auto Read = [&](int Id) { return ReadExtra(Id, DeviceId); };
    return { Read(ExtraLightPaint), Read(ExtraLightIntensity), Read(ExtraLightSide), static_cast<COLORREF>(Read(ExtraLightCustom)) };
}

int ReadGesture(int Id)
{
    int Value = 0;
    Store.ReadValue(GestureSection, GestureNames[Id - FirstGesture], Id == GestureScroll ? ScrollCount - 1 : HighestCommand, Value);
    return Value;
}

bool IsActionInMenu(int Id)
{
    int Value = 0;
    return Store.ReadValue(MenuSection, std::to_wstring(Id), 1, Value) && Value;
}

int ReadFocusMinutes()
{
    int Minutes = DefaultFocusMinutes;
    Store.ReadValue(FocusSection, L"Minutes", LongestFocus, Minutes);
    return std::max(1, Minutes);
}

bool IsActionOn(int Id, const std::wstring& DeviceId)
{
    switch (Id)
    {
    case ActionAutoHide: return ReadExtra(ExtraAutoHide, DeviceId) != 0;
    case ActionStrip: return ReadExtra(ExtraStrip, DeviceId) != 0;
    case ActionLight: return ReadExtra(ExtraLight, DeviceId) != 0;
    case ActionFocus: return FocusEnd != 0;
    case ActionLockLayout: return IsLocked();
    default: return IsWindowsActionOn(Id);
    }
}

void AddMenuItem(MenuState& Menu, int Id, const wchar_t* Glyph, const std::wstring& Text, bool Toggle, DWORD Checked)
{
    if (Menu.ItemCount >= MaxMenuItems) return;
    MenuEntry& Entry = Menu.Items[Menu.ItemCount++];
    Entry.Id = Id;
    Entry.Toggle = Toggle;
    Entry.Checked = Checked;
    wcsncpy_s(Entry.Glyph, Glyph, _TRUNCATE);
    wcsncpy_s(Entry.Text, Text.c_str(), _TRUNCATE);
}

// One bit for each display where the action is on.
DWORD GetCheckedDisplays(int Id, const std::vector<MonitorEntry>& Monitors)
{
    DWORD Checked = 0;
    DWORD Bit = 1;
    for (const MonitorEntry& Monitor : Monitors)
    {
        if (IsActionOn(Id, Monitor.DeviceId)) Checked |= Bit;
        Bit <<= 1;
    }
    return Checked;
}

// Gives Explorer the items for the right-click menu.
void ShareMenu()
{
    if (!SharedMenu) return;
    const std::vector<MonitorEntry> Monitors = GetMonitors();
    // Reading the sound state can be slow, so it happens before the menu is marked as incomplete.
    static MenuState Next;
    ZeroMemory(&Next, sizeof(Next));
    Next.Locked = IsLocked();
    Next.MonitorCount = static_cast<DWORD>(Monitors.size());
    for (size_t Index = 0; Index < Monitors.size(); Index++) Next.Monitors[Index] = reinterpret_cast<ULONGLONG>(Monitors[Index].Handle);

    for (const Shortcut& Item : UserShortcuts.Read()) if (Item.InMenu) AddMenuItem(Next, FirstShortcut + Item.Id, L"\uE8A7", Item.Name, false, 0);
    for (const ActionGroup& Group : GetActionGroups())
    {
        for (const int Id : Group.Actions)
        {
            if (!IsActionInMenu(Id)) continue;
            const ActionInfo& Info = GetActionInfo(Id);
            AddMenuItem(Next, Id, Info.Glyph, Info.Name, Info.Toggle, Info.Toggle ? GetCheckedDisplays(Id, Monitors) : 0);
        }
    }
    SharedMenu->Version = 0;
    MemoryBarrier();
    memcpy(reinterpret_cast<BYTE*>(SharedMenu) + sizeof(LONG), reinterpret_cast<const BYTE*>(&Next) + sizeof(LONG), sizeof(MenuState) - sizeof(LONG));
    MemoryBarrier();
    SharedMenu->Version = MenuStateVersion;

    // These can change outside the app.
    const bool Watched = std::any_of(std::begin(WatchedActions), std::end(WatchedActions), IsActionInMenu);
    if (Watched) SetTimer(MainWindow, StateTimer, StateInterval, nullptr);
    else KillTimer(MainWindow, StateTimer);
}

// The folders and shortcuts that belong on the taskbar.
std::vector<Shortcut> ReadButtons()
{
    std::vector<Shortcut> Buttons = UserFolders.Read();
    for (Shortcut Item : UserShortcuts.Read())
    {
        if (!Item.OnTaskbar) continue;
        Item.Id += ShortcutButton;
        Buttons.push_back(Item);
    }
    return Buttons;
}

// A shortcut to one app is a button for that app. Longer ones only run their steps.
bool TakesWindows(const Shortcut& Button) { return Button.Id < ShortcutButton || Button.Steps.size() == 1; }

// Buttons that show on a taskbar take the windows of their apps.
void UpdateFolderApps()
{
    const std::vector<MonitorEntry> Monitors = GetMonitors();
    const bool ShowsTiles = std::any_of(Monitors.begin(), Monitors.end(), [](const MonitorEntry& Monitor) { return ReadExtra(ExtraFolders, Monitor.DeviceId) != 0; });
    std::vector<Shortcut> Folders = ReadButtons();
    std::erase_if(Folders, [&](const Shortcut& Folder) { return !TakesWindows(Folder) || (!ShowsTiles && !Links.GetPlaced().count(Folder.Id)); });
    WatchFolderApps(Folders, MainWindow, FolderStateMessage);
}

void ShowFolderStates()
{
    std::vector<FolderMark> Marks;
    for (const Shortcut& Folder : ReadButtons()) if (TakesWindows(Folder)) Marks.push_back({ Folder.Id, Links.GetPlaced().count(Folder.Id) ? GetFolderAppId(Folder.Id) : L"", GetFolderState(Folder) });
    SetFolderMarks(Marks);
    RefreshFolderStates();
}

void UpdateExtras()
{
    std::vector<HMONITOR> Hidden;
    std::vector<OverlayStyle> Styles;
    const HMONITOR Main = MonitorFromPoint({}, MONITOR_DEFAULTTOPRIMARY);
    const bool Tray = Store.ReadFlag(L"Tray", false);
    const bool Shelf = Store.ReadFlag(L"Shelf", false);
    for (const MonitorEntry& Monitor : GetMonitors())
    {
        // Explorer can show a hidden taskbar again only while it is connected.
        if (IsEnabled() && ReadExtra(ExtraAutoHide, Monitor.DeviceId)) Hidden.push_back(Monitor.Handle);
        Styles.push_back({ Monitor.Handle, ReadExtra(ExtraLight, Monitor.DeviceId), ReadExtra(ExtraTint, Monitor.DeviceId), ReadExtra(ExtraStrip, Monitor.DeviceId), ReadExtra(ExtraFolders, Monitor.DeviceId) != 0,
            ReadLightStyle(Monitor.DeviceId), static_cast<COLORREF>(ReadExtra(ExtraTintCustom, Monitor.DeviceId)), ReadExtra(ExtraMedia, Monitor.DeviceId) != 0, Tray && Monitor.Handle != Main, Shelf });
    }
    if (std::any_of(Styles.begin(), Styles.end(), [](const OverlayStyle& Style) { return Style.Media; })) WatchMedia(MainWindow, MediaMessage);
    else StopMedia();
    SetOverlayMedia(GetMedia(), MainWindow, MediaClickMessage);
    SetOverlayTray(MainWindow, TrayClickMessage);
    SetAutoHideMonitors(Hidden);
    if (Hidden.empty()) KillTimer(MainWindow, AutoHideTimer);
    else SetTimer(MainWindow, AutoHideTimer, AutoHideInterval, nullptr);
    SetOverlays(Styles);
    UpdateShelf(Shelf, MainWindow, ShelfClickMessage);
    ShareMenu();
    UpdateFolderApps();
}

void UpdateMouse();

void UpdateFolders()
{
    const std::vector<Shortcut> Folders = ReadButtons();
    const COLORREF Dot = GetAccentColor(false);
    std::vector<ButtonLook> Looks;
    for (const Shortcut& Folder : Folders)
    {
        ButtonLook& Look = Looks.emplace_back();
        if (Folder.Id > ShortcutButton)
        {
            Look = { { LoadShortcutIcon(Folder, ItemIconSize) }, [Folder](int Size) { return LoadShortcutIcon(Folder, Size); } };
            continue;
        }
        ItemIcons& Target = Look.Icons;
        for (size_t Index = 0; Index < Folder.Steps.size() && Index < MaxFolderIcons; Index++) Target.push_back(LoadStepIcon(Folder.Steps[Index], ItemIconSize));
        Look.Paint = [Icons = Target, Dot](int Size) { return DrawPinnedFolder(Icons, Size, Dot); };
    }
    Links.Update(Folders, Looks, Dot);

    // Windows shows the buttons that the user placed. The others go after the icons.
    std::vector<FolderTile> Tiles;
    for (size_t Index = 0; Index < Folders.size(); Index++)
    {
        const Shortcut& Folder = Folders[Index];
        if (!Links.GetPlaced().count(Folder.Id)) Tiles.push_back({ Folder.Id, Folder.Name, Looks[Index].Icons, Links.GetLinkPath(Folder), Folder.Id > ShortcutButton ? Looks[Index].Paint : IconPainter() });
    }
    SetFolderTiles(Tiles, MainWindow, FolderMessage, FolderDropMessage);
    if (Links.GetPlaced().empty()) KillTimer(MainWindow, FolderTimer);
    else SetTimer(MainWindow, FolderTimer, FolderInterval, nullptr);
    UpdateFolderApps();
    ShowFolderStates();
    // The mouse is needed only while there are buttons.
    UpdateMouse();
}

void SetExtra(int Id, const std::wstring& DeviceId, int Value)
{
    const auto Write = [](int Other, const std::wstring& Device, int Next) { Store.WriteValue(Extras[Other - FirstExtra].Section, Device, Next); };
    for (const MonitorEntry& Monitor : GetMonitors())
    {
        const std::wstring& Device = Monitor.DeviceId;
        if (!DeviceId.empty() && Device != DeviceId) continue;
        // A picked color also becomes the one in use, and an older color stays the picked one.
        if (Id == ExtraLightCustom) Write(ExtraLightPaint, Device, PaintCustom);
        else if (Id == ExtraTintCustom) Write(ExtraTint, Device, TintCustom);
        else if (Id == ExtraLightPaint) Write(ExtraLightCustom, Device, ReadExtra(ExtraLightCustom, Device));
        else if (Id == ExtraTint) Write(ExtraTintCustom, Device, ReadExtra(ExtraTintCustom, Device));
        Write(Id, Device, Value);
    }
    UpdateExtras();
}

void SetFocusTimer(bool Enabled)
{
    const ULONGLONG Now = GetTickCount64();
    const UINT Length = static_cast<UINT>(ReadFocusMinutes()) * 60000;
    FocusEnd = Enabled ? Now + Length : 0;
    if (Enabled) SetTimer(MainWindow, FocusTimer, Length, nullptr);
    else KillTimer(MainWindow, FocusTimer);
    SetOverlayTimer(Enabled ? Now : 0, FocusEnd);
    ShareMenu();
}

void SetEdges(const std::vector<MonitorEntry>& Monitors, const std::vector<DWORD>& Edges)
{
    if (!IsEnabled())
    {
        ShowNotification(L"Turn on different settings per display first.");
        return;
    }
    for (size_t Index = 0; Index < Monitors.size(); Index++) WriteOverride(SettingEdge, Monitors[Index].DeviceId, static_cast<int>(Edges[Index]));
    Apply(true);
}

void SetLocked(bool Locked)
{
    Store.WriteFlag(L"Locked", Locked);
    UpdateMouse();
    ShareMenu();
}

// Runs a built-in action or a shortcut of the user.
// Goes to the open window of an app that has a button on the taskbar. Everything else starts.
void RunShortcut(const Shortcut& Item)
{
    const std::vector<AppWindow> Windows = Item.OnTaskbar && Item.Steps.size() == 1 ? FindStepWindows(Item.Steps[0]) : std::vector<AppWindow>();
    if (Windows.empty()) RunSteps(Item.Steps);
    else SwitchToApp(Windows[0].Window);
}

void RunCommand(int Id, HMONITOR Handle)
{
    if (Id >= FirstShortcut)
    {
        for (const Shortcut& Item : UserShortcuts.Read()) if (Item.Id == Id - FirstShortcut) RunShortcut(Item);
        return;
    }
    if (Id <= ActionNone || Id >= ActionCount) return;
    if (RunWindowsAction(Id, Handle))
    {
        ShareMenu();
        return;
    }

    const std::vector<MonitorEntry> Monitors = GetMonitors();
    const auto Monitor = std::find_if(Monitors.begin(), Monitors.end(), [&](const MonitorEntry& Entry) { return Entry.Handle == Handle; });
    if (Monitor == Monitors.end()) return;
    const auto Toggle = [&](int Extra, int On) { SetExtra(Extra, Monitor->DeviceId, ReadExtra(Extra, Monitor->DeviceId) ? 0 : On); };
    const bool Moves = Id == ActionOuterEdges || Id == ActionAllBottom || Id == ActionNextEdge;
    if (Moves && IsLocked())
    {
        ShowNotification(L"The taskbars are locked.");
        return;
    }
    std::vector<RECT> Areas;
    for (const MonitorEntry& Entry : Monitors) Areas.push_back(Entry.Bounds);
    switch (Id)
    {
    case ActionOuterEdges: SetEdges(Monitors, GetOuterEdges(Areas)); break;
    case ActionAllBottom: SetEdges(Monitors, std::vector<DWORD>(Monitors.size(), ABE_BOTTOM)); break;
    case ActionNextEdge: SetEdge(Handle, static_cast<DWORD>((ReadValue(SettingEdge, *Monitor) + 1) % 4)); break;
    case ActionAutoHide: Toggle(ExtraAutoHide, 1); break;
    case ActionStrip: Toggle(ExtraStrip, StripLoad); break;
    case ActionLight: Toggle(ExtraLight, LightActive); break;
    case ActionFocus: SetFocusTimer(!FocusEnd); break;
    case ActionLockLayout: SetLocked(!IsLocked()); break;
    }
    RefreshSettingsWindow();
}

// Gets the display and edge of a taskbar. The tile stays as it is.
bool FillPlace(HWND Taskbar, FolderPlace& Place)
{
    RECT Area;
    MONITORINFO Info = { sizeof(Info) };
    if (!GetWindowRect(Taskbar, &Area) || !GetMonitorInfoW(MonitorFromWindow(Taskbar, MONITOR_DEFAULTTONEAREST), &Info)) return false;
    Place.Taskbar = Taskbar;
    Place.Monitor = Info.rcMonitor;
    Place.Edge = GetTaskbarEdge(Info.rcMonitor, Area);
    Place.Dpi = static_cast<int>(GetDpiForWindow(Taskbar));
    return true;
}

// Changes the volume of the speakers that belong to a display.
void ScrollVolumeOn(HMONITOR Handle, int Steps)
{
    std::wstring Device;
    for (const MonitorEntry& Monitor : GetMonitors()) if (Monitor.Handle == Handle) Device = Store.ReadText(SoundSection, Monitor.DeviceId);
    SoundLevel Level;
    FolderPlace Place = {};
    POINT Cursor;
    GetCursorPos(&Cursor);
    HWND Taskbar = GetAncestor(WindowFromPoint(Cursor), GA_ROOT);
    if (!ChangeDeviceVolume(Device, Steps, Level) || !Taskbar || !IsTaskbar(Taskbar) || !FillPlace(Taskbar, Place) || !GetWindowRect(Taskbar, &Place.Tile)) return;
    if (Place.Edge % 2 == 0) Place.Tile.top = Place.Tile.bottom = Cursor.y;
    else Place.Tile.left = Place.Tile.right = Cursor.x;
    ShowVolumeMeter(Instance, Place, Level);
}

void OnGesture(HMONITOR Monitor, TaskbarGesture Gesture, int Steps)
{
    if (Gesture == TaskbarGesture::MiddleClick) RunCommand(ReadGesture(GestureMiddleClick), Monitor);
    else if (Gesture == TaskbarGesture::DoubleClick) RunCommand(ReadGesture(GestureDoubleClick), Monitor);
    else if (ReadGesture(GestureScroll) == ScrollVolume) ScrollVolumeOn(Monitor, Steps);
    else if (ReadGesture(GestureScroll) == ScrollDesktops) SwitchDesktop(Steps);
}

// Shows the windows of a folder or shortcut, or the parked window, below the mouse.
void CALLBACK OnHoverTimer(HWND, UINT, UINT_PTR, DWORD)
{
    KillTimer(nullptr, HoverTimer);
    HoverTimer = 0;
    POINT Cursor;
    GetCursorPos(&Cursor);
    HWND Taskbar = GetAncestor(WindowFromPoint(Cursor), GA_ROOT);
    int Id = 0;
    FolderPlace Place = {};
    PreviewItem Parked = {};
    if (!Taskbar || !IsTaskbar(Taskbar)) return;
    // The mouse reaches the taskbar a moment before it can click a folder.
    static bool Prepared;
    if (!Prepared && FillPlace(Taskbar, Place))
    {
        Prepared = true;
        if (const std::vector<Shortcut> Folders = UserFolders.Read(); !Folders.empty()) PrepareFolder(Instance, Folders[0], Place);
    }
    if (FindParkedWindow(Cursor, Parked, Place.Tile))
    {
        if (!HasPreview(Place.Tile) && FillPlace(Taskbar, Place)) HoverPreview(Instance, Place, Place.Tile, { Parked });
        return;
    }
    if (!FindFolderAt(Cursor, Taskbar, Id, Place.Tile) || IsFolderOpen(Id) || HasPreview(Place.Tile) || !FillPlace(Taskbar, Place)) return;
    std::vector<PreviewItem> Items;
    for (const Shortcut& Button : ReadButtons())
    {
        if (Button.Id != Id || !TakesWindows(Button)) continue;
        for (const std::wstring& Step : Button.Steps) for (const PreviewItem& Item : FindPreviewItems(Step)) Items.push_back(Item);
    }
    HoverPreview(Instance, Place, Place.Tile, Items);
}

void UpdateMouse()
{
    TaskbarMouseHandlers Handlers;
    if (Store.ReadFlag(L"Drag") && !IsLocked()) Handlers.Drop = [](HMONITOR Monitor, DWORD Edge) { SetEdge(Monitor, Edge); };
    if (ReadGesture(GestureMiddleClick) || ReadGesture(GestureDoubleClick) || ReadGesture(GestureScroll)) Handlers.Gesture = OnGesture;
    if (!ReadButtons().empty() || Store.ReadFlag(L"Shelf", false)) Handlers.Move = [] { if (!HoverTimer) HoverTimer = SetTimer(nullptr, 0, HoverInterval, OnHoverTimer); };
    if (Handlers.Drop || Handlers.Gesture || Handlers.Move) StartTaskbarMouse(Instance, MainWindow, Handlers);
    else StopTaskbarMouse();
}

std::vector<COLORREF> ReadRecentColors()
{
    std::vector<COLORREF> Recent;
    for (int Index = 0; Index < MaxRecentColors; Index++)
    {
        int Color = 0;
        if (Store.ReadValue(RecentSection, std::to_wstring(Index), 0xFFFFFF, Color)) Recent.push_back(static_cast<COLORREF>(Color));
    }
    return Recent;
}

void KeepColor(COLORREF Color)
{
    std::vector<COLORREF> Recent = ReadRecentColors();
    std::erase(Recent, Color);
    Recent.insert(Recent.begin(), Color);
    if (Recent.size() > MaxRecentColors) Recent.resize(MaxRecentColors);
    for (size_t Index = 0; Index < Recent.size(); Index++) Store.WriteValue(RecentSection, std::to_wstring(Index), static_cast<int>(Recent[Index]));
}

std::wstring GetUndoPath() { return DataFolder + L"\\Undo." + BackupExtension; }

SettingsModel ReadModel()
{
    const std::wstring Look = L"Appearance";
    const std::wstring Multiple = L"Multiple displays";
    const std::wstring Behavior = L"Behavior";
    const std::wstring Menu = ShortcutPage;
    const std::wstring Folders = FolderPage;
    const std::vector<MonitorEntry> Monitors = GetMonitors();
    const bool Enabled = IsEnabled();

    SettingsModel Model;
    Model.Groups = { Look, Behavior, Multiple, Folders, Menu };
    Model.ShortcutGroup = Menu;
    Model.FolderGroup = Folders;
    Model.Folders = UserFolders.Read();
    Model.Status = StatusText;
    Model.RecentColors = ReadRecentColors();
    bool AllBottom = true;
    bool SideClock = false;
    bool AnyVertical = false;
    bool AnyHorizontal = false;
    for (const MonitorEntry& Monitor : Monitors)
    {
        const int Edge = ReadValue(SettingEdge, Monitor);
        Model.Displays.push_back({ Monitor.DeviceId, Monitor.Number, Monitor.Bounds, static_cast<DWORD>(Edge), Monitor.Primary });
        AllBottom = AllBottom && Edge == ABE_BOTTOM;
        SideClock = SideClock || Edge == ABE_LEFT || Edge == ABE_RIGHT;
        const bool Vertical = Edge == ABE_LEFT || Edge == ABE_RIGHT;
        AnyVertical = AnyVertical || Vertical;
        AnyHorizontal = AnyHorizontal || !Vertical;
    }

    // One value for all displays, or Mixed when they differ.
    const auto Value = [&](int Id)
    {
        if (Id >= DisplaySettingCount || !Enabled || Monitors.empty()) return ReadWindowsValue(Id);
        const int First = ReadValue(Id, Monitors[0]);
        const bool Same = std::all_of(Monitors.begin(), Monitors.end(), [&](const MonitorEntry& Monitor) { return ReadValue(Id, Monitor) == First; });
        return Same ? First : RowModel::Mixed;
    };
    const wchar_t* Start = AnyVertical && AnyHorizontal ? L"Left or top" : AnyVertical ? L"Top" : L"Left";
    const auto ExtraValue = [&](int Id)
    {
        if (Monitors.empty()) return 0;
        const int First = ReadExtra(Id, Monitors[0].DeviceId);
        const bool Same = std::all_of(Monitors.begin(), Monitors.end(), [&](const MonitorEntry& Monitor) { return ReadExtra(Id, Monitor.DeviceId) == First; });
        return Same ? First : RowModel::Mixed;
    };
    std::vector<ChoiceModel> Commands;
    for (int Id = ActionNone; Id < ActionCount; Id++) Commands.push_back({ GetActionInfo(Id).Name, Id });
    for (const Shortcut& Item : UserShortcuts.Read())
    {
        Model.Shortcuts.push_back(Item);
        Commands.push_back({ Item.Name, FirstShortcut + Item.Id });
    }
    const bool Locked = IsLocked();
    const std::vector<ChoiceModel> Labels = { { L"Always", 0 }, { L"When taskbar is full", 1 }, { L"Never", 2 } };
    const bool ShowOnAll = ReadWindowsValue(SettingShowOnAll) != 0;
    const bool Small = Value(SettingSize) == 1;

    Model.Rows = {
        { SettingAlignment, Look, L"\uE8E4", L"Icon alignment", L"Choose where the icons sit on the taskbar", { { Start, 0 }, { L"Center", 1 } }, Value(SettingAlignment) },
        { SettingSize, Look, L"\uE9A6", L"Taskbar size", L"Make the taskbar slimmer to get more room for your windows", { { L"Small", 1 }, { L"Default", 0 } }, Value(SettingSize) },
        { SettingIconSize, Look, L"\uE71D", L"Show smaller app icons", Small ? L"Small taskbars always use smaller icons" : L"Fit more apps on the taskbar", { { L"Always", 0 }, { L"When taskbar is full", 2 }, { L"Never", 1 } }, Small ? 0 : Value(SettingIconSize), !Small },
        { SettingSearch, Look, L"\uE721", L"Search", AnyVertical ? L"Left and right taskbars always show an icon" : L"Choose how search looks on the taskbar", { { L"Hide", 0 }, { L"Search icon only", 1 }, { L"Search icon and label", 3 }, { L"Search box", 2 } }, Value(SettingSearch) },
        { SettingTaskView, Look, L"\uE7C4", L"Task view button", L"See your open windows and desktops", {}, Value(SettingTaskView) },
        { SettingBadges, Look, L"\uEA8F", L"Badges on apps", L"Show counts, such as unread messages", {}, Value(SettingBadges) },
        { SettingFlashing, Look, L"\uE7E7", L"Flashing on apps", L"Flash an app that needs your attention", {}, Value(SettingFlashing) },
        { SettingShareWindow, Look, L"\uE72D", L"Share any window from the taskbar", L"Add a share button to the previews of your windows", {}, Value(SettingShareWindow) },

        { SettingCorner, Look, L"\uE8FC", L"Show desktop from the far corner", L"Select the end of the taskbar to show the desktop", {}, Value(SettingCorner) },

        { ExtraTint, Look, L"\uE790", L"Tint", L"Tell your displays apart by color", { { L"Off", TintOff }, { L"Accent color", TintAccent }, { L"Custom color", TintCustom } }, ExtraValue(ExtraTint), true, {}, L"Color and status" },
        { ExtraLight, Look, L"\uE781", L"Edge light", L"See something at a glance from a line along the taskbar", { { L"Off", LightOff }, { L"Display in use", LightActive }, { L"Processor load", LightCpu }, { L"Memory in use", LightMemory }, { L"Time of day", LightDay } }, ExtraValue(ExtraLight) },
        { ExtraStrip, Look, L"\uE9D2", L"Status strip", L"Show live numbers in the free space of the taskbar", { { L"Off", StripOff }, { L"Processor and memory", StripLoad }, { L"Network speed", StripNetwork }, { L"Everything", StripAll } }, ExtraValue(ExtraStrip) },
        { ExtraMedia, Look, L"\uE8D6", L"Media controls", L"Show what is playing, with buttons to pause and skip", {}, ExtraValue(ExtraMedia) },

        { OptionEnabled, Multiple, L"\uE7F4", L"Allow different settings per display", L"Pick a display at the top of this page to change only that one", {}, Enabled },
        { SettingShowOnAll, Multiple, L"\uE8A9", L"Show the taskbar on all displays", L"Turn this off to keep only the one on your main display", {}, ShowOnAll },
        { OptionTray, Multiple, L"\uE70E", L"Tray on every taskbar", L"Show the hidden icons and quick settings beside every clock", {}, Store.ReadFlag(L"Tray", false), ShowOnAll },
        { SettingAppsOn, Multiple, L"\uE8A7", L"Show apps on", L"Choose which taskbars show an open window", { { L"All taskbars", 0 }, { L"Main and window's own", 1 }, { L"Window's own taskbar", 2 } }, Value(SettingAppsOn), ShowOnAll },
        { SettingLabelsMain, Multiple, L"\uE8EC", L"Combine buttons and hide labels", L"Main display", Labels, Value(SettingLabelsMain) },
        { SettingLabelsOther, Multiple, L"\uE8EC", L"Combine buttons and hide labels", L"Other displays", Labels, Value(SettingLabelsOther), ShowOnAll },

        { OptionLock, Behavior, L"\uE72E", L"Lock the taskbars", L"Stop them from moving by accident", {}, Locked },
        { OptionShelf, Behavior, L"\uE7B8", L"Window shelf", L"Drag a window to a taskbar to put it away, then click its icon to bring it back", {}, Store.ReadFlag(L"Shelf", false) },
        { OptionDrag, Behavior, L"\uE7C2", L"Drag to move", L"Drag an empty part of a taskbar to another edge", {}, Store.ReadFlag(L"Drag") && !Locked, !Locked },
        { SettingSeconds, Behavior, L"\uE823", L"Seconds in the clock", SideClock ? L"Left and right taskbars show seconds only when you point at the clock" : L"Show seconds next to the time", {}, Value(SettingSeconds) },
        { OptionStartup, Behavior, L"\uE7E8", L"Start with Windows", L"Keep these settings active after you sign in", {}, IsStartupEnabled() },

        { ExtraFolders, Folders, L"\uF0E2", L"Show new folders and shortcuts after the icons", L"The ones that you placed between your icons show on every taskbar", {}, ExtraValue(ExtraFolders), true, {}, L"Options" },

        { GestureMiddleClick, Menu, L"\uE962", L"Middle-click", L"Press the mouse wheel", Commands, ReadGesture(GestureMiddleClick), true, {}, L"Mouse gestures", L"These work on an empty part of a taskbar. They can run your shortcuts too." },
        { GestureDoubleClick, Menu, L"\uE8B0", L"Double-click", L"Click twice with the left button", Commands, ReadGesture(GestureDoubleClick) },
        { GestureScroll, Menu, L"\uE8CB", L"Scroll", L"Turn the mouse wheel", { { L"Nothing", ScrollNothing }, { L"Change the volume", ScrollVolume }, { L"Switch desktops", ScrollDesktops } }, ReadGesture(GestureScroll) },
    };
    // Windows can hide taskbars only together, and only at the bottom. The app hides them one by one.
    const bool WindowsHides = IsAutoHideOn();
    const auto Light = std::find_if(Model.Rows.begin(), Model.Rows.end(), [](const RowModel& Row) { return Row.Id == ExtraLight; });
    // Options show only while they change something on a display.
    const auto AnyDisplay = [&](auto Fits) { return std::any_of(Monitors.begin(), Monitors.end(), [&](const MonitorEntry& Monitor) { return Fits([&](int Id) { return ReadExtra(Id, Monitor.DeviceId); }); }); };
    std::vector<RowModel> Options;
    const auto Add = [&](int Id, const wchar_t* Title, const wchar_t* Description, const std::vector<ChoiceModel>& Choices) -> RowModel&
    {
        RowModel Row = { Id, Look, L"", Title, Description, Choices, ExtraValue(Id) };
        Row.Parent = ExtraLight;
        Options.push_back(Row);
        return Options.back();
    };
    if (AnyDisplay([](auto Read) { return Read(ExtraLight) != LightOff; }))
    {
        std::vector<ChoiceModel> Paints = { { L"Accent color", PaintAccent }, { L"Rainbow", PaintRainbow } };
        if (AnyDisplay([](auto Read) { return Read(ExtraLight) == LightCpu || Read(ExtraLight) == LightMemory; })) Paints.push_back({ L"Green to red", PaintLevel });
        Paints.push_back({ L"Custom color", PaintCustom });
        Add(ExtraLightPaint, L"Color", L"", Paints);
        if (AnyDisplay([](auto Read) { return Read(ExtraLight) != LightOff && Read(ExtraLightPaint) == PaintCustom; })) Add(ExtraLightCustom, L"Edge light color", L"", {}).Swatches = true;
        Add(ExtraLightIntensity, L"Intensity", L"Change how bright the line is and how far it glows", {}).Highest = LightPercent;
        Add(ExtraLightSide, L"Location", L"Choose the side of the taskbar that lights up", { { L"Next to the desktop", SideDesktop }, { L"At the screen edge", SideScreen } });
    }
    Model.Rows.insert(Light + 1, Options.begin(), Options.end());
    if (AnyDisplay([](auto Read) { return Read(ExtraTint) == TintCustom; }))
    {
        RowModel Colors = { ExtraTintCustom, Look, L"", L"Tint color", L"", {}, ExtraValue(ExtraTintCustom) };
        Colors.Parent = ExtraTint;
        Colors.Swatches = true;
        Model.Rows.push_back(Colors);
    }
    if (ReadGesture(GestureScroll) == ScrollVolume)
    {
        Speakers = ReadSoundDevices();
        RowModel Row = { OptionSpeakers, Menu, L"", L"Speakers", L"The wheel changes the volume of these speakers", { { L"Default device", 0 } }, 0 };
        Row.Parent = GestureScroll;
        for (const MonitorEntry& Monitor : Monitors)
        {
            const std::wstring Device = Store.ReadText(SoundSection, Monitor.DeviceId);
            const auto Known = [&](const SoundDevice& Item) { return Item.Id == Device; };
            if (!Device.empty() && std::none_of(Speakers.begin(), Speakers.end(), Known)) Speakers.push_back({ Device, L"Not connected" });
        }
        for (size_t Index = 0; Index < Speakers.size(); Index++) Row.Choices.push_back({ Speakers[Index].Name, static_cast<int>(Index) + 1 });
        const auto Find = [&](const MonitorEntry& Monitor)
        {
            const std::wstring Device = Store.ReadText(SoundSection, Monitor.DeviceId);
            const auto Speaker = std::find_if(Speakers.begin(), Speakers.end(), [&](const SoundDevice& Item) { return Item.Id == Device; });
            return Speaker == Speakers.end() ? 0 : static_cast<int>(Speaker - Speakers.begin()) + 1;
        };
        if (!Monitors.empty()) Row.Value = Find(Monitors[0]);
        if (std::any_of(Monitors.begin(), Monitors.end(), [&](const MonitorEntry& Monitor) { return Find(Monitor) != Row.Value; })) Row.Value = RowModel::Mixed;
        if (Enabled && Monitors.size() > 1) for (const MonitorEntry& Monitor : Monitors) Row.Displays.push_back({ Find(Monitor) });
        Model.Rows.push_back(Row);
    }
    const auto AddButton = [&](int Id, const wchar_t* Icon, const wchar_t* Title, const wchar_t* Description, const wchar_t* Button) -> RowModel&
    {
        RowModel Row = { Id, Behavior, Icon, Title, Description, {}, 0 };
        Row.Button = Button;
        Model.Rows.push_back(Row);
        return Model.Rows.back();
    };
    AddButton(OptionWindowsPage, L"\uE713", L"Taskbar settings of Windows", L"Find the touch keyboard, pen menu and other system icons there", L"Open");
    AddButton(OptionSaveSetup, L"\uE74E", L"Save your setup", L"Keep your taskbars, folders and shortcuts in one file", L"Save file").Section = L"Backup";
    AddButton(OptionOpenSetup, L"\uE8E5", L"Use a saved setup", L"Choose what to bring in before anything changes", L"Open file");
    if (GetFileAttributesW(GetUndoPath().c_str()) != INVALID_FILE_ATTRIBUTES) AddButton(OptionUndoSetup, L"\uE7A7", L"Undo the last setup", L"Go back to how everything was before you used a saved setup", L"Undo");
    const auto Seconds = std::find_if(Model.Rows.begin(), Model.Rows.end(), [](const RowModel& Row) { return Row.Id == SettingSeconds; });
    if (Enabled && !WindowsHides) Model.Rows.insert(Seconds, { ExtraAutoHide, Behavior, L"\uED1A", L"Automatically hide the taskbar", L"Touch the edge with the mouse to show it", {}, ExtraValue(ExtraAutoHide) });
    else Model.Rows.insert(Seconds, { OptionAutoHide, Behavior, L"\uED1A", L"Automatically hide the taskbar", AllBottom ? L"Touch the edge with the mouse to show it" : L"Windows allows this only when every taskbar is at the bottom", {}, WindowsHides, AllBottom || WindowsHides });
    int GroupId = FirstMenuGroup;
    for (const ActionGroup& Group : GetActionGroups())
    {
        RowModel Title = { GroupId, Menu, Group.Glyph, Group.Name, Group.Description, {}, 0 };
        Title.Header = true;
        if (GroupId == FirstMenuGroup)
        {
            Title.Section = L"Ready-made menu items";
            Title.SectionHint = L"Choose which items appear in the right-click menu of the taskbars.";
        }
        Model.Rows.push_back(Title);
        for (const int Id : Group.Actions)
        {
            const ActionInfo& Info = GetActionInfo(Id);
            RowModel Row = { FirstMenuAction + Id, Menu, Info.Glyph, Info.Name, Info.Description, {}, IsActionInMenu(Id) };
            Row.Parent = GroupId;
            Model.Rows.push_back(Row);
        }
        GroupId++;
    }
    RowModel Length = { OptionFocusLength, Menu, L"\uE823", L"Focus timer length", L"How long one session takes", { { L"15 minutes", 15 }, { L"25 minutes", 25 }, { L"45 minutes", 45 }, { L"60 minutes", 60 } }, ReadFocusMinutes() };
    Length.Parent = FirstMenuGroup + 1;
    Model.Rows.push_back(Length);
    if (!Enabled || Monitors.size() < 2) return Model;
    for (RowModel& Row : Model.Rows)
    {
        const bool IsExtra = Row.Id >= FirstExtra && Row.Id < ExtraEnd;
        if (Row.Id >= DisplaySettingCount && !IsExtra) continue;
        for (const MonitorEntry& Monitor : Monitors)
        {
            if (IsExtra)
            {
                Row.Displays.push_back({ ReadExtra(Row.Id, Monitor.DeviceId), Row.Parent != ExtraLight || ReadExtra(ExtraLight, Monitor.DeviceId) });
                continue;
            }
            DisplayValue Entry = { ReadValue(Row.Id, Monitor) };
            // Small taskbars always use smaller icons.
            if (Row.Id == SettingIconSize && ReadValue(SettingSize, Monitor) == 1) Entry = { 0, false };
            Row.Displays.push_back(Entry);
        }
    }
    return Model;
}

void SetRow(int Id, const std::wstring& DeviceId, int Value)
{
    if (Id >= FirstMenuAction)
    {
        Store.WriteValue(MenuSection, std::to_wstring(Id - FirstMenuAction), Value);
        ShareMenu();
        return;
    }
    if (Id >= FirstGesture)
    {
        Store.WriteValue(GestureSection, GestureNames[Id - FirstGesture], Value);
        UpdateMouse();
        return;
    }
    if (Id >= FirstExtra)
    {
        SetExtra(Id, DeviceId, Value);
        return;
    }
    switch (Id)
    {
    case OptionEnabled:
        Guard.Reset();
        ClearPause();
        WaitToResolve = false;
        Store.WriteFlag(L"Enabled", Value != 0);
        if (Value && Support == WindowsSupport::Ready && !OffsetsReady) ReadKnownOffsets();
        Apply(Value != 0);
        if (!Value) SaveForExplorer();
        UpdateExtras();
        break;
    case OptionDrag:
        Store.WriteFlag(L"Drag", Value != 0);
        UpdateMouse();
        break;
    case OptionTray:
        Store.WriteFlag(L"Tray", Value != 0);
        UpdateExtras();
        break;
    case OptionShelf:
        Store.WriteFlag(L"Shelf", Value != 0);
        UpdateExtras();
        UpdateMouse();
        break;
    case OptionLock:
        SetLocked(Value != 0);
        break;
    case OptionSpeakers:
        for (const MonitorEntry& Monitor : GetMonitors())
        {
            if (!DeviceId.empty() && Monitor.DeviceId != DeviceId) continue;
            Store.WriteText(SoundSection, Monitor.DeviceId, Value > 0 && Value <= static_cast<int>(Speakers.size()) ? Speakers[static_cast<size_t>(Value) - 1].Id : L"");
        }
        break;
    case OptionFocusLength:
        Store.WriteValue(FocusSection, L"Minutes", Value);
        break;
    case OptionStartup:
        SetStartup(Value != 0);
        SaveForExplorer();
        break;
    case OptionAutoHide:
        SetAutoHide(Value != 0);
        break;
    default:
        SetTaskbarValue(Id, DeviceId, Value);
        break;
    }
}

bool SaveShortcut(const Shortcut& Item)
{
    Shortcut Kept = Item;
    if (Links.GetPlaced().count(ShortcutButton + Item.Id) && !Item.OnTaskbar) ShowNotification(L"Right-click the shortcut on the taskbar and choose Unpin from taskbar.", NIIF_INFO);
    const std::vector<Shortcut> Known = UserShortcuts.Read();
    const bool NewIcon = std::none_of(Known.begin(), Known.end(), [&](const Shortcut& Other) { return Other.Icon == Item.Icon; });
    if (!Item.Icon.empty() && NewIcon && !LoadPicture(Item.Icon, ItemIconSize).empty()) Kept.Icon = Links.KeepFile(Item.Icon);
    const bool Saved = UserShortcuts.Save(Kept) != 0;
    ShareMenu();
    UpdateFolders();
    return Saved;
}

void RemoveShortcut(int Id)
{
    if (Links.GetPlaced().count(ShortcutButton + Id)) ShowNotification(L"Right-click the shortcut on the taskbar and choose Unpin from taskbar.", NIIF_INFO);
    UserShortcuts.Remove(Id);
    UpdateFolders();
    for (const int Gesture : { GestureMiddleClick, GestureDoubleClick })
    {
        if (ReadGesture(Gesture) == FirstShortcut + Id) Store.WriteValue(GestureSection, GestureNames[Gesture - FirstGesture], ActionNone);
    }
    UpdateMouse();
    ShareMenu();
}

void SaveFolder(const Shortcut& Folder)
{
    UserFolders.Save(Folder);
    UpdateFolders();
    RefreshSettingsWindow();
}

void RemoveFolder(int Id)
{
    // Windows lets only the user remove a pinned button.
    if (Links.GetPlaced().count(Id)) ShowNotification(L"Right-click the folder on the taskbar and choose Unpin from taskbar.", NIIF_INFO);
    UserFolders.Remove(Id);
    UpdateFolders();
    RefreshSettingsWindow();
}

// Stores a folder from the settings window. Returns false when there are too many.
bool SaveEditedFolder(const Shortcut& Edited)
{
    Shortcut Folder = Edited;
    std::vector<std::wstring> Known;
    for (const Shortcut& Item : UserFolders.Read()) if (Item.Id == Folder.Id) Known = Item.Steps;
    for (std::wstring& Step : Folder.Steps) if (std::find(Known.begin(), Known.end(), Step) == Known.end()) Step = Links.KeepStep(Step);
    Folder.Id = UserFolders.Save(Folder);
    if (!Folder.Id) return false;
    UpdateFolders();
    RefreshFolder(Folder);
    return true;
}

std::vector<MonitorEntry> GetMonitorsFromLeft()
{
    std::vector<MonitorEntry> Monitors = GetMonitors();
    std::sort(Monitors.begin(), Monitors.end(), [](const MonitorEntry& First, const MonitorEntry& Second)
    {
        return First.Bounds.left != Second.Bounds.left ? First.Bounds.left < Second.Bounds.left : First.Bounds.top < Second.Bounds.top;
    });
    return Monitors;
}

Backup ReadSetup()
{
    Backup Setup;
    for (const MonitorEntry& Monitor : GetMonitorsFromLeft())
    {
        Backup::Values& Values = Setup.Displays.emplace_back();
        for (int Id = 0; Id < DisplaySettingCount; Id++) Values[GetSection(Id)] = ReadValue(Id, Monitor);
        for (int Id = FirstExtra; Id < ExtraEnd; Id++) Values[Extras[Id - FirstExtra].Section] = ReadExtra(Id, Monitor.DeviceId);
    }
    for (int Id = DisplaySettingCount; Id < SettingCount; Id++) Setup.Sections[L"Windows"][Settings[Id].Name] = ReadWindowsValue(Id);
    Setup.Sections[L"Options"] = { { L"Enabled", Store.ReadFlag(L"Enabled") }, { L"Drag", Store.ReadFlag(L"Drag") }, { L"Tray", Store.ReadFlag(L"Tray", false) }, { L"Shelf", Store.ReadFlag(L"Shelf", false) } };
    for (int Id = ActionNone + 1; Id < ActionCount; Id++) Setup.Sections[MenuSection][std::to_wstring(Id)] = IsActionInMenu(Id);
    for (int Id = FirstGesture; Id < GestureEnd; Id++) Setup.Sections[GestureSection][GestureNames[Id - FirstGesture]] = ReadGesture(Id);
    Setup.Sections[FocusSection][L"Minutes"] = ReadFocusMinutes();
    Setup.Folders = UserFolders.Read();
    Setup.Shortcuts = UserShortcuts.Read();
    return Setup;
}

struct SetupParts
{
    bool Taskbars = true;
    bool Folders = true;
    bool Shortcuts = true;
    bool Commands = true;
};

// Uses the settings of a saved setup. A display that the file does not know keeps its own.
void UseTaskbars(const Backup& Setup)
{
    const auto Find = [](const Backup::Values& Values, const std::wstring& Name, int Highest, int& Value)
    {
        const auto Item = Values.find(Name);
        if (Item == Values.end() || Item->second > Highest) return false;
        Value = Item->second;
        return true;
    };
    const auto Section = [&](const wchar_t* Name) { const auto Item = Setup.Sections.find(Name); return Item == Setup.Sections.end() ? Backup::Values() : Item->second; };
    const Backup::Values Options = Section(L"Options");
    const Backup::Values Windows = Section(L"Windows");
    const std::vector<MonitorEntry> Monitors = GetMonitorsFromLeft();
    int Value = 0;
    if (Find(Options, L"Drag", 1, Value)) Store.WriteFlag(L"Drag", Value != 0);
    if (Find(Options, L"Tray", 1, Value)) Store.WriteFlag(L"Tray", Value != 0);
    if (Find(Options, L"Shelf", 1, Value)) Store.WriteFlag(L"Shelf", Value != 0);
    for (int Id = DisplaySettingCount; Id < SettingCount; Id++) if (Find(Windows, Settings[Id].Name, Settings[Id].Highest, Value) && Value != ReadWindowsValue(Id)) WriteWindowsValue(Id, Value);

    int Separate = 1;
    Find(Options, L"Enabled", 1, Separate);
    for (size_t Index = 0; Index < Monitors.size(); Index++)
    {
        const std::wstring& Device = Monitors[Index].DeviceId;
        const Backup::Values Values = Index < Setup.Displays.size() ? Setup.Displays[Index] : Backup::Values();
        for (int Id = FirstExtra; Id < ExtraEnd; Id++) if (Find(Values, Extras[Id - FirstExtra].Section, Extras[Id - FirstExtra].Highest, Value)) Store.WriteValue(Extras[Id - FirstExtra].Section, Device, Value);
        for (int Id = 0; Separate && Id < DisplaySettingCount; Id++)
        {
            const int Next = Find(Values, GetSection(Id), Settings[Id].Highest, Value) ? Value : ReadValue(Id, Monitors[Index]);
            WriteOverride(Id, Device, Next);
        }
    }
    PlacesCorrected = false;
    if (Separate != static_cast<int>(IsEnabled())) SetRow(OptionEnabled, L"", Separate);
    else if (Separate) Apply(true);
    // Without different settings, Windows has one value for all displays.
    for (int Id = 0; !Separate && !Setup.Displays.empty() && Id < DisplaySettingCount; Id++) if (Find(Setup.Displays[0], GetSection(Id), Settings[Id].Highest, Value) && Value != ReadWindowsValue(Id)) WriteWindowsValue(Id, Value);
    UpdateMouse();
    UpdateExtras();
}

void ReplaceItems(const ShortcutStore& Target, const std::vector<Shortcut>& Items)
{
    for (const Shortcut& Item : Target.Read()) Target.Remove(Item.Id);
    for (const Shortcut& Item : Items) Target.Save(Item);
}

void UseSetup(Backup Setup, const SetupParts& Parts)
{
    if (!Parts.Commands) RemoveCommands(Setup);
    if (Parts.Folders) ReplaceItems(UserFolders, Setup.Folders);
    if (Parts.Shortcuts)
    {
        ReplaceItems(UserShortcuts, Setup.Shortcuts);
        for (const auto& [Name, Value] : Setup.Sections[MenuSection]) if (_wtoi(Name.c_str()) > ActionNone && _wtoi(Name.c_str()) < ActionCount) Store.WriteValue(MenuSection, std::to_wstring(_wtoi(Name.c_str())), Value != 0);
        for (int Id = FirstGesture; Id < GestureEnd; Id++) if (const auto Item = Setup.Sections[GestureSection].find(GestureNames[Id - FirstGesture]); Item != Setup.Sections[GestureSection].end()) Store.WriteValue(GestureSection, Item->first, Item->second);
        if (const auto Item = Setup.Sections[FocusSection].find(L"Minutes"); Item != Setup.Sections[FocusSection].end()) Store.WriteValue(FocusSection, L"Minutes", Item->second);
    }
    // A gesture must not run a shortcut that is not there.
    const std::vector<Shortcut> Items = UserShortcuts.Read();
    for (const int Gesture : { GestureMiddleClick, GestureDoubleClick })
    {
        const int Command = ReadGesture(Gesture);
        const bool Known = Command < ActionCount || std::any_of(Items.begin(), Items.end(), [&](const Shortcut& Item) { return FirstShortcut + Item.Id == Command; });
        if (!Known) Store.WriteValue(GestureSection, GestureNames[Gesture - FirstGesture], ActionNone);
    }
    if (Parts.Taskbars) UseTaskbars(Setup);
    else UpdateMouse();
    UpdateFolders();
    ShareMenu();
}

// Empty when the user cancels.
std::wstring PickSetupFile(HWND Owner, bool Save)
{
    Microsoft::WRL::ComPtr<IFileDialog> Dialog;
    Microsoft::WRL::ComPtr<IShellItem> Item;
    PWSTR Path = nullptr;
    std::wstring Result;
    const std::wstring Pattern = std::wstring(L"*.") + BackupExtension;
    const COMDLG_FILTERSPEC Filter = { L"Taskbar Studio setup", Pattern.c_str() };
    if (FAILED(CoCreateInstance(Save ? CLSID_FileSaveDialog : CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&Dialog)))) return Result;
    Dialog->SetOptions(FOS_FORCEFILESYSTEM | (Save ? FOS_OVERWRITEPROMPT : FOS_FILEMUSTEXIST));
    Dialog->SetFileTypes(1, &Filter);
    Dialog->SetDefaultExtension(BackupExtension);
    if (Save) Dialog->SetFileName(L"My taskbar setup");
    if (SUCCEEDED(Dialog->Show(Owner)) && SUCCEEDED(Dialog->GetResult(&Item)) && SUCCEEDED(Item->GetDisplayName(SIGDN_FILESYSPATH, &Path))) Result = Path;
    CoTaskMemFree(Path);
    return Result;
}

std::wstring CountItems(size_t Count, const wchar_t* One, const wchar_t* Many) { return std::to_wstring(Count) + (Count == 1 ? One : Many); }

void AskForSetup(const Backup& Setup)
{
    const std::vector<std::wstring> Commands = ListCommands(Setup);
    std::vector<DialogChoice> Choices = {
        { L"Taskbar sides and looks", L"From left to right, for " + CountItems(Setup.Displays.size(), L" display", L" displays") },
        { L"Folders", CountItems(Setup.Folders.size(), L" folder replaces yours", L" folders replace yours") },
        { L"Shortcuts, menu items and mouse gestures", CountItems(Setup.Shortcuts.size(), L" shortcut replaces yours", L" shortcuts replace yours") },
    };
    if (!Commands.empty())
    {
        std::wstring Text = L"Check this only when you trust the file. It has:";
        for (const std::wstring& Command : Commands) Text += L"\n" + Command;
        Choices.push_back({ L"Items that open files or run commands", Text, false });
    }
    ShowChoices(L"Use this setup?", L"You can undo this later.", Choices, L"Use setup", [Setup](const std::vector<bool>& States)
    {
        if (!WriteBackup(GetUndoPath(), ReadSetup()))
        {
            ShowNotification(L"Nothing has changed, because your current setup could not be saved first.");
            return;
        }
        UseSetup(Setup, { States[0], States[1], States[2], States.size() > 3 && States[3] });
    });
}

void PressRow(int Id, HWND Owner)
{
    if (Id == OptionWindowsPage)
    {
        ShellExecuteW(Owner, nullptr, L"ms-settings:taskbar", nullptr, nullptr, SW_SHOWNORMAL);
        return;
    }
    Backup Setup;
    if (Id == OptionUndoSetup)
    {
        if (!ReadBackup(GetUndoPath(), Setup)) ShowNotification(L"The last setup could not be read.");
        else UseSetup(Setup, {});
        DeleteFileW(GetUndoPath().c_str());
        return;
    }
    const std::wstring Path = PickSetupFile(Owner, Id == OptionSaveSetup);
    if (Path.empty()) return;
    if (Id == OptionSaveSetup)
    {
        if (!WriteBackup(Path, ReadSetup())) ShowNotification(L"The setup could not be saved there.");
    }
    else if (ReadBackup(Path, Setup)) AskForSetup(Setup);
    else ShowNotification(L"This file is not a Taskbar Studio setup.");
}

// Finds the button of a folder, first on the display with the cursor. Handle is used for a folder without a button yet.
bool FindFolderPlace(int Id, HMONITOR Handle, FolderPlace& Place)
{
    POINT Cursor;
    GetCursorPos(&Cursor);
    if (!Handle) Handle = MonitorFromPoint(Cursor, MONITOR_DEFAULTTONEAREST);
    std::vector<HWND> Taskbars = FindTaskbars();
    std::stable_partition(Taskbars.begin(), Taskbars.end(), [&](HWND Taskbar) { return MonitorFromWindow(Taskbar, MONITOR_DEFAULTTONEAREST) == Handle; });
    const auto Fill = [&](HWND Taskbar) { return FillPlace(Taskbar, Place); };
    for (HWND Taskbar : Taskbars)
    {
        if (Links.GetPlaced().count(Id))
        {
            if (FindTaskbarButton(TaskbarReader.Get(), Taskbar, GetFolderAppId(Id), Place.Tile)) return Fill(Taskbar);
            continue;
        }
        for (HWND Tile = nullptr; (Tile = FindWindowExW(Taskbar, Tile, FolderTileClass, nullptr)) != nullptr;)
        {
            if (GetWindowLongPtrW(Tile, GWLP_USERDATA) == Id && IsWindowVisible(Tile) && GetWindowRect(Tile, &Place.Tile)) return Fill(Taskbar);
        }
    }
    // A new folder opens next to the place that the user clicked.
    if (Taskbars.empty() || !Fill(Taskbars[0]) || !GetWindowRect(Taskbars[0], &Place.Tile)) return false;
    if (Place.Edge % 2 == 0) Place.Tile.top = Place.Tile.bottom = std::clamp(Cursor.y, Place.Monitor.top, Place.Monitor.bottom);
    else Place.Tile.left = Place.Tile.right = std::clamp(Cursor.x, Place.Monitor.left, Place.Monitor.right);
    return true;
}

void OpenSettings(const std::wstring& Page = {}, bool NewShortcut = false);

// Same as a click on a taskbar button: start, switch or minimize.
void ClickShortcut(int Id, const Shortcut& Item, HMONITOR Handle, bool New)
{
    const std::vector<AppWindow> Windows = Item.Steps.size() == 1 && !New ? FindStepWindows(Item.Steps[0]) : std::vector<AppWindow>();
    FolderPlace Place = {};
    POINT Cursor;
    GetCursorPos(&Cursor);
    // The preview follows the mouse, so the keyboard goes to the window that was used last.
    if (Windows.size() > 1 && FindFolderPlace(Id, Handle, Place) && PtInRect(&Place.Tile, Cursor))
    {
        ShowPreview(Instance, Place, Place.Tile, FindPreviewItems(Item.Steps[0]));
        return;
    }
    ClosePreview();
    if (Windows.empty()) RunSteps(Item.Steps);
    else if (WasActive(Windows[0].Window)) ShowWindowAsync(Windows[0].Window, SW_MINIMIZE);
    else SwitchToApp(Windows[0].Window);
}

// Opens a folder, or runs a shortcut that has a button.
void OpenFolder(int Id, FolderStart Start = FolderStart::Items, HMONITOR Handle = nullptr, bool New = false)
{
    if (Id > ShortcutButton)
    {
        const std::vector<Shortcut> Items = UserShortcuts.Read();
        const auto Item = std::find_if(Items.begin(), Items.end(), [&](const Shortcut& Other) { return Other.Id == Id - ShortcutButton; });
        if (Item == Items.end()) ShowNotification(L"This shortcut was removed. Right-click it and choose Unpin from taskbar.", NIIF_INFO);
        else if (Start == FolderStart::Items) ClickShortcut(Id, *Item, Handle, New || (GetAsyncKeyState(VK_SHIFT) & 0x8000));
        else if (Start == FolderStart::Menu) OpenSettings(ShortcutPage);
        return;
    }
    ClosePreview();
    const std::vector<Shortcut> Folders = UserFolders.Read();
    const auto Folder = std::find_if(Folders.begin(), Folders.end(), [&](const Shortcut& Item) { return Item.Id == Id; });
    if (Folder == Folders.end())
    {
        ShowNotification(L"This folder was removed. Right-click it and choose Unpin from taskbar.", NIIF_INFO);
        return;
    }
    FolderPlace Place;
    if (Folder->Steps.empty() && Start == FolderStart::Items) Start = FolderStart::Apps;
    if (FindFolderPlace(Id, Handle, Place)) ToggleFolder(Instance, *Folder, Place, Links.GetPlaced().count(Id) != 0, Start, { SaveFolder, RemoveFolder, [](const std::wstring& Step) { return Links.KeepStep(Step); }, [] { OpenSettings(FolderPage); } });
}

void MakeFolder(HMONITOR Handle)
{
    const int Id = UserFolders.Save({ 0, L"Folder", {} });
    if (!Id)
    {
        ShowNotification(L"You already have 12 folders. Remove one first.", NIIF_INFO);
        return;
    }
    UpdateFolders();
    OpenFolder(Id, FolderStart::Apps, Handle);
}

void AddToFolder(int Id, const std::vector<std::wstring>& Steps)
{
    for (Shortcut& Folder : UserFolders.Read())
    {
        if (Folder.Id != Id) continue;
        for (const std::wstring& Step : Steps)
        {
            if (Folder.Steps.size() < ShortcutStore::MaxSteps && std::find(Folder.Steps.begin(), Folder.Steps.end(), Step) == Folder.Steps.end()) Folder.Steps.push_back(Links.KeepStep(Step));
        }
        SaveFolder(Folder);
        RefreshFolder(Folder);
        return;
    }
}

// Opens a placed folder when the user holds something over it, so that it can be dropped inside.
void WatchFolderDrag()
{
    static bool WasDown;
    static bool Ignore;
    static ULONGLONG HoverStart;
    static POINT HoverPoint;
    static POINT PressPoint;
    static int ReleasedTicks;
    if (!(GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON) & 0x8000))
    {
        // The drop arrives shortly after the button is up.
        if (WasDown && ++ReleasedTicks > 3)
        {
            WasDown = false;
            HoldFolderMarks(false);
            EndFolderDrag();
        }
        return;
    }
    POINT Cursor;
    GetCursorPos(&Cursor);
    HWND Taskbar = GetAncestor(WindowFromPoint(Cursor), GA_ROOT);
    const bool Over = Taskbar && IsTaskbar(Taskbar);
    if (!WasDown || ReleasedTicks)
    {
        WasDown = true;
        ReleasedTicks = 0;
        HoverStart = 0;
        // The user is dragging one of the taskbar's own icons.
        Ignore = Over;
        PressPoint = Cursor;
    }
    if (Ignore && std::max(std::abs(Cursor.x - PressPoint.x), std::abs(Cursor.y - PressPoint.y)) > ButtonDragDistance) HoldFolderMarks(true);
    if (Ignore || !Over)
    {
        HoverStart = 0;
        return;
    }
    const ULONGLONG Now = GetTickCount64();
    if (!HoverStart || std::max(std::abs(Cursor.x - HoverPoint.x), std::abs(Cursor.y - HoverPoint.y)) > FolderHoverRange)
    {
        HoverStart = Now;
        HoverPoint = Cursor;
        return;
    }
    if (Now - HoverStart < FolderHoverTime) return;
    HoverStart = Now;
    for (const int Id : Links.GetPlaced())
    {
        if (Id > ShortcutButton) break;
        RECT Area;
        if (FindTaskbarButton(TaskbarReader.Get(), Taskbar, GetFolderAppId(Id), Area) && PtInRect(&Area, Cursor)) OpenFolder(Id, FolderStart::Drag);
    }
}

void OpenSettings(const std::wstring& Page, bool NewShortcut)
{
    SettingsHandler Handler;
    Handler.Read = ReadModel;
    Handler.SetEdge = [](const std::wstring& DeviceId, DWORD Edge) { SetTaskbarValue(SettingEdge, DeviceId, static_cast<int>(Edge)); };
    Handler.SetValue = SetRow;
    Handler.KeepColor = KeepColor;
    Handler.SaveShortcut = SaveShortcut;
    Handler.RemoveShortcut = RemoveShortcut;
    Handler.SaveFolder = SaveEditedFolder;
    Handler.RemoveFolder = RemoveFolder;
    Handler.Press = PressRow;
    ShowSettingsWindow(Instance, TrayIcon, Handler, Page, NewShortcut);
}

void ShowTrayMenu()
{
    HMENU Menu = CreatePopupMenu();
    AppendMenuW(Menu, MF_STRING, CommandOpen, L"Open");
    AppendMenuW(Menu, MF_STRING, CommandExit, L"Exit");
    SetMenuDefaultItem(Menu, CommandOpen, FALSE);
    POINT Cursor;
    GetCursorPos(&Cursor);
    SetForegroundWindow(MainWindow);
    const UINT Command = TrackPopupMenu(Menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, Cursor.x, Cursor.y, 0, MainWindow, nullptr);
    DestroyMenu(Menu);
    if (Command == CommandOpen) OpenSettings();
    else if (Command == CommandExit) DestroyWindow(MainWindow);
}

void StartPinRefresh()
{
    PinRefreshes = 0;
    SetTimer(MainWindow, PinTimer, PinDelays[0], nullptr);
}

// Loads the folder icons again, because the first ones can be placeholders.
void RefreshPinnedFolders()
{
    KillTimer(MainWindow, PinTimer);
    const bool Last = ++PinRefreshes >= ARRAYSIZE(PinDelays);
    ForgetStepIcons();
    UpdateFolders();
    Links.RefreshPins(Last);
    if (!Last) SetTimer(MainWindow, PinTimer, PinDelays[PinRefreshes], nullptr);
}

void OnExplorerStarted()
{
    StartPinRefresh();
    AddTrayIcon();
    MenuAttempts = 0;
    PlacesCorrected = false;
    if (!Paused) UpdatePause();
    if (IsEnabled()) Apply(true, false);
}

// Keeps only the taskbar sides when Explorer keeps closing. Turns the feature off when that does not help.
void OnExplorerClosed()
{
    OffsetsRefreshed = false;
    if (!IsEnabled() || !Guard.OnExit(GetTickCount64())) return;
    const DWORD Build = TaskbarOffsets.TimeDateStamp;
    if (GetStartLevel(ReadStartRecord(), Build) == StartFull)
    {
        WriteStartRecord({ Build, 0, StartReduced });
        Guard.Reset();
        return;
    }
    WriteStartRecord({ Build, 0, StartOff });
    Shared->Enabled = FALSE;
    Paused = true;
    UpdateExtras();
    SetStatus(PausedText, true);
}

LRESULT CALLBACK WindowProcedure(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == TaskbarCreatedMessage && TaskbarCreatedMessage)
    {
        OnExplorerStarted();
        return 0;
    }
    if (Message == RequestMessage && RequestMessage)
    {
        if (LParam == RequestOpenSettings) OpenSettings();
        else if (LParam == RequestNewFolder) MakeFolder(reinterpret_cast<HMONITOR>(WParam));
        else if (LParam == RequestNewShortcut) OpenSettings(ShortcutPage, true);
        else if (LParam == RequestOpenFolder) OpenFolder(static_cast<int>(WParam));
        else if (LParam == RequestToggleLock) RunCommand(ActionLockLayout, reinterpret_cast<HMONITOR>(WParam));
        else if (LParam >= RequestMenuItem && LParam <= RequestMenuItem + HighestCommand) RunCommand(static_cast<int>(LParam - RequestMenuItem), reinterpret_cast<HMONITOR>(WParam));
        else if (LParam >= ABE_LEFT && LParam <= ABE_BOTTOM && !IsLocked()) SetEdge(reinterpret_cast<HMONITOR>(WParam), static_cast<DWORD>(LParam));
        return 0;
    }
    switch (Message)
    {
    case WM_INPUT:
        HandleTaskbarMouseInput(LParam);
        break;

    case TrayIconMessage:
        if (LParam == WM_LBUTTONUP) OpenSettings();
        else if (LParam == WM_RBUTTONUP) ShowTrayMenu();
        return 0;

    case OffsetsReadyMessage:
    {
        auto Result = reinterpret_cast<ResolveResult*>(LParam);
        Resolving = false;
        OffsetsReady = Result->Status == ResolveStatus::Found;
        TaskbarOffsets = Result->Taskbar;
        ViewOffsets = Result->View;
        if (OffsetsReady)
        {
            FailedDownloads = 0;
            UpdatePause();
            if (IsEnabled()) Apply(true);
        }
        else
        {
            WaitToResolve = true;
            if (Result->Status == ResolveStatus::NotReachable) SetTimer(Window, RetryTimer, GetRetryMinutes(++FailedDownloads) * 60000, nullptr);
            // Report the same problem only once.
            SetStatus(Result->Error, FailedDownloads <= 1);
        }
        delete Result;
        return 0;
    }

    case ExplorerMessage:
        if (!WParam) OnExplorerClosed();
        else
        {
            if (!Paused) UpdatePause();
            if (IsEnabled()) Apply(true, false);
        }
        return 0;

    case FolderMessage:
    {
        CloseQuickSettings();
        const auto Click = static_cast<FolderClick>(HIWORD(WParam));
        // A folder has no new window that the middle button could open.
        if (Click == FolderClick::New && LOWORD(WParam) <= ShortcutButton) return 0;
        OpenFolder(LOWORD(WParam), Click == FolderClick::Menu ? FolderStart::Menu : FolderStart::Items, nullptr, Click == FolderClick::New);
        return 0;
    }

    case FolderDropMessage:
        AddToFolder(static_cast<int>(WParam), *std::unique_ptr<std::vector<std::wstring>>(reinterpret_cast<std::vector<std::wstring>*>(LParam)));
        return 0;

    case SiteIconMessage:
        UpdateFolders();
        RefreshFolderIcons();
        RefreshSettingsIcons();
        return 0;

    case MediaMessage:
        SetOverlayMedia(GetMedia(), MainWindow, MediaClickMessage);
        RefreshMediaCard();
        return 0;

    case MediaClickMessage:
        CloseQuickSettings();
        if (WParam == static_cast<WPARAM>(MediaPart::Toggle)) SendMediaCommand(MediaCommand::Toggle);
        else if (WParam == static_cast<WPARAM>(MediaPart::Next)) SendMediaCommand(MediaCommand::Next);
        else
        {
            FolderPlace Place = {};
            HWND Tile = reinterpret_cast<HWND>(LParam);
            if (IsWindow(Tile) && GetWindowRect(Tile, &Place.Tile) && FillPlace(GetAncestor(Tile, GA_ROOT), Place)) ToggleMediaCard(Instance, Place);
        }
        return 0;

    case TrayClickMessage:
    {
        FolderPlace Place = {};
        HWND Tile = reinterpret_cast<HWND>(LParam);
        if (!IsWindow(Tile) || !GetWindowRect(Tile, &Place.Tile) || !FillPlace(GetAncestor(Tile, GA_ROOT), Place)) return 0;
        switch (static_cast<TrayPart>(LOWORD(WParam)))
        {
        case TrayPart::HiddenIcons:
            Place.Tile = GetTrayArrow(Place.Tile, Place.Edge % 2 == 0, Place.Dpi);
            ToggleHiddenIcons(Place);
            break;
        case TrayPart::QuickSettings: ToggleQuickSettings(Place); break;
        case TrayPart::Scroll: ScrollVolumeOn(MonitorFromWindow(Place.Taskbar, MONITOR_DEFAULTTONEAREST), static_cast<short>(HIWORD(WParam))); break;
        }
        return 0;
    }

    case ShelfClickMessage:
        CloseQuickSettings();
        ClosePreview();
        RestoreParkedWindow(reinterpret_cast<HWND>(WParam));
        return 0;

    case FolderStateMessage:
        ShowFolderStates();
        return 0;

    case StartExitMessage:
        SetTimer(Window, StartTimer, StartDelay, nullptr);
        return 0;

    case WM_DISPLAYCHANGE:
        RefreshSettingsWindow();
        UpdateExtras();
        PlacesCorrected = false;
        if (IsEnabled()) SetTimer(Window, ApplyTimer, ApplyDelay, nullptr);
        return 0;

    case WM_TIMER:
        if (WParam == AutoHideTimer) UpdateAutoHide();
        else if (WParam == FolderTimer) WatchFolderDrag();
        else if (WParam == PinTimer) RefreshPinnedFolders();
        else if (WParam == StateTimer) ShareMenu();
        else if (WParam == FocusTimer)
        {
            SetFocusTimer(false);
            ShowNotification(L"Your focus time is over.", NIIF_INFO);
        }
        else if (WParam == ApplyTimer)
        {
            KillTimer(Window, ApplyTimer);
            if (IsEnabled()) Apply(true);
        }
        else if (WParam == RetryTimer)
        {
            KillTimer(Window, RetryTimer);
            WaitToResolve = false;
            if (IsEnabled()) Apply(true);
        }
        else if (WParam == CheckTimer)
        {
            KillTimer(Window, CheckTimer);
            CheckPlaces();
        }
        else if (WParam == MenuTimer)
        {
            KillTimer(Window, MenuTimer);
            if (IsEnabled()) Apply(true, false);
        }
        else if (WParam == StartTimer && ConnectStartMenu(StartModule, Window, StartExitMessage)) KillTimer(Window, StartTimer);
        return 0;

    case WM_DESTROY:
        StopTaskbarMouse();
        KillTimer(Window, AutoHideTimer);
        SetAutoHideMonitors({});
        // The buttons must be back before Explorer rebuilds its taskbars.
        StopShelf();
        if (StopFolderApps()) Sleep(ButtonTime);
        StopMedia();
        StopOverlays();
        if (OffsetsReady && IsEnabled()) Apply(false);
        RemoveTrayIcon();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

// A Data folder next to the app makes it portable.
std::wstring FindDataFolder()
{
    const std::wstring Portable = AppFolder + L"\\Data";
    const DWORD Attributes = GetFileAttributesW(Portable.c_str());
    if (Attributes != INVALID_FILE_ATTRIBUTES && (Attributes & FILE_ATTRIBUTE_DIRECTORY)) return Portable;

    PWSTR Folder = nullptr;
    std::wstring Result = Portable;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &Folder))) Result = std::wstring(Folder) + L"\\Taskbar Studio";
    CoTaskMemFree(Folder);
    return Result;
}

bool Initialize()
{
    wchar_t Path[MAX_PATH];
    const DWORD Length = GetModuleFileNameW(nullptr, Path, MAX_PATH);
    if (!Length || Length >= MAX_PATH) return false;
    AppPath = Path;
    AppFolder.assign(Path, wcsrchr(Path, L'\\'));
    DataFolder = FindDataFolder();
    CreateDirectoryW(DataFolder.c_str(), nullptr);
    Store.Open(DataFolder + L"\\Settings.ini");
    UserShortcuts.Open(DataFolder + L"\\Shortcuts.ini");
    UserFolders.Open(DataFolder + L"\\Folders.ini", true);
    Links.Open(AppPath, DataFolder);
    TaskbarReader = CreateTaskbarReader();

    ExplorerModule = LoadLibraryW((AppFolder + L"\\TaskbarStudioHook.dll").c_str());
    StartModule = LoadLibraryW((AppFolder + L"\\TaskbarStudioStart.dll").c_str());
    HANDLE Mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(SharedState), SharedMemoryName);
    if (!ExplorerModule || !StartModule || !Mapping) return false;
    Shared = static_cast<SharedState*>(MapViewOfFile(Mapping, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, sizeof(SharedState)));
    if (!Shared) return false;
    if (HANDLE MenuMapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(MenuState), MenuMemoryName))
    {
        SharedMenu = static_cast<MenuState*>(MapViewOfFile(MenuMapping, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, sizeof(MenuState)));
    }

    TaskbarCreatedMessage = RegisterWindowMessageW(L"TaskbarCreated");
    WNDCLASSW Class = {};
    Class.lpfnWndProc = WindowProcedure;
    Class.hInstance = Instance;
    Class.lpszClassName = AppWindowClassName;
    if (!RegisterClassW(&Class)) return false;

    // A hidden top-level window, since message-only windows get no broadcasts.
    MainWindow = CreateWindowExW(WS_EX_TOOLWINDOW, AppWindowClassName, AppName, WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, Instance, nullptr);
    return MainWindow != nullptr;
}

void RunMessageLoop()
{
    // Watches the registry keys that hold the Windows settings.
    const wchar_t* const Paths[] = { ExplorerKey, SearchKey };
    HKEY Keys[ARRAYSIZE(Paths)] = {};
    HANDLE Changed = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    const auto Watch = [&](HKEY Key) { if (Key && Changed) RegNotifyChangeKeyValue(Key, FALSE, REG_NOTIFY_CHANGE_LAST_SET, Changed, TRUE); };
    for (size_t Index = 0; Index < ARRAYSIZE(Paths); Index++)
    {
        RegOpenKeyExW(HKEY_CURRENT_USER, Paths[Index], 0, KEY_NOTIFY, &Keys[Index]);
        Watch(Keys[Index]);
    }
    // Tells when the user pins or unpins a folder.
    HANDLE Pinned = FindFirstChangeNotificationW(GetPinnedPath().c_str(), FALSE, FILE_NOTIFY_CHANGE_FILE_NAME);
    std::vector<HANDLE> Events;
    if (Changed) Events.push_back(Changed);
    if (Pinned != INVALID_HANDLE_VALUE) Events.push_back(Pinned);
    for (;;)
    {
        const DWORD Result = MsgWaitForMultipleObjectsEx(static_cast<DWORD>(Events.size()), Events.data(), INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        if (Result < WAIT_OBJECT_0 + Events.size())
        {
            if (Events[Result - WAIT_OBJECT_0] == Pinned)
            {
                FindNextChangeNotification(Pinned);
                UpdateFolders();
                RefreshSettingsWindow();
                continue;
            }
            for (HKEY Key : Keys) Watch(Key);
            OnWindowsSettingChanged();
            continue;
        }
        MSG Message;
        while (PeekMessageW(&Message, nullptr, 0, 0, PM_REMOVE))
        {
            if (Message.message == WM_QUIT) return;
            if (TranslateSettingsMessage(Message) || TranslateFolderMessage(Message) || TranslateMediaMessage(Message)) continue;
            TranslateMessage(&Message);
            DispatchMessageW(&Message);
        }
    }
}
}

int WINAPI wWinMain(HINSTANCE CurrentInstance, HINSTANCE, PWSTR CommandLine, int)
{
    Instance = CurrentInstance;
    RequestMessage = RegisterWindowMessageW(RequestMessageName);
    HANDLE Mutex = CreateMutexW(nullptr, FALSE, L"Local\\TaskbarStudio.Instance");
    if (!Mutex) return 1;
    const int FolderId = ReadFolderArgument(CommandLine);
    if (GetLastError() == ERROR_ALREADY_EXISTS)
    {
        // Hands over to the copy that is already running.
        if (HWND Existing = FindWindowW(AppWindowClassName, nullptr))
        {
            DWORD Process = 0;
            GetWindowThreadProcessId(Existing, &Process);
            AllowSetForegroundWindow(Process);
            PostMessageW(Existing, RequestMessage, static_cast<WPARAM>(FolderId), FolderId ? RequestOpenFolder : RequestOpenSettings);
        }
        return 0;
    }

    SetCurrentProcessExplicitAppUserModelID(AppUserModelId);
    if (FAILED(OleInitialize(nullptr)) || !Initialize())
    {
        MessageBoxW(nullptr, L"Taskbar Studio could not start.", AppName, MB_ICONERROR);
        return 1;
    }
    for (int Id = 0; Id < SettingCount; Id++) LastWindowsValues[Id] = ReadWindowsValue(Id);
    PrepareStartup();
    TrayIcon = CreateTrayIcon();
    AddTrayIcon();
    Support = CheckSupport(ReadWindowsBuild());
    if (IsEnabled())
    {
        if (Support == WindowsSupport::Ready) ReadKnownOffsets();
        UpdatePause();
        // Explorer already has these settings when the add-on was in time.
        if (IsEnabled()) Apply(true, false);
    }
    if (Support == WindowsSupport::Ready) WatchExplorer(ExplorerModule, MainWindow, ExplorerMessage);
    if (!ConnectStartMenu(StartModule, MainWindow, StartExitMessage)) SetTimer(MainWindow, StartTimer, StartDelay, nullptr);
    ConnectPanels(StartModule);
    OpenSiteIcons(DataFolder + L"\\Icons", MainWindow, SiteIconMessage);
    UpdateMouse();
    UpdateExtras();
    UpdateFolders();
    StartPinRefresh();
    if (FolderId) OpenFolder(FolderId);
    else if (!wcsstr(CommandLine, BackgroundArgument)) OpenSettings();
    RunMessageLoop();
    // End at once, because threads may still be loading icons into static data.
    TerminateProcess(GetCurrentProcess(), 0);
    return 0;
}
