#pragma once
#include <windows.h>

// Contract between the tray app and the DLL inside Explorer.
constexpr wchar_t SharedMemoryName[] = L"Local\\TaskbarStudio.State";
constexpr wchar_t CommandMessageName[] = L"TaskbarStudio.Command";
constexpr wchar_t RequestMessageName[] = L"TaskbarStudio.Request";
constexpr wchar_t AppWindowClassName[] = L"TaskbarStudio.Window";
constexpr LPARAM RequestOpenSettings = 4;
constexpr DWORD SharedVersion = 5;
constexpr DWORD MaxMonitors = 16;

enum class HookStatus : LONG
{
    NoReply,
    Active,
    Inactive,
    VersionMismatch,
    TaskbarMismatch,
    HookFailed,
};

// Settings that can differ per display. Edges use the ABE_* values: left 0, top 1, right 2, bottom 3.
enum DisplaySetting { SettingEdge, SettingAlignment, SettingSize, SettingIconSize, SettingSearch, SettingTaskView, SettingBadges, SettingFlashing, SettingShareWindow, SettingCorner, DisplaySettingCount };

// The section in Settings.ini and the highest valid value of each display setting.
inline const wchar_t* DisplaySettingSection(int Id)
{
    static const wchar_t* const Sections[DisplaySettingCount] = {
        L"Monitors", L"TaskbarAl", L"TaskbarSize", L"IconSizePreference", L"SearchboxTaskbarMode",
        L"ShowTaskViewButton", L"TaskbarBadges", L"TaskbarFlashing", L"TaskbarSn", L"TaskbarSd",
    };
    return Sections[Id];
}

// Marks a setting that follows Windows.
constexpr LONG NoOverride = -1;

struct MonitorSettings
{
    wchar_t DeviceId[128];
    LONG Values[DisplaySettingCount];
};

// Function locations, valid only for the module build they came from.
constexpr DWORD MaxFunctions = 12;
struct ModuleOffsets
{
    DWORD TimeDateStamp;
    DWORD SizeOfImage;
    DWORD Functions[MaxFunctions];
};

enum TaskbarFunction
{
    LoadSettings, SettingsConstructor, SettingsLocation, RequiredTaskbarFunctionCount,
    GetAlignment = RequiredTaskbarFunctionCount, GetSize, GetIconSize, GetSearch, GetTaskView, GetBadges, GetFlashing, GetShareWindow, TaskbarFunctionCount
};
static_assert(TaskbarFunctionCount <= MaxFunctions);
enum ViewFunction { ShowTaskbarMenu, ViewFunctionCount };

// Finds a loaded module and checks that the offsets belong to it.
inline BYTE* FindMatchingModule(const wchar_t* Name, const ModuleOffsets& Offsets, DWORD Count)
{
    BYTE* Base = reinterpret_cast<BYTE*>(GetModuleHandleW(Name));
    if (!Base) return nullptr;
    auto Headers = reinterpret_cast<IMAGE_NT_HEADERS*>(Base + reinterpret_cast<IMAGE_DOS_HEADER*>(Base)->e_lfanew);
    if (Headers->FileHeader.TimeDateStamp != Offsets.TimeDateStamp || Headers->OptionalHeader.SizeOfImage != Offsets.SizeOfImage) return nullptr;
    for (DWORD Index = 0; Index < Count; Index++)
    {
        if (!Offsets.Functions[Index] || Offsets.Functions[Index] >= Offsets.SizeOfImage) return nullptr;
    }
    return Base;
}

struct SharedState
{
    DWORD Version;
    BOOL Enabled;
    // Tells a connected Explorer to rebuild its taskbars. Explorer answers if it did.
    BOOL Rebuild;
    ModuleOffsets Taskbar;
    ModuleOffsets View;
    DWORD MonitorCount;
    MonitorSettings Monitors[MaxMonitors];
    volatile LONG Status;
    volatile LONG MenuActive;
};

// Gets an identifier that stays the same when Windows renumbers displays.
inline bool GetMonitorDeviceId(HMONITOR Monitor, wchar_t (&DeviceId)[128])
{
    MONITORINFOEXW Info = {};
    Info.cbSize = sizeof(Info);
    if (!GetMonitorInfoW(Monitor, &Info)) return false;

    DISPLAY_DEVICEW Device = { sizeof(Device) };
    if (!EnumDisplayDevicesW(Info.szDevice, 0, &Device, EDD_GET_DEVICE_INTERFACE_NAME)) return false;
    return Device.DeviceID[0] && wcscpy_s(DeviceId, Device.DeviceID) == 0;
}

// Reads the chosen edge of a monitor from the running tray app.
inline bool ReadSharedEdge(HMONITOR Monitor, DWORD& Edge)
{
    wchar_t DeviceId[128];
    if (!Monitor || !GetMonitorDeviceId(Monitor, DeviceId)) return false;
    HANDLE Mapping = OpenFileMappingW(FILE_MAP_READ, FALSE, SharedMemoryName);
    if (!Mapping) return false;

    bool Found = false;
    if (auto Shared = static_cast<const SharedState*>(MapViewOfFile(Mapping, FILE_MAP_READ, 0, 0, sizeof(SharedState))))
    {
        if (Shared->Version == SharedVersion && Shared->Enabled && Shared->MonitorCount <= MaxMonitors)
        {
            for (DWORD Index = 0; Index < Shared->MonitorCount && !Found; Index++)
            {
                const MonitorSettings& Entry = Shared->Monitors[Index];
                if (_wcsnicmp(Entry.DeviceId, DeviceId, ARRAYSIZE(DeviceId)) != 0) continue;
                Edge = static_cast<DWORD>(Entry.Values[SettingEdge]);
                Found = Edge <= 3;
            }
        }
        UnmapViewOfFile(Shared);
    }
    CloseHandle(Mapping);
    return Found;
}
