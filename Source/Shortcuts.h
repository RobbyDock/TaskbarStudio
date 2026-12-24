#pragma once
#include <windows.h>
#include <string>
#include <vector>

// A menu item or taskbar button made by the user. Each step is an app, file, folder, web address, command or "wait 2".
struct Shortcut
{
    int Id = 0;
    std::wstring Name;
    std::vector<std::wstring> Steps;
    // A picture or program with the icon that the user chose. Empty for the usual icon.
    std::wstring Icon;
    // Where a shortcut shows. Folders do not use these.
    bool InMenu = true;
    bool OnTaskbar = false;

    bool operator==(const Shortcut&) const = default;
};

struct InstalledApp
{
    std::wstring Name;
    std::wstring Step;
};

// Describes a step for the user.
struct StepInfo
{
    const wchar_t* Glyph;
    // The name of the thing that opens. Empty for a wait step.
    std::wstring Name;
    std::wstring Text;
};

struct ShellCommand
{
    std::wstring File;
    std::wstring Arguments;
};

// Keeps the shortcuts of the user in a Unicode INI file. A taskbar folder is stored the same way, with one step for each item.
class ShortcutStore
{
public:
    static constexpr int HighestId = 999;
    static constexpr size_t MaxShortcuts = 12;
    static constexpr size_t MaxSteps = 20;

    // KeepEmpty also stores items without steps, such as a new folder.
    // SectionPrefix lets a file hold more than one list.
    void Open(const std::wstring& FilePath, bool KeepEmpty = false, const std::wstring& SectionPrefix = L"") { Path = FilePath; Empty = KeepEmpty; Prefix = SectionPrefix; }
    std::vector<Shortcut> Read() const;

    // An ID of 0 adds a new shortcut. Returns the ID, or 0 when nothing was saved.
    int Save(const Shortcut& Item) const;
    void Remove(int Id) const;

private:
    std::wstring Path;
    std::wstring Prefix;
    bool Empty = false;
};

// Separates a program from its arguments. An existing path with spaces needs no quotes.
ShellCommand SplitCommand(const std::wstring& Step);

// Returns the seconds of a wait step, or -1 for any other step.
int ReadWaitSeconds(const std::wstring& Step);

StepInfo DescribeStep(const std::wstring& Step);

// Adds the protocol to an address when it is missing. Returns an empty text when it is not an address.
std::wstring CompleteWebAddress(const std::wstring& Text);

// Lists the apps of the Start menu by name.
std::vector<InstalledApp> ReadInstalledApps();

// Runs the steps in order without blocking the caller.
void RunSteps(const std::vector<std::wstring>& Steps);
