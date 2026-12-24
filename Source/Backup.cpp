#include "Backup.h"
#include <algorithm>
#include <cwctype>

namespace
{
constexpr wchar_t HeadSection[] = L"TaskbarStudio";
constexpr int Version = 1;
constexpr int MostDisplays = 16;
constexpr LONGLONG LargestFile = 1024 * 1024;
constexpr wchar_t ProfileName[] = L"%USERPROFILE%";
constexpr wchar_t FolderPrefix[] = L"Folder ";
constexpr wchar_t ShortcutPrefix[] = L"Shortcut ";
constexpr const wchar_t* OptionSections[] = { L"Options", L"Windows", L"Menu", L"Gestures", L"Focus" };

std::wstring GetProfile()
{
    wchar_t Path[MAX_PATH] = L"";
    GetEnvironmentVariableW(L"USERPROFILE", Path, MAX_PATH);
    return Path;
}

void ReplaceAll(std::wstring& Text, const std::wstring& Old, const std::wstring& New)
{
    if (Old.empty()) return;
    for (size_t At = 0; At < Text.size();)
    {
        const int Found = FindStringOrdinal(FIND_FROMSTART, Text.c_str() + At, static_cast<int>(Text.size() - At), Old.c_str(), static_cast<int>(Old.size()), TRUE);
        if (Found < 0) return;
        Text.replace(At + static_cast<size_t>(Found), Old.size(), New);
        At += static_cast<size_t>(Found) + New.size();
    }
}

// The profile folder contains the user's name, so the file gets a variable instead.
void ChangePaths(std::vector<Shortcut>& Items, const std::wstring& Old, const std::wstring& New)
{
    for (Shortcut& Item : Items)
    {
        ReplaceAll(Item.Icon, Old, New);
        for (std::wstring& Step : Item.Steps) ReplaceAll(Step, Old, New);
    }
}

// Loading a picture from another computer would send the user's name there.
bool IsOnLocalDrive(const std::wstring& Path)
{
    if (Path.size() < 4 || !iswalpha(Path[0]) || Path[1] != L':' || Path[2] != L'\\') return false;
    return GetDriveTypeW(Path.substr(0, 3).c_str()) == DRIVE_FIXED;
}

Backup::Values ReadValues(const std::wstring& Path, const std::wstring& Section)
{
    Backup::Values Values;
    std::vector<wchar_t> Text(32767);
    GetPrivateProfileSectionW(Section.c_str(), Text.data(), static_cast<DWORD>(Text.size()), Path.c_str());
    for (const wchar_t* Line = Text.data(); *Line; Line += wcslen(Line) + 1)
    {
        const std::wstring Entry = Line;
        const size_t Split = Entry.find(L'=');
        if (Split == std::wstring::npos || !Split) continue;
        const std::wstring Number = Entry.substr(Split + 1);
        if (Number.empty() || Number.size() > 9 || !std::all_of(Number.begin(), Number.end(), [](wchar_t Letter) { return Letter >= L'0' && Letter <= L'9'; })) continue;
        Values[Entry.substr(0, Split)] = _wtoi(Number.c_str());
    }
    return Values;
}

bool WriteValues(const std::wstring& Path, const std::wstring& Section, const Backup::Values& Values)
{
    return std::all_of(Values.begin(), Values.end(), [&](const auto& Item) { return WritePrivateProfileStringW(Section.c_str(), Item.first.c_str(), std::to_wstring(Item.second).c_str(), Path.c_str()) != FALSE; });
}

// The INI functions keep all characters only when the file starts as UTF-16.
bool CreateFileForText(const std::wstring& Path)
{
    HANDLE File = CreateFileW(Path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (File == INVALID_HANDLE_VALUE) return false;
    const wchar_t Mark = 0xFEFF;
    DWORD Written = 0;
    const bool Done = WriteFile(File, &Mark, sizeof(Mark), &Written, nullptr) && Written == sizeof(Mark);
    CloseHandle(File);
    return Done;
}

std::wstring GetDisplaySection(size_t Index) { return L"Display " + std::to_wstring(Index + 1); }

bool HasVariable(const std::wstring& Text)
{
    std::vector<wchar_t> Expanded(32767);
    const DWORD Size = ExpandEnvironmentStringsW(Text.c_str(), Expanded.data(), static_cast<DWORD>(Expanded.size()));
    return !Size || Size > Expanded.size() || Text != Expanded.data();
}

ShortcutStore OpenItems(const std::wstring& Path, const wchar_t* Prefix, bool KeepEmpty)
{
    ShortcutStore Store;
    Store.Open(Path, KeepEmpty, Prefix);
    return Store;
}
}

bool WriteBackup(const std::wstring& Path, const Backup& Setup)
{
    if (!CreateFileForText(Path) || !WriteValues(Path, HeadSection, { { L"Version", Version } })) return false;
    for (size_t Index = 0; Index < Setup.Displays.size() && Index < MostDisplays; Index++) if (!WriteValues(Path, GetDisplaySection(Index), Setup.Displays[Index])) return false;
    for (const auto& [Section, Values] : Setup.Sections) if (!WriteValues(Path, Section, Values)) return false;
    Backup Shared = Setup;
    const std::wstring Profile = GetProfile();
    ChangePaths(Shared.Folders, Profile, ProfileName);
    ChangePaths(Shared.Shortcuts, Profile, ProfileName);
    const ShortcutStore Folders = OpenItems(Path, FolderPrefix, true);
    const ShortcutStore Shortcuts = OpenItems(Path, ShortcutPrefix, false);
    return std::all_of(Shared.Folders.begin(), Shared.Folders.end(), [&](const Shortcut& Item) { return Folders.Save(Item) != 0; }) &&
        std::all_of(Shared.Shortcuts.begin(), Shared.Shortcuts.end(), [&](const Shortcut& Item) { return Shortcuts.Save(Item) != 0; });
}

bool ReadBackup(const std::wstring& Path, Backup& Setup)
{
    WIN32_FILE_ATTRIBUTE_DATA Data;
    if (!GetFileAttributesExW(Path.c_str(), GetFileExInfoStandard, &Data) || (static_cast<LONGLONG>(Data.nFileSizeHigh) << 32 | Data.nFileSizeLow) > LargestFile) return false;
    if (GetPrivateProfileIntW(HeadSection, L"Version", 0, Path.c_str()) != Version) return false;
    Setup = {};
    for (size_t Index = 0; Index < MostDisplays; Index++)
    {
        const Backup::Values Values = ReadValues(Path, GetDisplaySection(Index));
        if (Values.empty()) break;
        Setup.Displays.push_back(Values);
    }
    for (const wchar_t* Section : OptionSections) Setup.Sections[Section] = ReadValues(Path, Section);
    Setup.Folders = OpenItems(Path, FolderPrefix, true).Read();
    Setup.Shortcuts = OpenItems(Path, ShortcutPrefix, false).Read();
    const std::wstring Profile = GetProfile();
    ChangePaths(Setup.Folders, ProfileName, Profile);
    ChangePaths(Setup.Shortcuts, ProfileName, Profile);
    for (Shortcut& Item : Setup.Shortcuts) if (!IsOnLocalDrive(Item.Icon)) Item.Icon.clear();
    for (Shortcut& Item : Setup.Folders) Item.Icon.clear();
    return true;
}

bool RunsCommand(const std::wstring& Step)
{
    if (ReadWaitSeconds(Step) >= 0) return false;
    // Only the whole step can be in quotes. Anything after the target would be a command line.
    const bool Quoted = Step.size() > 2 && Step.front() == L'"' && Step.back() == L'"';
    const std::wstring Target = Quoted ? Step.substr(1, Step.size() - 2) : Step;
    if (Target.find(L'"') != std::wstring::npos || (!Quoted && Target.find_first_of(L" \t") != std::wstring::npos)) return true;
    const auto StartsWith = [&](const wchar_t* Start) { return _wcsnicmp(Target.c_str(), Start, wcslen(Start)) == 0; };
    if (StartsWith(L"shell:AppsFolder\\")) return false;
    // An address with a path or variable could send the user's name to a website.
    return !(StartsWith(L"https://") || StartsWith(L"http://")) || Target.find(L'\\') != std::wstring::npos || HasVariable(Target);
}

std::vector<std::wstring> ListCommands(const Backup& Setup)
{
    std::vector<std::wstring> Commands;
    for (const auto* Items : { &Setup.Folders, &Setup.Shortcuts })
    {
        for (const Shortcut& Item : *Items)
        {
            for (const std::wstring& Step : Item.Steps) if (RunsCommand(Step) && std::find(Commands.begin(), Commands.end(), Step) == Commands.end()) Commands.push_back(Step);
        }
    }
    return Commands;
}

void RemoveCommands(Backup& Setup)
{
    for (Shortcut& Folder : Setup.Folders) std::erase_if(Folder.Steps, RunsCommand);
    std::erase_if(Setup.Shortcuts, [](const Shortcut& Item) { return std::any_of(Item.Steps.begin(), Item.Steps.end(), RunsCommand); });
}
