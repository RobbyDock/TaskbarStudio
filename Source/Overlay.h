#pragma once
#include "FolderApps.h"
#include "FolderIcon.h"
#include "Light.h"
#include "Media.h"
#include <windows.h>
#include <string>
#include <vector>

enum EdgeLight { LightOff, LightActive, LightCpu, LightMemory, LightDay, LightCount };
enum StatusStrip { StripOff, StripLoad, StripNetwork, StripAll, StripCount };

struct OverlayStyle
{
    HMONITOR Monitor;
    int Light;
    int Tint;
    int Strip;
    bool Folders;
    LightStyle Look;
    COLORREF TintColor;
    bool Media;
    bool Tray;
    bool Shelf;
};

// A folder or shortcut at the end of the icons. The user can drag it between them. Only a shortcut has its own icon in Paint.
struct FolderTile
{
    int Id;
    std::wstring Name;
    ItemIcons Icons;
    std::wstring Link;
    IconPainter Paint;
};
enum class FolderClick { Open, Menu, New };
constexpr wchar_t FolderTileClass[] = L"TaskbarStudio.Folder";
constexpr wchar_t MediaTileClass[] = L"TaskbarStudio.Media";
constexpr wchar_t TrayTileClass[] = L"TaskbarStudio.Tray";
constexpr wchar_t ShelfTileClass[] = L"TaskbarStudio.Shelf";

// The parts of the media controls on a taskbar.
enum class MediaPart { Card, Toggle, Next };

// The parts of the tray on a taskbar. Scroll is the mouse wheel on any of them.
enum class TrayPart { HiddenIcons, QuickSettings, Scroll };

// Gets the arrow for the hidden icons in the area of a tray tile.
RECT GetTrayArrow(const RECT& Tile, bool Vertical, int Dpi);

struct ShelfIcon
{
    HWND Window;
    IconPainter Paint;
};

// The parked windows of one display. Slot shows where to drop a window, and Over means the mouse is on it.
struct ShelfTile
{
    HMONITOR Monitor;
    std::vector<ShelfIcon> Icons = {};
    bool Slot = false;
    bool Over = false;
};

// Whether apps of a folder are running. AppId is the ID of its pinned button, or empty for a tile.
struct FolderMark
{
    int Id;
    std::wstring AppId;
    AppState State;

    bool operator==(const FolderMark&) const = default;
};

// Draws the edge light, tint, status strip, media controls, tray, shelf and folders on the taskbars. Only the last four take clicks.
void SetOverlays(const std::vector<OverlayStyle>& Styles);

// Shows a timer that empties along the edge of every taskbar. Use 0 to stop it. Times are from GetTickCount64.
void SetOverlayTimer(ULONGLONG Start, ULONGLONG End);

// ClickMessage has the folder ID and the FolderClick in WPARAM and the tile window in LPARAM.
// StepsMessage has the folder ID in WPARAM and a new vector of dropped steps in LPARAM.
void SetFolderTiles(const std::vector<FolderTile>& Tiles, HWND Owner, UINT ClickMessage, UINT StepsMessage);

// Shows what plays now. Message has the MediaPart in WPARAM and the window of the controls in LPARAM.
void SetOverlayMedia(const MediaState& State, HWND Owner, UINT Message);

// Message has the TrayPart in the low word of WPARAM, the wheel steps in the high word and the window of the tray in LPARAM.
void SetOverlayTray(HWND Owner, UINT Message);

// Message has the parked window in WPARAM and the window of the shelf in LPARAM.
void SetOverlayShelf(const std::vector<ShelfTile>& Tiles, HWND Owner, UINT Message);

// Finds the parked window at a point.
bool FindShelfWindow(POINT Point, HWND& Window, RECT& Area);

// Finds the place that takes a dropped window. It is a little larger than the slot.
bool FindShelfSlot(HWND Taskbar, RECT& Area);

void SetFolderMarks(const std::vector<FolderMark>& Marks);

// Finds the button of a folder or shortcut at a point. Pinned ones are found only while one of their apps is running.
bool FindFolderAt(POINT Point, HWND Taskbar, int& Id, RECT& Area);

// Hides the marks while the user moves the buttons of a taskbar.
void HoldFolderMarks(bool Hold);

void StopOverlays();

// Writes a speed in a few characters.
std::wstring FormatRate(double BytesPerSecond);
