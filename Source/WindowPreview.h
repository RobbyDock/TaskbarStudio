#pragma once
#include "FolderWindow.h"

// A window that a preview shows. Step gives it an icon.
struct PreviewItem
{
    HWND Window;
    std::wstring Title;
    std::wstring Step;

    bool operator==(const PreviewItem&) const = default;
};

// Lists the open windows of an item in the order of the taskbar.
std::vector<PreviewItem> FindPreviewItems(const std::wstring& Step);

// Shows live pictures of windows when the mouse rests on an area. The preview opens beside the tile of the place.
// Without windows it closes a preview that is still open.
void HoverPreview(HINSTANCE Instance, const FolderPlace& Place, const RECT& Hovered, const std::vector<PreviewItem>& Items);

// Shows the windows at once, as after a click on a button with more than one window.
void ShowPreview(HINSTANCE Instance, const FolderPlace& Place, const RECT& Hovered, const std::vector<PreviewItem>& Items);

// Whether a preview for this area is open or about to open.
bool HasPreview(const RECT& Hovered);

void ClosePreview();
