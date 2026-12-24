#pragma once
#include "Shared.h"

// The menu items that the app shares with the DLL inside Explorer.
constexpr wchar_t MenuMemoryName[] = L"Local\\TaskbarStudio.Menu";
constexpr DWORD MenuStateVersion = 2;
constexpr DWORD MaxMenuItems = 64;

// Requests that the menu sends to the app. The item ID is added to RequestMenuItem.
constexpr LPARAM RequestToggleLock = 5;
constexpr LPARAM RequestNewFolder = 6;
constexpr LPARAM RequestNewShortcut = 7;
// WPARAM is the folder ID.
constexpr LPARAM RequestOpenFolder = 8;
constexpr LPARAM RequestMenuItem = 100;

struct MenuEntry
{
    LONG Id;
    BOOL Toggle;
    // One bit for each entry in MenuState::Monitors.
    DWORD Checked;
    wchar_t Glyph[2];
    wchar_t Text[64];
};

struct MenuState
{
    // Zero while the app changes the items.
    volatile LONG Version;
    BOOL Locked;
    DWORD MonitorCount;
    ULONGLONG Monitors[MaxMonitors];
    DWORD ItemCount;
    MenuEntry Items[MaxMenuItems];
};

// Copies the items. Returns false when the app is not running or is changing them.
inline bool ReadMenuState(MenuState& Result)
{
    HANDLE Mapping = OpenFileMappingW(FILE_MAP_READ, FALSE, MenuMemoryName);
    if (!Mapping) return false;
    bool Valid = false;
    if (auto Shared = static_cast<const MenuState*>(MapViewOfFile(Mapping, FILE_MAP_READ, 0, 0, sizeof(MenuState))))
    {
        if (Shared->Version == MenuStateVersion)
        {
            MemoryBarrier();
            memcpy(&Result, Shared, sizeof(Result));
            MemoryBarrier();
            Valid = Shared->Version == MenuStateVersion && Result.ItemCount <= MaxMenuItems && Result.MonitorCount <= MaxMonitors;
            for (MenuEntry& Item : Result.Items)
            {
                Item.Glyph[ARRAYSIZE(Item.Glyph) - 1] = 0;
                Item.Text[ARRAYSIZE(Item.Text) - 1] = 0;
            }
        }
        UnmapViewOfFile(Shared);
    }
    CloseHandle(Mapping);
    return Valid;
}
