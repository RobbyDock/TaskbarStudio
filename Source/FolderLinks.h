#pragma once
#include "FolderIcon.h"
#include "Shortcuts.h"
#include <map>
#include <set>

// Folders and shortcuts on the taskbar are buttons. The IDs of shortcuts start after this number.
constexpr int ShortcutButton = 1000;

// Everything that a button needs besides its name. Icons tells when the look has changed.
struct ButtonLook
{
    ItemIcons Icons;
    IconPainter Paint;
};

// Every button has a shortcut file. The user can drag it between the taskbar icons, and Windows then pins it there.
constexpr wchar_t FolderArgument[] = L"--folder ";
constexpr wchar_t ShortcutArgument[] = L"--shortcut ";

// The name that Windows gives a button on the taskbar.
std::wstring GetFolderAppId(int Id);

// Gets the button ID from the arguments of the app, or 0.
int ReadFolderArgument(const std::wstring& Arguments);

// Gets the button ID from a shortcut file, or 0 when it is another shortcut.
int ReadFolderLink(const std::wstring& Path);

// The folder of Windows with the pinned shortcuts.
std::wstring GetPinnedPath();

class FolderLinks
{
public:
    void Open(const std::wstring& App, const std::wstring& DataFolder);

    // Writes the shortcut file and icon of each button. Looks has the same order.
    void Update(const std::vector<Shortcut>& Buttons, const std::vector<ButtonLook>& Looks, COLORREF Dot);

    // Makes Explorer read the icons again after it starts. Clean also deletes the ones that nothing uses.
    void RefreshPins(bool Clean) const;

    // Gets the buttons that the user placed between the icons.
    const std::set<int>& GetPlaced() const { return Placed; }

    std::wstring GetLinkPath(const Shortcut& Folder) const;

    // Copies a dropped shortcut file, so that the item still works when the original is deleted.
    std::wstring KeepStep(const std::wstring& Step) const;

    // Copies a file into the data of the app. Returns the path of the copy, or of the original when that fails.
    std::wstring KeepFile(const std::wstring& Source) const;

private:
    std::wstring GetFolderPath(int Id) const;

    std::wstring AppPath;
    std::wstring Root;
    std::set<int> Placed;
    std::map<int, std::wstring> IconPaths;
    // The name and icon that each shortcut file has now.
    std::map<int, std::pair<std::wstring, std::wstring>> Written;
    // Pinned files of other apps, with their time of change. They need no second look.
    std::map<std::wstring, ULONGLONG> OtherPins;
};
