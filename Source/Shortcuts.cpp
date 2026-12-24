#include "Shortcuts.h"
#include "SettingsStore.h"
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <wrl/client.h>
#include <algorithm>
#include <cwctype>
#include <map>
#include <mutex>
#include <thread>

namespace
{
constexpr int LongestWait = 300;
constexpr wchar_t AppsFolder[] = L"shell:AppsFolder\\";
constexpr wchar_t ShellPrefix[] = L"shell:";

std::wstring Trim(const std::wstring& Text)
{
    const size_t First = Text.find_first_not_of(L" \t\r\n");
    if (First == std::wstring::npos) return L"";
    return Text.substr(First, Text.find_last_not_of(L" \t\r\n") - First + 1);
}

// The INI functions keep all characters only when the file starts as UTF-16.
void CreateUnicodeFile(const std::wstring& Path)
{
    HANDLE File = CreateFileW(Path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (File == INVALID_HANDLE_VALUE) return;
    const wchar_t Mark = 0xFEFF;
    DWORD Written;
    WriteFile(File, &Mark, sizeof(Mark), &Written, nullptr);
    CloseHandle(File);
}

std::wstring ExpandVariables(const std::wstring& Text)
{
    std::vector<wchar_t> Result(32768);
    const DWORD Length = ExpandEnvironmentStringsW(Text.c_str(), Result.data(), static_cast<DWORD>(Result.size()));
    return Length && Length <= Result.size() ? Result.data() : Text;
}

std::wstring ReadItemName(IShellItem* Item, SIGDN Kind)
{
    PWSTR Text = nullptr;
    std::wstring Result;
    if (SUCCEEDED(Item->GetDisplayName(Kind, &Text))) Result = Text;
    CoTaskMemFree(Text);
    return Result;
}

// Keeps the names, because Windows takes milliseconds to find each one.
std::wstring ReadAppName(const std::wstring& Path)
{
    struct KeptName
    {
        std::wstring Name;
        ULONGLONG Time;
    };
    constexpr ULONGLONG KeepTime = 60 * 60 * 1000;
    static std::mutex Lock;
    static std::map<std::wstring, KeptName> Kept;
    const ULONGLONG Now = GetTickCount64();
    {
        const std::lock_guard Guard(Lock);
        if (const auto Known = Kept.find(Path); Known != Kept.end() && Now - Known->second.Time < KeepTime) return Known->second.Name;
    }
    Microsoft::WRL::ComPtr<IShellItem> Item;
    if (FAILED(SHCreateItemFromParsingName(Path.c_str(), nullptr, IID_PPV_ARGS(&Item)))) return L"";
    const std::wstring Name = ReadItemName(Item.Get(), SIGDN_NORMALDISPLAY);
    if (Name.empty()) return Name;
    const std::lock_guard Guard(Lock);
    Kept[Path] = { Name, Now };
    return Name;
}

bool Exists(const std::wstring& Path) { return GetFileAttributesW(Path.c_str()) != INVALID_FILE_ATTRIBUTES; }
}

std::vector<Shortcut> ShortcutStore::Read() const
{
    std::vector<Shortcut> Items;
    std::vector<wchar_t> Names(32767);
    GetPrivateProfileSectionNamesW(Names.data(), static_cast<DWORD>(Names.size()), Path.c_str());
    for (const wchar_t* Name = Names.data(); *Name && Items.size() < MaxShortcuts; Name += wcslen(Name) + 1)
    {
        Shortcut Item;
        if (_wcsnicmp(Name, Prefix.c_str(), Prefix.size()) != 0) continue;
        Item.Id = _wtoi(Name + Prefix.size());
        if (Item.Id < 1 || Item.Id > HighestId) continue;
        const IniSection Values = ReadIniSection(Path, Name);
        const auto ReadText = [&](const std::wstring& Key)
        {
            const auto Value = Values.find(Key);
            return Value == Values.end() ? std::wstring() : Value->second;
        };
        Item.Name = ReadText(L"Name");
        for (int Index = 1; Index <= static_cast<int>(MaxSteps); Index++)
        {
            const std::wstring Step = ReadText(L"Step" + std::to_wstring(Index));
            if (Step.empty()) break;
            Item.Steps.push_back(Step);
        }
        Item.Icon = ReadText(L"Icon");
        Item.InMenu = ReadText(L"Menu") != L"0";
        Item.OnTaskbar = ReadText(L"Taskbar") == L"1";
        if (!Item.Name.empty() && (Empty || !Item.Steps.empty())) Items.push_back(Item);
    }
    return Items;
}

int ShortcutStore::Save(const Shortcut& Item) const
{
    Shortcut Clean = { Item.Id, Trim(Item.Name), {}, Item.Icon, Item.InMenu, Item.OnTaskbar };
    for (const std::wstring& Step : Item.Steps)
    {
        const std::wstring Text = Trim(Step);
        if (!Text.empty() && Clean.Steps.size() < MaxSteps) Clean.Steps.push_back(Text);
    }
    if (Clean.Name.empty() || (!Empty && Clean.Steps.empty())) return 0;

    const std::vector<Shortcut> Items = Read();
    if (!Clean.Id)
    {
        if (Items.size() >= MaxShortcuts) return 0;
        for (const Shortcut& Other : Items) Clean.Id = std::max(Clean.Id, Other.Id);
        if (++Clean.Id > HighestId) return 0;
    }
    CreateUnicodeFile(Path);
    const std::wstring Section = Prefix + std::to_wstring(Clean.Id);
    // One pair of quotes protects the spaces of a value. A single write keeps the file complete at any time.
    std::wstring Lines;
    const auto Add = [&](const std::wstring& Key, const std::wstring& Value) { Lines += Key + L"=\"" + Value + L"\"" + L'\0'; };
    Add(L"Name", Clean.Name);
    if (!Clean.Icon.empty()) Add(L"Icon", Clean.Icon);
    if (!Clean.InMenu) Add(L"Menu", L"0");
    if (Clean.OnTaskbar) Add(L"Taskbar", L"1");
    for (size_t Index = 0; Index < Clean.Steps.size(); Index++) Add(L"Step" + std::to_wstring(Index + 1), Clean.Steps[Index]);
    WritePrivateProfileSectionW(Section.c_str(), Lines.c_str(), Path.c_str());
    return Clean.Id;
}

void ShortcutStore::Remove(int Id) const
{
    WritePrivateProfileStringW((Prefix + std::to_wstring(Id)).c_str(), nullptr, nullptr, Path.c_str());
}

ShellCommand SplitCommand(const std::wstring& Step)
{
    const std::wstring Text = Trim(ExpandVariables(Step));
    if (Text.empty()) return {};
    if (Text[0] == L'"')
    {
        const size_t End = Text.find(L'"', 1);
        if (End == std::wstring::npos) return { Text.substr(1), L"" };
        return { Text.substr(1, End - 1), Trim(Text.substr(End + 1)) };
    }
    if (Exists(Text)) return { Text, L"" };

    // The program name ends at the first space that gives an existing file.
    for (size_t Space = Text.find(L' '); Space != std::wstring::npos; Space = Text.find(L' ', Space + 1))
    {
        if (Exists(Text.substr(0, Space))) return { Text.substr(0, Space), Trim(Text.substr(Space)) };
    }
    const size_t Space = Text.find(L' ');
    if (Space == std::wstring::npos) return { Text, L"" };
    return { Text.substr(0, Space), Trim(Text.substr(Space)) };
}

int ReadWaitSeconds(const std::wstring& Step)
{
    const std::wstring Text = Trim(Step);
    if (Text.size() < 6 || _wcsnicmp(Text.c_str(), L"wait ", 5) != 0) return -1;
    const std::wstring Number = Trim(Text.substr(5));
    if (Number.empty() || Number.size() > 4 || !std::all_of(Number.begin(), Number.end(), iswdigit)) return -1;
    return std::min(_wtoi(Number.c_str()), LongestWait);
}

StepInfo DescribeStep(const std::wstring& Step)
{
    const int Seconds = ReadWaitSeconds(Step);
    if (Seconds >= 0) return { L"\uE916", L"", L"Wait " + std::to_wstring(Seconds) + (Seconds == 1 ? L" second" : L" seconds") };

    const ShellCommand Command = SplitCommand(Step);
    if (_wcsnicmp(Command.File.c_str(), ShellPrefix, wcslen(ShellPrefix)) == 0)
    {
        std::wstring Name = ReadAppName(Command.File);
        if (Name.empty()) Name = L"an app that is no longer installed";
        return { L"\uECAA", Name, L"Open " + Name };
    }
    if (const size_t Protocol = Command.File.find(L"://"); Protocol != std::wstring::npos)
    {
        std::wstring Address = Command.File.substr(Protocol + 3);
        if (!Address.empty() && Address.back() == L'/') Address.pop_back();
        return { L"\uE774", Address.substr(0, Address.find(L'/')), L"Open " + Address };
    }
    const size_t Last = Command.File.find_last_not_of(L'\\');
    const std::wstring Path = Command.File.substr(0, Last == std::wstring::npos ? 0 : Last + 1);
    std::wstring Name = Path.substr(Path.find_last_of(L'\\') + 1);
    const DWORD Attributes = GetFileAttributesW(Command.File.c_str());
    if (Attributes != INVALID_FILE_ATTRIBUTES && (Attributes & FILE_ATTRIBUTE_DIRECTORY)) return { L"\uE8B7", Name, L"Open the folder " + Name };
    for (const wchar_t* Extension : { L".exe", L".lnk", L".url" })
    {
        if (Name.size() > 4 && _wcsicmp(Name.c_str() + Name.size() - 4, Extension) == 0) Name.resize(Name.size() - 4);
    }
    if (!Command.Arguments.empty()) return { L"\uE756", Name, L"Run " + Name + L" " + Command.Arguments };
    return { L"\uE8A5", Name, L"Open " + Name };
}

std::wstring CompleteWebAddress(const std::wstring& Text)
{
    const std::wstring Address = Trim(Text);
    if (Address.empty() || Address.find_first_of(L" \t\"") != std::wstring::npos) return L"";
    if (Address.find(L"://") != std::wstring::npos) return Address;
    if (Address.rfind(L"localhost", 0) == 0) return L"http://" + Address;
    return Address.find(L'.') == std::wstring::npos ? L"" : L"https://" + Address;
}

std::vector<InstalledApp> ReadInstalledApps()
{
    using Microsoft::WRL::ComPtr;
    std::vector<InstalledApp> Apps;
    ComPtr<IShellItem> Folder;
    ComPtr<IEnumShellItems> Items;
    if (FAILED(SHGetKnownFolderItem(FOLDERID_AppsFolder, KF_FLAG_DEFAULT, nullptr, IID_PPV_ARGS(&Folder))) || FAILED(Folder->BindToHandler(nullptr, BHID_EnumItems, IID_PPV_ARGS(&Items)))) return Apps;
    for (ComPtr<IShellItem> Item; Items->Next(1, &Item, nullptr) == S_OK; Item.Reset())
    {
        const std::wstring Name = ReadItemName(Item.Get(), SIGDN_NORMALDISPLAY);
        const std::wstring Id = ReadItemName(Item.Get(), SIGDN_PARENTRELATIVEPARSING);
        // The folder also lists web pages and manuals of some programs.
        if (!Name.empty() && !Id.empty() && Id.find(L"://") == std::wstring::npos) Apps.push_back({ Name, L"\"" + std::wstring(AppsFolder) + Id + L"\"" });
    }
    std::sort(Apps.begin(), Apps.end(), [](const InstalledApp& First, const InstalledApp& Second)
    {
        return CompareStringOrdinal(First.Name.c_str(), -1, Second.Name.c_str(), -1, TRUE) == CSTR_LESS_THAN;
    });
    return Apps;
}

void RunSteps(const std::vector<std::wstring>& Steps)
{
    std::thread([Steps]
    {
        if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE))) return;
        for (const std::wstring& Step : Steps)
        {
            const int Seconds = ReadWaitSeconds(Step);
            if (Seconds >= 0)
            {
                Sleep(static_cast<DWORD>(Seconds) * 1000);
                continue;
            }
            const ShellCommand Command = SplitCommand(Step);
            const size_t Slash = Command.File.find_last_of(L'\\');
            const std::wstring Folder = Slash == std::wstring::npos ? L"" : Command.File.substr(0, Slash);
            SHELLEXECUTEINFOW Info = { sizeof(Info) };
            Info.fMask = SEE_MASK_NOASYNC;
            Info.lpFile = Command.File.c_str();
            Info.lpParameters = Command.Arguments.empty() ? nullptr : Command.Arguments.c_str();
            Info.lpDirectory = Exists(Folder) ? Folder.c_str() : nullptr;
            Info.nShow = SW_SHOWNORMAL;
            // Windows shows a message when a step fails. The next steps would then be wrong.
            if (!ShellExecuteExW(&Info)) break;
        }
        CoUninitialize();
    }).detach();
}
