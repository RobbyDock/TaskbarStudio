#pragma once
#include "Shortcuts.h"
#include <functional>

constexpr wchar_t FolderWindowClass[] = L"TaskbarStudio.FolderWindow";

// Where a folder opens. Tile is its button on the taskbar.
struct FolderPlace
{
    HWND Taskbar;
    RECT Tile;
    RECT Monitor;
    DWORD Edge;
    int Dpi;
};

// What a folder shows first. Drag keeps the focus where it is while the user drags something over the folder.
enum class FolderStart { Items, Apps, Menu, Drag };

struct FolderHandlers
{
    std::function<void(const Shortcut& Folder)> Save;
    std::function<void(int Id)> Remove;
    std::function<std::wstring(const std::wstring& Step)> KeepStep;
    std::function<void()> OpenSettings;
};

// Opens a folder next to its button, or closes it when it is already open. The user can change the folder there.
// Placed means the user put the folder between the taskbar icons.
void ToggleFolder(HINSTANCE Instance, const Shortcut& Folder, const FolderPlace& Place, bool Placed, FolderStart Start, const FolderHandlers& Handlers);

// Loads what a folder needs, so that the first one opens as fast as the others.
void PrepareFolder(HINSTANCE Instance, const Shortcut& Folder, const FolderPlace& Place);

// Shows a change that was made outside the open folder.
void RefreshFolder(const Shortcut& Folder);

// Reads the icons again after a new one arrived.
void RefreshFolderIcons();

// Shows which apps of the open folder are running.
void RefreshFolderStates();

// Closes a folder that opened during a drag when nothing was dropped on it.
void EndFolderDrag();

// Whether the folder is open now.
bool IsFolderOpen(int Id);

// Handles keyboard input for the open folder. Returns true when the message was used.
bool TranslateFolderMessage(MSG& Message);
