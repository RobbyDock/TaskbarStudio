#pragma once
#include "Shared.h"
#include <string>

// The settings that Explorer uses when it starts before the app.
struct SavedState
{
    DWORD Size;
    DWORD Check;
    SharedState State;
};

inline DWORD GetCheck(const SharedState& State)
{
    DWORD Hash = 2166136261u;
    const auto Bytes = reinterpret_cast<const BYTE*>(&State);
    for (size_t Index = 0; Index < sizeof(State); Index++) Hash = (Hash ^ Bytes[Index]) * 16777619u;
    return Hash;
}

inline std::wstring GetSavedStatePath(const std::wstring& DataFolder) { return DataFolder + L"\\Explorer.dat"; }

// Replaces the file in one step, so that Explorer never reads half of it.
inline bool SaveState(const std::wstring& Path, const SharedState& State)
{
    SavedState Saved = { sizeof(SavedState), GetCheck(State), State };
    const std::wstring Draft = Path + L".new";
    HANDLE File = CreateFileW(Draft.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (File == INVALID_HANDLE_VALUE) return false;
    DWORD Written = 0;
    const bool Done = WriteFile(File, &Saved, sizeof(Saved), &Written, nullptr) && Written == sizeof(Saved);
    CloseHandle(File);
    if (Done && MoveFileExW(Draft.c_str(), Path.c_str(), MOVEFILE_REPLACE_EXISTING)) return true;
    DeleteFileW(Draft.c_str());
    return false;
}

inline bool ReadState(const std::wstring& Path, SharedState& State)
{
    HANDLE File = CreateFileW(Path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (File == INVALID_HANDLE_VALUE) return false;
    SavedState Saved = {};
    DWORD Read = 0;
    LARGE_INTEGER Size = {};
    const bool Done = GetFileSizeEx(File, &Size) && Size.QuadPart == sizeof(Saved) && ReadFile(File, &Saved, sizeof(Saved), &Read, nullptr) && Read == sizeof(Saved);
    CloseHandle(File);
    if (!Done || Saved.Size != sizeof(Saved) || Saved.Check != GetCheck(Saved.State) || Saved.State.Version != SharedVersion || Saved.State.MonitorCount > MaxMonitors) return false;
    State = Saved.State;
    return true;
}

// Whether both hold the same settings. The order of the displays can differ.
inline bool HasSameSettings(const SharedState& First, const SharedState& Second)
{
    if (First.Enabled != Second.Enabled || First.MonitorCount != Second.MonitorCount || First.MonitorCount > MaxMonitors) return false;
    for (DWORD Index = 0; Index < First.MonitorCount; Index++)
    {
        DWORD Other = 0;
        while (Other < Second.MonitorCount && _wcsicmp(First.Monitors[Index].DeviceId, Second.Monitors[Other].DeviceId) != 0) Other++;
        if (Other == Second.MonitorCount || memcmp(First.Monitors[Index].Values, Second.Monitors[Other].Values, sizeof(MonitorSettings::Values)) != 0) return false;
    }
    return true;
}
