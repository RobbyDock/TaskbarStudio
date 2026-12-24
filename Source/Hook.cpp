// Runs inside Explorer and gives each secondary taskbar its own settings.
#include "Shared.h"
#include "SavedState.h"
#include "StartRecord.h"
#include "TaskbarMenu.h"
#include "DesktopCorner.h"
#include "TaskbarValues.h"
#include "TaskbarWindows.h"
#include "FolderApps.h"
#include "PanelEdge.h"
#include "TrayMonitor.h"
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <ole2.h>
#include <MinHook.h>

namespace
{
using RegGetValueFunction = LSTATUS(WINAPI*)(HKEY, LPCWSTR, LPCWSTR, DWORD, LPDWORD, PVOID, LPDWORD);
using LoadSettingsFunction = HRESULT (*)(void*);
using SettingsConstructorFunction = void* (*)(void*, void*, IUnknown*);
using SettingsLocationFunction = int (*)(void*);

constexpr wchar_t AdvancedKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced";

// CSecondaryTray keeps its monitor in one of its first values. This is the usual one.
constexpr size_t TraySlots = 32;
size_t TrayMonitorSlot = 9;

// A start counts as good after this time.
constexpr DWORD StableTime = 30000;

SRWLOCK StateLock = SRWLOCK_INIT;
SRWLOCK InstallLock = SRWLOCK_INIT;
SharedState State = {};
TaskbarValues SecondarySettings;

bool Installed;
// Set once every taskbar was created with the current settings.
bool UpToDate;
bool HideSecondaryTaskbars;
// Only the sides of the taskbars change, because Explorer kept closing.
bool Reduced;
thread_local const DWORD* EdgeOverride;

constexpr UINT_PTR CornerTimer = 0x5453;
constexpr UINT_PTR HiddenTimer = 0x5454;
constexpr UINT HiddenInterval = 2000;

RegGetValueFunction OriginalRegGetValue;
LoadSettingsFunction OriginalLoadSettings;
SettingsConstructorFunction OriginalSettingsConstructor;
SettingsLocationFunction OriginalSettingsLocation;

bool FindValue(HMONITOR Monitor, DisplaySetting Setting, LONG& Value)
{
    wchar_t DeviceId[128];
    if (!Monitor || !GetMonitorDeviceId(Monitor, DeviceId)) return false;

    bool Found = false;
    AcquireSRWLockShared(&StateLock);
    if (State.Enabled)
    {
        for (DWORD Index = 0; Index < State.MonitorCount && !Found; Index++)
        {
            if (_wcsicmp(State.Monitors[Index].DeviceId, DeviceId) != 0) continue;
            Value = State.Monitors[Index].Values[Setting];
            Found = Value >= 0;
        }
    }
    ReleaseSRWLockShared(&StateLock);
    return Found;
}

bool FindEdge(HMONITOR Monitor, DWORD& Edge)
{
    LONG Value;
    if (!FindValue(Monitor, SettingEdge, Value) || Value > ABE_BOTTOM) return false;
    Edge = static_cast<DWORD>(Value);
    return true;
}

HWND FindSecondaryTaskbar(IUnknown* Site)
{
    IOleWindow* OleWindow = nullptr;
    if (!Site || FAILED(Site->QueryInterface(IID_PPV_ARGS(&OleWindow)))) return nullptr;

    HWND Window = nullptr;
    HRESULT Result = OleWindow->GetWindow(&Window);
    OleWindow->Release();
    if (FAILED(Result) || !Window) return nullptr;

    HWND Root = GetAncestor(Window, GA_ROOT);
    wchar_t ClassName[64] = L"";
    GetClassNameW(Root, ClassName, ARRAYSIZE(ClassName));
    return _wcsicmp(ClassName, L"Shell_SecondaryTrayWnd") == 0 ? Root : nullptr;
}

// Replaces the values Taskbar.dll reads for the location and multi-monitor settings.
LSTATUS WINAPI RegGetValueHook(HKEY Key, LPCWSTR SubKey, LPCWSTR Value, DWORD Flags, LPDWORD Type, PVOID Data, LPDWORD Size)
{
    const DWORD Capacity = Size ? *Size : 0;
    LSTATUS Result = OriginalRegGetValue(Key, SubKey, Value, Flags, Type, Data, Size);
    if (!Value || !Data || Capacity < sizeof(DWORD)) return Result;

    DWORD Replacement;
    if (EdgeOverride && _wcsicmp(Value, L"TaskbarLocation") == 0) Replacement = *EdgeOverride;
    else if (HideSecondaryTaskbars && _wcsicmp(Value, L"MMTaskbarEnabled") == 0) Replacement = 0;
    else return Result;

    *static_cast<DWORD*>(Data) = Replacement;
    *Size = sizeof(DWORD);
    if (Type) *Type = REG_DWORD;
    return ERROR_SUCCESS;
}

// Windows shows the corner only on the main taskbar.
BOOL CALLBACK UpdateCorner(HWND Window, LPARAM)
{
    wchar_t ClassName[64] = L"";
    GetClassNameW(Window, ClassName, ARRAYSIZE(ClassName));
    if (_wcsicmp(ClassName, L"Shell_SecondaryTrayWnd") != 0) return TRUE;
    LONG Value = 0;
    HMONITOR Monitor = static_cast<HMONITOR>(GetPropW(Window, L"TaskbarMonitor"));
    if (!Monitor) Monitor = MonitorFromWindow(Window, MONITOR_DEFAULTTONULL);
    UpdateDesktopCorner(Window, FindValue(Monitor, SettingCorner, Value) && Value != 0);
    return TRUE;
}

void CALLBACK OnCornerTimer(HWND Window, UINT, UINT_PTR Timer, DWORD)
{
    KillTimer(Window, Timer);
    EnumThreadWindows(GetCurrentThreadId(), UpdateCorner, 0);
}

// Waits until new taskbar windows are complete.
void ScheduleCorners() { SetTimer(FindWindowW(L"Shell_TrayWnd", nullptr), CornerTimer, 300, OnCornerTimer); }

bool IsMonitor(HMONITOR Monitor)
{
    MONITORINFO Info = { sizeof(Info) };
    return GetMonitorInfoW(Monitor, &Info) != FALSE;
}

// Finds the display of a taskbar that is being created. Searches when Windows keeps it in another place.
HMONITOR FindTrayMonitor(void* Tray)
{
    ULONG_PTR Slots[TraySlots] = {};
    SIZE_T Read = 0;
    // ReadProcessMemory fails safely if the object is smaller than expected.
    for (size_t Count = TraySlots; Count && !ReadProcessMemory(GetCurrentProcess(), Tray, Slots, Count * sizeof(ULONG_PTR), &Read); Count /= 2) Read = 0;
    const size_t Count = Read / sizeof(ULONG_PTR);
    if (TrayMonitorSlot < Count)
    {
        const HMONITOR Monitor = reinterpret_cast<HMONITOR>(Slots[TrayMonitorSlot]);
        if (Monitor && IsMonitor(Monitor)) return Monitor;
    }
    const size_t Found = FindMonitorSlot(Slots, Count, IsMonitor);
    if (Found == Count) return nullptr;
    TrayMonitorSlot = Found;
    return reinterpret_cast<HMONITOR>(Slots[Found]);
}

HRESULT LoadSettingsHook(void* Tray)
{
    HMONITOR Monitor = FindTrayMonitor(Tray);
    DWORD Edge;
    EdgeOverride = FindEdge(Monitor, Edge) ? &Edge : nullptr;
    HRESULT Result = OriginalLoadSettings(Tray);
    EdgeOverride = nullptr;
    ScheduleCorners();
    return Result;
}

// Records which settings objects belong to secondary taskbars.
void* SettingsConstructorHook(void* Settings, void* Host, IUnknown* Site)
{
    void* Result = OriginalSettingsConstructor(Settings, Host, Site);
    HWND Taskbar = FindSecondaryTaskbar(Site);

    if (Taskbar) SecondarySettings.Add(Settings, Taskbar);
    else SecondarySettings.Remove(Settings);
    return Result;
}

// Gets the secondary taskbar that a settings object belongs to.
HMONITOR FindSettingsMonitor(void* Settings)
{
    HWND Taskbar = SecondarySettings.FindTaskbar(Settings);
    if (!Taskbar) return nullptr;

    HMONITOR Monitor = static_cast<HMONITOR>(GetPropW(Taskbar, L"TaskbarMonitor"));
    return Monitor ? Monitor : MonitorFromWindow(Taskbar, MONITOR_DEFAULTTONULL);
}

// The main taskbar also gives the hidden icons their direction. They can belong to another taskbar.
bool FindHiddenIconsEdge(DWORD& Edge)
{
    if (ReadOpeningEdge(HiddenIconsEdge, Edge)) return true;
    HWND Panel = FindWindowW(HiddenIconsClass, nullptr);
    if (!Panel || !IsWindowVisible(Panel)) return false;
    // An open panel keeps the focus until it closes. Only the menu of an icon takes it away before.
    GUITHREADINFO Info = { sizeof(Info) };
    if (GetForegroundWindow() == Panel || (GetGUIThreadInfo(0, &Info) && (Info.flags & (GUI_INMENUMODE | GUI_POPUPMENUMODE)))) return false;
    return FindTaskbarEdge(MonitorFromWindow(Panel, MONITOR_DEFAULTTONEAREST), Edge);
}

// Sets the edge the taskbar content is laid out for.
int SettingsLocationHook(void* Settings)
{
    return SecondarySettings.Read(Settings, SettingEdge, [Settings]
    {
        DWORD Edge;
        const HMONITOR Monitor = FindSettingsMonitor(Settings);
        const bool Found = Monitor ? FindEdge(Monitor, Edge) : FindHiddenIconsEdge(Edge);
        return Found ? static_cast<int>(Edge) : OriginalSettingsLocation(Settings);
    });
}

DWORD ReadWindowsSetting(const wchar_t* Name, DWORD Default)
{
    DWORD Value = Default;
    DWORD Size = sizeof(Value);
    return RegGetValueW(HKEY_CURRENT_USER, AdvancedKey, Name, RRF_RT_REG_DWORD, nullptr, &Value, &Size) == ERROR_SUCCESS ? Value : Default;
}

// Replaces one setting of a secondary taskbar. The value has the same meaning as in the registry.
template <DisplaySetting Setting, typename Result>
struct SettingHook
{
    static inline Result (*Original)(void*);

    static Result Read(void* Settings)
    {
        return static_cast<Result>(SecondarySettings.Read(Settings, Setting, [Settings]
        {
            LONG Value;
            return FindValue(FindSettingsMonitor(Settings), Setting, Value) ? static_cast<int>(Value) : static_cast<int>(Original(Settings));
        }));
    }
};

// Taskbar.dll returns 0 for small and 1 for default. Vertical taskbars always use default.
struct SizeHook
{
    static inline int (*Original)(void*);

    static int Read(void* Settings)
    {
        return SecondarySettings.Read(Settings, SettingSize, [Settings]() -> int
        {
            LONG Size;
            if (!FindValue(FindSettingsMonitor(Settings), SettingSize, Size)) return Original(Settings);
            const int Edge = SettingsLocationHook(Settings);
            return Edge == ABE_LEFT || Edge == ABE_RIGHT || Size != 1;
        });
    }
};

// Taskbar.dll returns 0 for always, 1 for automatic and 2 for never.
struct IconSizeHook
{
    static inline int (*Original)(void*);

    static int Read(void* Settings)
    {
        return SecondarySettings.Read(Settings, SettingIconSize, [Settings]() -> int
        {
            const HMONITOR Monitor = FindSettingsMonitor(Settings);
            LONG Size;
            LONG IconSize;
            const bool HasSize = FindValue(Monitor, SettingSize, Size);
            const bool HasIconSize = FindValue(Monitor, SettingIconSize, IconSize);
            if (!HasSize && !HasIconSize) return Original(Settings);
            if (!HasSize) Size = static_cast<LONG>(ReadWindowsSetting(L"TaskbarSize", 0));
            if (!HasIconSize) IconSize = static_cast<LONG>(ReadWindowsSetting(L"IconSizePreference", 2));
            if (Size == 1 || IconSize == 0) return 0;
            return IconSize == 2 ? 1 : 2;
        });
    }
};

// A setting that cannot be hooked keeps the Windows value.
template <typename Hook>
void InstallSetting(BYTE* Base, const ModuleOffsets& Offsets, TaskbarFunction Function)
{
    const DWORD Offset = Offsets.Functions[Function];
    if (!Offset || Offset >= Offsets.SizeOfImage) return;
    if (MH_CreateHook(Base + Offset, reinterpret_cast<void*>(Hook::Read), reinterpret_cast<void**>(&Hook::Original)) == MH_OK) MH_EnableHook(Base + Offset);
}

void InstallSettings(BYTE* Base, const ModuleOffsets& Offsets)
{
    InstallSetting<SettingHook<SettingAlignment, int>>(Base, Offsets, GetAlignment);
    InstallSetting<SizeHook>(Base, Offsets, GetSize);
    InstallSetting<IconSizeHook>(Base, Offsets, GetIconSize);
    InstallSetting<SettingHook<SettingSearch, int>>(Base, Offsets, GetSearch);
    InstallSetting<SettingHook<SettingTaskView, bool>>(Base, Offsets, GetTaskView);
    InstallSetting<SettingHook<SettingBadges, bool>>(Base, Offsets, GetBadges);
    InstallSetting<SettingHook<SettingFlashing, bool>>(Base, Offsets, GetFlashing);
    InstallSetting<SettingHook<SettingShareWindow, bool>>(Base, Offsets, GetShareWindow);
}

void** FindImport(BYTE* Base, const char* Name)
{
    auto Headers = reinterpret_cast<IMAGE_NT_HEADERS*>(Base + reinterpret_cast<IMAGE_DOS_HEADER*>(Base)->e_lfanew);
    const auto& Directory = Headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!Directory.VirtualAddress) return nullptr;

    for (auto Import = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(Base + Directory.VirtualAddress); Import->Name; Import++)
    {
        if (!Import->OriginalFirstThunk) continue;
        auto Lookup = reinterpret_cast<IMAGE_THUNK_DATA*>(Base + Import->OriginalFirstThunk);
        auto Address = reinterpret_cast<IMAGE_THUNK_DATA*>(Base + Import->FirstThunk);
        for (; Lookup->u1.AddressOfData; Lookup++, Address++)
        {
            if (IMAGE_SNAP_BY_ORDINAL(Lookup->u1.Ordinal)) continue;
            auto Entry = reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(Base + Lookup->u1.AddressOfData);
            if (strcmp(Entry->Name, Name) == 0) return reinterpret_cast<void**>(&Address->u1.Function);
        }
    }
    return nullptr;
}

bool ReplaceImport(void** Slot, void* Replacement)
{
    DWORD Protection;
    if (!VirtualProtect(Slot, sizeof(void*), PAGE_READWRITE, &Protection)) return false;
    InterlockedExchangePointer(Slot, Replacement);
    VirtualProtect(Slot, sizeof(void*), Protection, &Protection);
    return true;
}

HookStatus InstallHooks()
{
    const ModuleOffsets& Offsets = State.Taskbar;
    BYTE* Base = FindMatchingModule(L"Taskbar.dll", Offsets, RequiredTaskbarFunctionCount);
    if (!Base) return Installed ? HookStatus::Active : HookStatus::TaskbarMismatch;
    const DWORD Level = GetStartLevel(ReadStartRecord(), Offsets.TimeDateStamp);
    if (Installed)
    {
        if (Reduced && Level == StartFull)
        {
            InstallSettings(Base, Offsets);
            Reduced = false;
        }
        return HookStatus::Active;
    }
    if (Level >= StartOff) return HookStatus::Inactive;
    Reduced = Level == StartReduced;

    void** Import = FindImport(Base, "RegGetValueW");
    if (!Import || MH_Initialize() != MH_OK) return HookStatus::HookFailed;

    OriginalRegGetValue = reinterpret_cast<RegGetValueFunction>(*Import);
    bool Ready =
        MH_CreateHook(Base + Offsets.Functions[LoadSettings], reinterpret_cast<void*>(LoadSettingsHook), reinterpret_cast<void**>(&OriginalLoadSettings)) == MH_OK &&
        MH_CreateHook(Base + Offsets.Functions[SettingsConstructor], reinterpret_cast<void*>(SettingsConstructorHook), reinterpret_cast<void**>(&OriginalSettingsConstructor)) == MH_OK &&
        MH_CreateHook(Base + Offsets.Functions[SettingsLocation], reinterpret_cast<void*>(SettingsLocationHook), reinterpret_cast<void**>(&OriginalSettingsLocation)) == MH_OK &&
        MH_EnableHook(MH_ALL_HOOKS) == MH_OK;

    if (!Ready || !ReplaceImport(Import, reinterpret_cast<void*>(RegGetValueHook)))
    {
        MH_Uninitialize();
        return HookStatus::HookFailed;
    }
    if (!Reduced) InstallSettings(Base, Offsets);
    Installed = true;
    return HookStatus::Active;
}

HookStatus Install()
{
    AcquireSRWLockExclusive(&InstallLock);
    const HookStatus Status = InstallHooks();
    ReleaseSRWLockExclusive(&InstallLock);
    return Status;
}

// Rebuilds the secondary taskbars so that they read their edge again.
void RecreateSecondaryTaskbars(HWND Taskbar)
{
    const LPARAM Area = reinterpret_cast<LPARAM>(L"TraySettings");
    HideSecondaryTaskbars = true;
    SendMessageW(Taskbar, WM_SETTINGCHANGE, 0, Area);
    HideSecondaryTaskbars = false;
    SendMessageW(Taskbar, WM_SETTINGCHANGE, 0, Area);
}

BOOL CALLBACK RestoreButton(HWND Window, LPARAM Buttons)
{
    if (RemovePropW(Window, FolderAppProperty)) reinterpret_cast<ITaskbarList*>(Buttons)->AddTab(Window);
    return TRUE;
}

// Gives the windows of apps in folders their taskbar buttons back.
void RestoreButtons()
{
    ITaskbarList* Buttons = nullptr;
    if (FAILED(CoCreateInstance(CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&Buttons)))) return;
    if (SUCCEEDED(Buttons->HrInit())) EnumWindows(RestoreButton, reinterpret_cast<LPARAM>(Buttons));
    Buttons->Release();
}

// Shows the taskbars and buttons again when the app closed while they were hidden.
void CALLBACK OnHiddenTimer(HWND, UINT, UINT_PTR, DWORD)
{
    static bool Restored;
    if (FindWindowW(AppWindowClassName, nullptr))
    {
        Restored = false;
        return;
    }
    if (!Restored) RestoreButtons();
    Restored = true;
    for (HWND Taskbar : FindTaskbars())
    {
        if (!RemovePropW(Taskbar, AutoHideProperty)) continue;
        ShowWindow(Taskbar, SW_SHOWNA);
        PostMessageW(FindWindowW(L"Shell_TrayWnd", nullptr), WM_SETTINGCHANGE, SPI_SETWORKAREA, 0);
    }
}

// Gets the edge to mark in the menu.
bool ReadMenuEdge(HMONITOR Monitor, DWORD& Edge)
{
    if (FindEdge(Monitor, Edge)) return true;
    Edge = ReadWindowsSetting(L"TaskbarLocation", ABE_BOTTOM);
    return Edge <= ABE_BOTTOM;
}

struct SharedView
{
    HANDLE Mapping = OpenFileMappingW(FILE_MAP_READ | FILE_MAP_WRITE, FALSE, SharedMemoryName);
    SharedState* State = Mapping ? static_cast<SharedState*>(MapViewOfFile(Mapping, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, sizeof(SharedState))) : nullptr;

    ~SharedView()
    {
        if (State) UnmapViewOfFile(State);
        if (Mapping) CloseHandle(Mapping);
    }
};

bool CopyState(const SharedState& Shared)
{
    if (Shared.Version != SharedVersion || Shared.MonitorCount > MaxMonitors) return false;

    // The hooks stay in memory, so the DLL must never unload.
    HMODULE Pinned;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&CopyState), &Pinned);

    AcquireSRWLockExclusive(&StateLock);
    State = Shared;
    for (MonitorSettings& Monitor : State.Monitors) Monitor.DeviceId[ARRAYSIZE(Monitor.DeviceId) - 1] = 0;
    ReleaseSRWLockExclusive(&StateLock);
    return true;
}

void RunCommand(HWND Taskbar)
{
    const SharedView Shared;
    if (!Shared.State) return;

    HookStatus Status = HookStatus::VersionMismatch;
    const bool Rebuild = Shared.State->Rebuild || !UpToDate || !HasSameSettings(State, *Shared.State);
    if (Installed && Rebuild) SecondarySettings.KeepCurrent();
    if (CopyState(*Shared.State))
    {
        Status = State.Enabled ? Install() : HookStatus::Inactive;
        const bool Menu = Installed && !Reduced && InstallTaskbarMenu(State.View, ReadMenuEdge);
        InterlockedExchange(&Shared.State->MenuActive, Menu);
        if (Installed)
        {
            Shared.State->Rebuild = Rebuild;
            if (Rebuild) RecreateSecondaryTaskbars(Taskbar);
            UpToDate = true;
            ScheduleCorners();
            SetTimer(Taskbar, HiddenTimer, HiddenInterval, OnHiddenTimer);
        }
    }
    InterlockedExchange(&Shared.State->Status, static_cast<LONG>(Status));
}

bool ReadSavedSettings(SharedState& Saved)
{
    PWSTR Folder = nullptr;
    const bool Found = SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &Folder)) &&
        ReadState(GetSavedStatePath(std::wstring(Folder) + L"\\Taskbar Studio"), Saved);
    CoTaskMemFree(Folder);
    return Found;
}

// Forgets the earlier starts when Explorer keeps running.
DWORD WINAPI ConfirmStart(void*)
{
    Sleep(StableTime);
    StartRecord Record = ReadStartRecord();
    Record.Starts = 0;
    WriteStartRecord(Record);
    return 0;
}

// Installs the hooks before Explorer reads its settings for the first time.
void ConnectEarly()
{
    static LONG Tried;
    if (InterlockedExchange(&Tried, 1)) return;

    // The app is not running yet after signing in. It left its settings in a file.
    const SharedView Shared;
    SharedState Saved;
    const SharedState* Source = Shared.State;
    if (!Source && ReadSavedSettings(Saved)) Source = &Saved;
    if (!Source || !Source->Enabled || !CopyState(*Source)) return;

    // Taskbar.dll loads here, so that its first read of the settings is ready. Explorer uses the same copy.
    wchar_t Folder[MAX_PATH] = L"";
    GetSystemDirectoryW(Folder, MAX_PATH);
    LoadLibraryW((std::wstring(Folder) + L"\\Taskbar.dll").c_str());
    const DWORD Build = State.Taskbar.TimeDateStamp;
    if (!FindMatchingModule(L"Taskbar.dll", State.Taskbar, RequiredTaskbarFunctionCount)) return;

    StartRecord Record = BeginStart(ReadStartRecord(), Build);
    // The way out when nothing else works: hold Ctrl and Shift.
    if (GetAsyncKeyState(VK_CONTROL) < 0 && GetAsyncKeyState(VK_SHIFT) < 0) Record = { Build, 0, StartOff };
    WriteStartRecord(Record);
    if (Record.Level >= StartOff) return;
    UpToDate = Install() == HookStatus::Active && !FindWindowW(L"Shell_SecondaryTrayWnd", nullptr);
    if (HANDLE Thread = CreateThread(nullptr, 0, ConfirmStart, nullptr, 0, nullptr)) CloseHandle(Thread);
}

}

// Handles commands on the taskbar thread.
extern "C" __declspec(dllexport) LRESULT CALLBACK TaskbarHookProc(int Code, WPARAM WParam, LPARAM LParam)
{
    static const UINT CommandMessage = RegisterWindowMessageW(CommandMessageName);
    if (Code == HC_ACTION)
    {
        auto Message = reinterpret_cast<const CWPSTRUCT*>(LParam);
        if (CommandMessage && Message->message == CommandMessage) RunCommand(Message->hwnd);
    }
    return CallNextHookEx(nullptr, Code, WParam, LParam);
}

// Runs when Explorer loads the add-on, before its taskbars exist.
extern "C" __declspec(dllexport) void ConnectAtStart() { ConnectEarly(); }

// Runs on the taskbar thread of a new Explorer.
extern "C" __declspec(dllexport) LRESULT CALLBACK TaskbarStartProc(int Code, WPARAM WParam, LPARAM LParam)
{
    static bool Connected;
    if (Code >= 0 && !Connected)
    {
        Connected = true;
        if (!Installed) ConnectEarly();
    }
    return CallNextHookEx(nullptr, Code, WParam, LParam);
}
