#include "FolderLinks.h"
#include <propkey.h>
#include <propvarutil.h>
#include <shlobj.h>
#include <wrl/client.h>
#include <algorithm>

using Microsoft::WRL::ComPtr;

namespace
{
std::vector<std::wstring> FindFiles(const std::wstring& Folder, const wchar_t* Pattern)
{
    std::vector<std::wstring> Files;
    WIN32_FIND_DATAW Data;
    HANDLE Find = FindFirstFileW((Folder + L"\\" + Pattern).c_str(), &Data);
    if (Find == INVALID_HANDLE_VALUE) return Files;
    do { if (!(Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) Files.push_back(Folder + L"\\" + Data.cFileName); } while (FindNextFileW(Find, &Data));
    FindClose(Find);
    return Files;
}

std::vector<int> FindIds(const std::wstring& Folder)
{
    std::vector<int> Ids;
    WIN32_FIND_DATAW Data;
    HANDLE Find = FindFirstFileW((Folder + L"\\*").c_str(), &Data);
    if (Find == INVALID_HANDLE_VALUE) return Ids;
    do
    {
        const int Id = _wtoi(Data.cFileName);
        if ((Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && Id >= 1 && Id <= ShortcutButton + ShortcutStore::HighestId && std::to_wstring(Id) == Data.cFileName) Ids.push_back(Id);
    } while (FindNextFileW(Find, &Data));
    FindClose(Find);
    return Ids;
}

bool Exists(const std::wstring& Path) { return GetFileAttributesW(Path.c_str()) != INVALID_FILE_ATTRIBUTES; }

ULONGLONG ReadChangeTime(const std::wstring& Path)
{
    WIN32_FILE_ATTRIBUTE_DATA Data = {};
    GetFileAttributesExW(Path.c_str(), GetFileExInfoStandard, &Data);
    return (static_cast<ULONGLONG>(Data.ftLastWriteTime.dwHighDateTime) << 32) | Data.ftLastWriteTime.dwLowDateTime;
}

ComPtr<IShellLinkW> LoadLink(const std::wstring& Path, DWORD Mode)
{
    ComPtr<IShellLinkW> Link;
    ComPtr<IPersistFile> File;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&Link))) || FAILED(Link.As(&File)) || FAILED(File->Load(Path.c_str(), Mode))) return nullptr;
    return Link;
}

bool SaveLink(IShellLinkW* Link, const std::wstring& Path)
{
    ComPtr<IPersistFile> File;
    return SUCCEEDED(Link->QueryInterface(IID_PPV_ARGS(&File))) && SUCCEEDED(File->Save(Path.c_str(), TRUE));
}

int ReadFolderId(IShellLinkW* Link)
{
    wchar_t Target[MAX_PATH] = L"";
    wchar_t Arguments[MAX_PATH] = L"";
    if (!Link || FAILED(Link->GetPath(Target, MAX_PATH, nullptr, SLGP_RAWPATH)) || FAILED(Link->GetArguments(Arguments, MAX_PATH))) return 0;
    const wchar_t* Name = wcsrchr(Target, L'\\');
    return Name && _wcsicmp(Name, L"\\TaskbarStudio.exe") == 0 ? ReadFolderArgument(Arguments) : 0;
}

// Two folders with the same look share the same name, so a changed look always gets a new file.
std::wstring NameIcon(const ItemIcons& Icons, COLORREF Dot)
{
    ULONGLONG Hash = 14695981039346656037ull;
    const auto Add = [&](DWORD Value) { Hash = (Hash ^ Value) * 1099511628211ull; };
    // Raise this after changing the sizes or layout, so older icon files are replaced.
    constexpr DWORD Version = 2;
    Add(Version);
    for (const auto& Icon : Icons)
    {
        Add(static_cast<DWORD>(Icon.size()));
        if (Icon.empty()) Add(Dot);
        for (const DWORD Pixel : Icon) Add(Pixel);
    }
    wchar_t Text[24];
    swprintf_s(Text, L"%016llx.ico", Hash);
    return Text;
}

std::wstring MakeFileName(std::wstring Name)
{
    for (wchar_t& Letter : Name) if (Letter < 32 || wcschr(L"\\/:*?\"<>|", Letter)) Letter = L' ';
    while (!Name.empty() && (Name.back() == L'.' || Name.back() == L' ')) Name.pop_back();
    return Name.empty() ? L"Folder" : Name;
}

bool WriteFolderLink(const std::wstring& Path, const std::wstring& App, const Shortcut& Folder, const std::wstring& Icon)
{
    ComPtr<IShellLinkW> Link;
    ComPtr<IPropertyStore> Store;
    PROPVARIANT Id;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&Link))) || FAILED(Link.As(&Store)) || FAILED(InitPropVariantFromString(GetFolderAppId(Folder.Id).c_str(), &Id))) return false;
    Link->SetPath(App.c_str());
    Link->SetArguments((Folder.Id > ShortcutButton ? ShortcutArgument + std::to_wstring(Folder.Id - ShortcutButton) : FolderArgument + std::to_wstring(Folder.Id)).c_str());
    Link->SetIconLocation(Icon.c_str(), 0);
    Link->SetDescription(Folder.Name.c_str());
    Store->SetValue(PKEY_AppUserModel_ID, Id);
    Store->Commit();
    PropVariantClear(&Id);
    return SaveLink(Link.Get(), Path);
}
}

std::wstring GetFolderAppId(int Id) { return Id > ShortcutButton ? L"TaskbarStudio.Shortcut." + std::to_wstring(Id - ShortcutButton) : L"TaskbarStudio.Folder." + std::to_wstring(Id); }

int ReadFolderArgument(const std::wstring& Arguments)
{
    for (const auto& [Argument, First] : { std::pair(FolderArgument, 0), std::pair(ShortcutArgument, ShortcutButton) })
    {
        const size_t Start = Arguments.find(Argument);
        if (Start == std::wstring::npos) continue;
        const int Id = _wtoi(Arguments.c_str() + Start + wcslen(Argument));
        return Id >= 1 && Id <= ShortcutStore::HighestId ? First + Id : 0;
    }
    return 0;
}

int ReadFolderLink(const std::wstring& Path)
{
    if (Path.size() < 4 || _wcsicmp(Path.c_str() + Path.size() - 4, L".lnk") != 0) return 0;
    return ReadFolderId(LoadLink(Path, STGM_READ).Get());
}

std::wstring GetPinnedPath()
{
    PWSTR Path = nullptr;
    std::wstring Result;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_UserPinned, 0, nullptr, &Path))) Result = std::wstring(Path) + L"\\TaskBar";
    CoTaskMemFree(Path);
    return Result;
}

void FolderLinks::Open(const std::wstring& App, const std::wstring& DataFolder)
{
    AppPath = App;
    Root = DataFolder + L"\\Folders";
}

std::wstring FolderLinks::GetFolderPath(int Id) const { return Root + L"\\" + std::to_wstring(Id); }

std::wstring FolderLinks::GetLinkPath(const Shortcut& Folder) const { return GetFolderPath(Folder.Id) + L"\\" + MakeFileName(Folder.Name) + L".lnk"; }

void FolderLinks::Update(const std::vector<Shortcut>& Folders, const std::vector<ButtonLook>& Looks, COLORREF Dot)
{
    CreateDirectoryW(Root.c_str(), nullptr);
    IconPaths.clear();
    for (size_t Index = 0; Index < Folders.size(); Index++)
    {
        const Shortcut& Folder = Folders[Index];
        const std::wstring Path = GetFolderPath(Folder.Id);
        const std::wstring Icon = Path + L"\\" + NameIcon(Looks[Index].Icons, Dot);
        const std::wstring Link = GetLinkPath(Folder);
        IconPaths[Folder.Id] = Icon;
        const std::pair Current(Folder.Name, Icon);
        const auto Known = Written.find(Folder.Id);
        if (Known != Written.end() && Known->second == Current && Exists(Icon) && Exists(Link)) continue;
        CreateDirectoryW(Path.c_str(), nullptr);
        if (GetFileAttributesW(Icon.c_str()) == INVALID_FILE_ATTRIBUTES) SaveIcon(Icon, Looks[Index].Paint);
        for (const std::wstring& Old : FindFiles(Path, L"*.lnk")) if (_wcsicmp(Old.c_str(), Link.c_str()) != 0) DeleteFileW(Old.c_str());
        if (WriteFolderLink(Link, AppPath, Folder, Icon)) Written[Folder.Id] = Current;
    }

    // Gives the pinned copies the new icon.
    Placed.clear();
    for (const std::wstring& Path : FindFiles(GetPinnedPath(), L"*.lnk"))
    {
        const ULONGLONG Time = ReadChangeTime(Path);
        if (const auto Known = OtherPins.find(Path); Known != OtherPins.end() && Known->second == Time) continue;
        const auto Link = LoadLink(Path, STGM_READWRITE);
        const int Id = ReadFolderId(Link.Get());
        if (!Id)
        {
            if (Link) OtherPins[Path] = Time;
            continue;
        }
        OtherPins.erase(Path);
        Placed.insert(Id);
        const auto Icon = IconPaths.find(Id);
        wchar_t Current[MAX_PATH] = L"";
        int Number = 0;
        if (Icon == IconPaths.end() || (SUCCEEDED(Link->GetIconLocation(Current, MAX_PATH, &Number)) && _wcsicmp(Current, Icon->second.c_str()) == 0)) continue;
        Link->SetIconLocation(Icon->second.c_str(), 0);
        if (SaveLink(Link.Get(), Path)) SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_PATHW | SHCNF_FLUSHNOWAIT, Path.c_str(), nullptr);
    }

    // Deletes leftovers of buttons that no longer exist. Pinned ones still need their icon.
    for (const int Id : FindIds(Root))
    {
        const std::wstring Path = GetFolderPath(Id);
        if (IconPaths.count(Id) || Placed.count(Id)) continue;
        Written.erase(Id);
        for (const wchar_t* Filter : { L"*.lnk", L"*.ico" }) for (const std::wstring& File : FindFiles(Path, Filter)) DeleteFileW(File.c_str());
        RemoveDirectoryW(Path.c_str());
    }
}

void FolderLinks::RefreshPins(bool Clean) const
{
    for (const std::wstring& Path : FindFiles(GetPinnedPath(), L"*.lnk"))
    {
        const auto Icon = IconPaths.find(ReadFolderLink(Path));
        if (Icon == IconPaths.end()) continue;
        SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_PATHW | SHCNF_FLUSHNOWAIT, Path.c_str(), nullptr);
        if (!Clean) continue;
        for (const std::wstring& Old : FindFiles(GetFolderPath(Icon->first), L"*.ico")) if (_wcsicmp(Old.c_str(), Icon->second.c_str()) != 0) DeleteFileW(Old.c_str());
    }
}

std::wstring FolderLinks::KeepStep(const std::wstring& Step) const
{
    const std::wstring Source = SplitCommand(Step).File;
    const size_t Dot = Source.find_last_of(L'.');
    const size_t Slash = Source.find_last_of(L'\\');
    if (Dot == std::wstring::npos || Slash == std::wstring::npos || Dot < Slash) return Step;
    const std::wstring Extension = Source.substr(Dot);
    if (_wcsicmp(Extension.c_str(), L".lnk") != 0 && _wcsicmp(Extension.c_str(), L".url") != 0) return Step;
    return L"\"" + KeepFile(Source) + L"\"";
}

std::wstring FolderLinks::KeepFile(const std::wstring& Source) const
{
    const size_t Dot = Source.find_last_of(L'.');
    const size_t Slash = Source.find_last_of(L'\\');
    if (Dot == std::wstring::npos || Slash == std::wstring::npos || Dot < Slash) return Source;
    const std::wstring Extension = Source.substr(Dot);
    const std::wstring Items = Root + L"\\Items";
    const std::wstring Name = Source.substr(Slash + 1, Dot - Slash - 1);
    CreateDirectoryW(Root.c_str(), nullptr);
    CreateDirectoryW(Items.c_str(), nullptr);
    for (int Number = 1; Number < 100; Number++)
    {
        // A folder for each copy keeps the name without a number.
        const std::wstring Folder = Items + L"\\" + std::to_wstring(Number);
        CreateDirectoryW(Folder.c_str(), nullptr);
        const std::wstring Target = Folder + L"\\" + Name + Extension;
        if (CopyFileW(Source.c_str(), Target.c_str(), TRUE)) return Target;
        if (GetLastError() != ERROR_FILE_EXISTS) break;
    }
    return Source;
}
