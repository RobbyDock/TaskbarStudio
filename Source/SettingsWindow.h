#pragma once
#include "Shortcuts.h"
#include <functional>
#include <string>
#include <vector>

struct DisplayModel
{
    std::wstring DeviceId;
    std::wstring Number;
    RECT Bounds;
    DWORD Edge;
    bool Primary;

    bool operator==(const DisplayModel& Other) const
    {
        return DeviceId == Other.DeviceId && Number == Other.Number && EqualRect(&Bounds, &Other.Bounds) && Edge == Other.Edge && Primary == Other.Primary;
    }
};

struct ChoiceModel
{
    std::wstring Name;
    int Value;
};

// The value of a setting on one display.
struct DisplayValue
{
    int Value;
    bool Enabled = true;
};

// One settings card. Add rows to the model to extend the window.
struct RowModel
{
    static constexpr int Mixed = -1;

    int Id;
    std::wstring Group;
    const wchar_t* Icon;
    std::wstring Title;
    std::wstring Description;
    // A row without choices is an on/off switch.
    std::vector<ChoiceModel> Choices;
    int Value;
    bool Enabled = true;
    // One value for each display. Empty when the setting has one value for all displays.
    std::vector<DisplayValue> Displays;
    // A title above the first row of a section, with a hint.
    std::wstring Section;
    std::wstring SectionHint;
    // The ID of the setting that this one is an option of.
    int Parent = 0;
    // Only opens and closes its options.
    bool Header = false;
    // Shows a slider instead of a switch when the highest value is not 0.
    int Lowest = 0;
    int Highest = 0;
    // The value is a color. Shows samples and a color picker.
    bool Swatches = false;
    // Shows a button with this text instead of a value.
    std::wstring Button;
};

struct SettingsModel
{
    // The tabs, in order.
    std::vector<std::wstring> Groups;
    std::vector<DisplayModel> Displays;
    std::vector<RowModel> Rows;
    std::wstring Status;
    // The colors that the user picked last.
    std::vector<COLORREF> RecentColors;
    // The tab that also shows the editor for these shortcuts.
    std::wstring ShortcutGroup;
    std::vector<Shortcut> Shortcuts;
    // The tab that also lists the taskbar folders.
    std::wstring FolderGroup;
    std::vector<Shortcut> Folders;
};

// An empty display ID means all displays.
struct SettingsHandler
{
    std::function<SettingsModel()> Read;
    std::function<void(const std::wstring& DeviceId, DWORD Edge)> SetEdge;
    std::function<void(int Id, const std::wstring& DeviceId, int Value)> SetValue;
    // Adds a color to the recent ones.
    std::function<void(COLORREF Color)> KeepColor;
    // Returns false when there are too many shortcuts. An ID of 0 adds a new one.
    std::function<bool(const Shortcut& Item)> SaveShortcut;
    std::function<void(int Id)> RemoveShortcut;
    // Works like SaveShortcut, for a taskbar folder.
    std::function<bool(const Shortcut& Item)> SaveFolder;
    std::function<void(int Id)> RemoveFolder;
    // The user pressed the button of a row.
    std::function<void(int Id, HWND Owner)> Press;
};

struct DialogChoice
{
    std::wstring Name;
    std::wstring Description;
    bool On = true;
};

// Opens the window, or brings it to the front when it is already open. An empty page keeps the current one.
// NewShortcut also opens the editor.
void ShowSettingsWindow(HINSTANCE Instance, HICON Icon, const SettingsHandler& Handler, const std::wstring& Page = {}, bool NewShortcut = false);

// Asks a question in the open window. Accept gets the state of each choice.
void ShowChoices(const std::wstring& Title, const std::wstring& Text, const std::vector<DialogChoice>& Choices, const std::wstring& AcceptName, std::function<void(const std::vector<bool>&)> Accept);

// Shows icons that arrived after the page was made.
void RefreshSettingsIcons();

// Reads the model again after something changed outside the window.
void RefreshSettingsWindow();

// Handles keyboard input for the controls. Returns true when the message was used.
bool TranslateSettingsMessage(MSG& Message);
