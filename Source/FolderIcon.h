#pragma once
#include <windows.h>
#include <functional>
#include <string>
#include <vector>

// The size of the item icons that a folder icon is made of. An empty icon shows as a dot.
constexpr int ItemIconSize = 48;
constexpr size_t MaxFolderIcons = 4;
using ItemIcons = std::vector<std::vector<DWORD>>;

struct FolderIconStyle
{
    COLORREF Plate;
    double Opacity;
    COLORREF Dot;
};

// Draws the first items on a rounded plate. The pixels are premultiplied BGRA.
std::vector<DWORD> DrawFolderIcon(const ItemIcons& Icons, int Size, const FolderIconStyle& Style);

// Draws a folder that reads well on light and dark taskbars.
std::vector<DWORD> DrawPinnedFolder(const ItemIcons& Icons, int Size, COLORREF Dot);

// Draws an icon in the given size.
using IconPainter = std::function<std::vector<DWORD>(int Size)>;

// Saves an icon in the sizes that the taskbar uses.
bool SaveIcon(const std::wstring& Path, const IconPainter& Paint);

// Draws a symbol of Windows on a rounded plate, for things without an icon.
std::vector<DWORD> DrawSymbolIcon(const wchar_t* Glyph, int Size, COLORREF Plate);

// Gives a picture that fills its whole square the round corners of an app icon.
void RoundCorners(std::vector<DWORD>& Pixels, int Size);

// Windows returns icons in different forms. This makes their pixels premultiplied.
void PrepareIcon(std::vector<DWORD>& Pixels);

// Puts a color with the given opacity over a premultiplied pixel.
void Blend(DWORD& Pixel, COLORREF Color, double Opacity);
