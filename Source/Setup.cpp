// Installs Taskbar Studio for the current user and starts it with Windows.
// Run with /uninstall to remove it again. /quiet skips the messages.
#include "Version.h"
#include "AppId.h"
#include "LoaderId.h"
#include "StartRecord.h"
#include <windows.h>
#include <aclapi.h>
#include <restartmanager.h>
#include <shellapi.h>
#include <shlobj.h>
#include <propkey.h>
#include <shlwapi.h>
#include <string>
#include <vector>

namespace
{
constexpr wchar_t AppName[] = L"Taskbar Studio";
constexpr wchar_t AppWindowClass[] = L"TaskbarStudio.Window";
constexpr wchar_t RunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t UninstallKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Taskbar Studio";
constexpr wchar_t UninstallFile[] = L"Uninstall.exe";
constexpr wchar_t AppFile[] = L"TaskbarStudio.exe";
constexpr wchar_t HookFile[] = L"TaskbarStudioHook.dll";
constexpr wchar_t StartFile[] = L"TaskbarStudioStart.dll";
const wchar_t* const Files[] = { AppFile, HookFile, StartFile };
constexpr WORD FirstFileResource = 101;
constexpr WORD LoaderResource = 104;

std::wstring GetKnownFolder(REFKNOWNFOLDERID Id)
{
    PWSTR Folder = nullptr;
    std::wstring Result;
    if (SUCCEEDED(SHGetKnownFolderPath(Id, 0, nullptr, &Folder))) Result = Folder;
    CoTaskMemFree(Folder);
    return Result;
}

std::wstring GetOwnPath()
{
    wchar_t Path[MAX_PATH] = L"";
    GetModuleFileNameW(nullptr, Path, MAX_PATH);
    return Path;
}

std::wstring GetOwnFolder()
{
    const std::wstring Path = GetOwnPath();
    return Path.substr(0, Path.find_last_of(L'\\'));
}

std::wstring GetInstallFolder()
{
    const std::wstring Folder = GetKnownFolder(FOLDERID_LocalAppData);
    return Folder.empty() ? Folder : Folder + L"\\Programs\\Taskbar Studio";
}

std::wstring GetShortcutPath()
{
    const std::wstring Folder = GetKnownFolder(FOLDERID_Programs);
    return Folder.empty() ? Folder : Folder + L"\\Taskbar Studio.lnk";
}

std::wstring Source;
std::wstring Target;

// The app gives the taskbars back to Windows when it closes.
void CloseApp()
{
    HWND Window = FindWindowW(AppWindowClass, nullptr);
    if (!Window) return;
    DWORD Process = 0;
    GetWindowThreadProcessId(Window, &Process);
    HANDLE Handle = OpenProcess(SYNCHRONIZE, FALSE, Process);
    PostMessageW(Window, WM_CLOSE, 0, 0);
    if (Handle)
    {
        WaitForSingleObject(Handle, 10000);
        CloseHandle(Handle);
    }
}

// Starts Explorer if Windows did not bring it back. Without it there is no taskbar and no desktop.
void EnsureExplorer()
{
    constexpr int Attempts = 100;
    constexpr DWORD Pause = 100;
    for (int Attempt = 0; Attempt < Attempts; Attempt++)
    {
        if (FindWindowW(L"Shell_TrayWnd", nullptr)) return;
        Sleep(Pause);
    }
    ShellExecuteW(nullptr, nullptr, L"explorer.exe", nullptr, nullptr, SW_SHOWNORMAL);
}

// Start, the quick settings and the calendar keep the add-on loaded and do not close when asked. Windows starts them again by itself.
void EndPanelProcesses(DWORD Session)
{
    UINT Needed = 0;
    UINT Count = 0;
    DWORD Reasons = 0;
    if (RmGetList(Session, &Needed, &Count, nullptr, &Reasons) != ERROR_MORE_DATA) return;
    std::vector<RM_PROCESS_INFO> Users(Needed);
    Count = Needed;
    if (RmGetList(Session, &Needed, &Count, Users.data(), &Reasons) != ERROR_SUCCESS) return;
    Users.resize(Count);
    for (const RM_PROCESS_INFO& User : Users)
    {
        HANDLE Process = OpenProcess(PROCESS_TERMINATE | PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, User.Process.dwProcessId);
        if (!Process) continue;
        wchar_t Path[MAX_PATH] = L"";
        DWORD Length = MAX_PATH;
        QueryFullProcessImageNameW(Process, 0, Path, &Length);
        const wchar_t* Name = PathFindFileNameW(Path);
        for (const wchar_t* Panel : { L"StartMenuExperienceHost.exe", L"ShellHost.exe", L"ShellExperienceHost.exe" })
        {
            if (_wcsicmp(Name, Panel) == 0 && TerminateProcess(Process, 0)) WaitForSingleObject(Process, 2000);
        }
        CloseHandle(Process);
    }
}

// Explorer keeps the hook DLL loaded, so it restarts while the files change.
bool ChangeFilesInUse(const std::vector<std::wstring>& Paths, bool (*Change)())
{
    DWORD Session = 0;
    wchar_t Key[CCH_RM_SESSION_KEY + 1] = L"";
    if (RmStartSession(&Session, 0, Key) != ERROR_SUCCESS) return false;
    std::vector<LPCWSTR> Names;
    for (const std::wstring& Path : Paths) Names.push_back(Path.c_str());
    bool Done = false;
    const bool HadExplorer = FindWindowW(L"Shell_TrayWnd", nullptr) != nullptr;
    if (RmRegisterResources(Session, static_cast<UINT>(Names.size()), Names.data(), 0, nullptr, 0, nullptr) == ERROR_SUCCESS)
    {
        EndPanelProcesses(Session);
        // A shutdown that fails can still have closed some programs.
        if (RmShutdown(Session, RmForceShutdown, nullptr) == ERROR_SUCCESS) Done = Change();
        RmRestart(Session, 0, nullptr);
    }
    RmEndSession(Session);
    if (HadExplorer) EnsureExplorer();
    return Done;
}

// Explorer can come back and load the files again before they change.
bool KeepChangingFiles(const std::vector<std::wstring>& Paths, bool (*Change)())
{
    constexpr int Attempts = 3;
    for (int Attempt = 0; Attempt < Attempts; Attempt++) if (ChangeFilesInUse(Paths, Change)) return true;
    return false;
}

// Writes a file that travels inside the installer.
bool WriteResource(WORD Id, const std::wstring& Path)
{
    HRSRC Info = FindResourceW(nullptr, MAKEINTRESOURCEW(Id), RT_RCDATA);
    HGLOBAL Loaded = Info ? LoadResource(nullptr, Info) : nullptr;
    const void* Data = Loaded ? LockResource(Loaded) : nullptr;
    if (!Data) return false;
    HANDLE File = CreateFileW(Path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (File == INVALID_HANDLE_VALUE) return false;
    const DWORD Size = SizeofResource(nullptr, Info);
    DWORD Written = 0;
    const bool Done = WriteFile(File, Data, Size, &Written, nullptr) && Written == Size;
    CloseHandle(File);
    return Done;
}

// Lets apps that run in a sandbox read and run a file, like the files in Program Files. The calendar of Windows is such an app.
void ShareWithApps(const std::wstring& Path)
{
    BYTE Id[SECURITY_MAX_SID_SIZE];
    DWORD Size = sizeof(Id);
    PACL Old = nullptr;
    PACL New = nullptr;
    PSECURITY_DESCRIPTOR Descriptor = nullptr;
    if (!CreateWellKnownSid(WinBuiltinAnyPackageSid, nullptr, Id, &Size)) return;
    if (GetNamedSecurityInfoW(Path.c_str(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, &Old, nullptr, &Descriptor) != ERROR_SUCCESS) return;
    EXPLICIT_ACCESSW Access = { GENERIC_READ | GENERIC_EXECUTE, GRANT_ACCESS, NO_INHERITANCE };
    BuildTrusteeWithSidW(&Access.Trustee, Id);
    if (SetEntriesInAclW(1, &Access, Old, &New) == ERROR_SUCCESS) SetNamedSecurityInfoW(const_cast<PWSTR>(Path.c_str()), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, New, nullptr);
    LocalFree(New);
    LocalFree(Descriptor);
}

bool CopyFiles()
{
    for (WORD Index = 0; Index < ARRAYSIZE(Files); Index++)
    {
        if (!WriteResource(FirstFileResource + Index, Target + L"\\" + Files[Index])) return false;
    }
    ShareWithApps(Target + L"\\" + StartFile);
    return true;
}

// Other programs can have the add-on open and must not close, so the old file moves out of the way.
bool ClearLoader()
{
    const std::wstring Path = Target + L"\\" + LoaderFile;
    if (DeleteFileW(Path.c_str()) || GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND) return true;
    const std::wstring Name = L"TaskbarStudio" + std::to_wstring(GetTickCount64()) + L".old";
    wchar_t Folder[MAX_PATH + 1] = L"";
    return (GetTempPathW(ARRAYSIZE(Folder), Folder) && MoveFileExW(Path.c_str(), (Folder + Name).c_str(), 0)) || MoveFileExW(Path.c_str(), (Target + L"\\" + Name).c_str(), 0);
}

bool SetKey(const wchar_t* Key, const wchar_t* Name, const std::wstring& Value)
{
    return RegSetKeyValueW(HKEY_CURRENT_USER, Key, Name, REG_SZ, Value.c_str(), static_cast<DWORD>((Value.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
}

void RemoveLoader()
{
    RegDeleteTreeW(HKEY_CURRENT_USER, LoaderExtensionKey);
    RegDeleteTreeW(HKEY_CURRENT_USER, LoaderClassKey);
    // Removes the parent keys when nothing else uses them.
    for (const wchar_t* Key : { L"Software\\Classes\\Drive\\shellex\\FolderExtensions", L"Software\\Classes\\Drive\\shellex", L"Software\\Classes\\Drive" })
    {
        DWORD Keys = 1, Values = 1;
        HKEY Parent = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, Key, 0, KEY_READ, &Parent) != ERROR_SUCCESS) continue;
        RegQueryInfoKeyW(Parent, nullptr, nullptr, nullptr, &Keys, nullptr, nullptr, &Values, nullptr, nullptr, nullptr, nullptr);
        RegCloseKey(Parent);
        if (!Keys && !Values) RegDeleteKeyW(HKEY_CURRENT_USER, Key);
    }
    ClearLoader();
}

// Makes Explorer load the add-on when it starts. The app works without it, only later.
void AddLoader()
{
    const std::wstring Path = Target + L"\\" + LoaderFile;
    const std::wstring Server = std::wstring(LoaderClassKey) + L"\\InProcServer32";
    // All drive types.
    const DWORD Drives = 0xFF;
    if (ClearLoader() && WriteResource(LoaderResource, Path) && SetKey(LoaderClassKey, nullptr, AppName) && SetKey(Server.c_str(), nullptr, Path) &&
        SetKey(Server.c_str(), L"ThreadingModel", L"Apartment") && SetKey(LoaderExtensionKey, nullptr, AppName) &&
        RegSetKeyValueW(HKEY_CURRENT_USER, LoaderExtensionKey, L"DriveMask", REG_DWORD, &Drives, sizeof(Drives)) == ERROR_SUCCESS) return;
    RemoveLoader();
}

bool DeleteFiles()
{
    bool Done = true;
    for (const wchar_t* File : Files)
    {
        const std::wstring Path = Target + L"\\" + File;
        if (!DeleteFileW(Path.c_str()) && GetLastError() != ERROR_FILE_NOT_FOUND) Done = false;
    }
    return Done;
}

std::vector<std::wstring> GetTargetFiles()
{
    std::vector<std::wstring> Paths;
    for (const wchar_t* File : Files) Paths.push_back(Target + L"\\" + File);
    return Paths;
}

// Moves the settings of a portable copy to the per-user folder that an installed copy uses.
void KeepPortableSettings()
{
    const std::wstring Folder = GetKnownFolder(FOLDERID_LocalAppData);
    if (Folder.empty()) return;
    const std::wstring Data = Folder + L"\\Taskbar Studio";
    CreateDirectoryW(Data.c_str(), nullptr);
    for (const wchar_t* File : { L"Settings.ini", L"Offsets.ini" }) CopyFileW((Source + L"\\Data\\" + File).c_str(), (Data + L"\\" + File).c_str(), TRUE);
}

void CreateShortcut()
{
    IShellLinkW* Link = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&Link)))) return;
    Link->SetPath((Target + L"\\" + AppFile).c_str());
    Link->SetDescription(L"Gives each display its own taskbar.");
    // The window uses the same ID, so the taskbar shows both as one button.
    IPropertyStore* Store = nullptr;
    if (SUCCEEDED(Link->QueryInterface(IID_PPV_ARGS(&Store))))
    {
        PROPVARIANT Id = {};
        Id.vt = VT_LPWSTR;
        if (SUCCEEDED(SHStrDupW(AppUserModelId, &Id.pwszVal)))
        {
            Store->SetValue(PKEY_AppUserModel_ID, Id);
            Store->Commit();
            CoTaskMemFree(Id.pwszVal);
        }
        Store->Release();
    }
    IPersistFile* File = nullptr;
    if (SUCCEEDED(Link->QueryInterface(IID_PPV_ARGS(&File))))
    {
        File->Save(GetShortcutPath().c_str(), TRUE);
        File->Release();
    }
    Link->Release();
}

bool Run(std::wstring Command)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process = {};
    if (!CreateProcessW(nullptr, Command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &Startup, &Process)) return false;
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    return true;
}

void SetText(const wchar_t* Name, const std::wstring& Value)
{
    RegSetKeyValueW(HKEY_CURRENT_USER, UninstallKey, Name, REG_SZ, Value.c_str(), static_cast<DWORD>((Value.size() + 1) * sizeof(wchar_t)));
}

// Adds the app to the list of installed apps in Windows Settings.
void AddToInstalledApps()
{
    const std::wstring Uninstaller = Target + L"\\" + UninstallFile;
    if (_wcsicmp(GetOwnPath().c_str(), Uninstaller.c_str()) != 0) CopyFileW(GetOwnPath().c_str(), Uninstaller.c_str(), FALSE);
    SetText(L"DisplayName", AppName);
    SetText(L"DisplayVersion", L"" AppVersionText);
    SetText(L"Publisher", L"Taskbar Studio contributors");
    SetText(L"DisplayIcon", Target + L"\\" + AppFile);
    SetText(L"InstallLocation", Target);
    SetText(L"UninstallString", L"\"" + Uninstaller + L"\" /uninstall");
    SetText(L"QuietUninstallString", L"\"" + Uninstaller + L"\" /uninstall /quiet");
    ULONGLONG Size = 0;
    for (const wchar_t* File : { AppFile, HookFile, StartFile, LoaderFile, UninstallFile })
    {
        WIN32_FILE_ATTRIBUTE_DATA Data;
        if (GetFileAttributesExW((Target + L"\\" + File).c_str(), GetFileExInfoStandard, &Data)) Size += Data.nFileSizeLow;
    }
    const DWORD Kilobytes = static_cast<DWORD>(Size / 1024), On = 1;
    RegSetKeyValueW(HKEY_CURRENT_USER, UninstallKey, L"EstimatedSize", REG_DWORD, &Kilobytes, sizeof(Kilobytes));
    RegSetKeyValueW(HKEY_CURRENT_USER, UninstallKey, L"NoModify", REG_DWORD, &On, sizeof(On));
    RegSetKeyValueW(HKEY_CURRENT_USER, UninstallKey, L"NoRepair", REG_DWORD, &On, sizeof(On));
}

// A running program cannot delete itself, so the installed copy continues from the temporary folder.
bool ContinueFromTemporaryFolder(bool Quiet)
{
    if (_wcsicmp(GetOwnFolder().c_str(), Target.c_str()) != 0) return false;
    wchar_t Folder[MAX_PATH + 1] = L"";
    if (!GetTempPathW(ARRAYSIZE(Folder), Folder)) return false;
    const std::wstring Copy = std::wstring(Folder) + L"TaskbarStudioUninstall.exe";
    if (!CopyFileW(GetOwnPath().c_str(), Copy.c_str(), FALSE)) return false;
    return Run(L"\"" + Copy + L"\" /uninstall" + (Quiet ? L" /quiet" : L""));
}

// The first copy may still be closing.
bool DeleteUninstaller()
{
    const std::wstring Path = Target + L"\\" + UninstallFile;
    for (int Try = 0; Try < 50; Try++)
    {
        if (DeleteFileW(Path.c_str()) || GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND) return true;
        Sleep(100);
    }
    return false;
}

int Report(const wchar_t* Text, bool Problem, bool Quiet)
{
    if (!Quiet) MessageBoxW(nullptr, Text, AppName, Problem ? MB_ICONERROR : MB_ICONINFORMATION);
    return Problem ? 1 : 0;
}

int Install(bool Quiet)
{
    Source = GetOwnFolder();
    Target = GetInstallFolder();
    if (Target.empty()) return Report(L"Could not find the install folder.", true, Quiet);
    const bool First = GetFileAttributesW((Target + L"\\" + AppFile).c_str()) == INVALID_FILE_ATTRIBUTES;
    SHCreateDirectoryExW(nullptr, Target.c_str(), nullptr);

    CloseApp();
    const std::wstring Command = L"\"" + Target + L"\\" + AppFile + L"\" --background";
    if (!CopyFiles() && !KeepChangingFiles(GetTargetFiles(), CopyFiles))
    {
        if (!First) Run(Command);
        return Report(L"Could not copy the program files.", true, Quiet);
    }
    RegSetKeyValueW(HKEY_CURRENT_USER, RunKey, AppName, REG_SZ, Command.c_str(), static_cast<DWORD>((Command.size() + 1) * sizeof(wchar_t)));
    AddLoader();
    KeepPortableSettings();
    CreateShortcut();
    AddToInstalledApps();

    // The first time, the window of the app shows that it is ready.
    if (First && !Quiet) return Run(L"\"" + Target + L"\\" + AppFile + L"\"") ? 0 : Report(L"Could not start Taskbar Studio.", true, Quiet);
    Run(Command);
    return Report(L"Taskbar Studio is up to date.", false, Quiet);
}

int Uninstall(bool Quiet)
{
    Source = GetOwnFolder();
    Target = GetInstallFolder();
    if (Target.empty()) return Report(L"Could not find the install folder.", true, Quiet);

    if (ContinueFromTemporaryFolder(Quiet)) return 0;

    CloseApp();
    RemoveLoader();
    RegDeleteTreeW(HKEY_CURRENT_USER, StartRecordKey);
    DeleteFileW((GetKnownFolder(FOLDERID_LocalAppData) + L"\\Taskbar Studio\\Explorer.dat").c_str());
    RegDeleteKeyValueW(HKEY_CURRENT_USER, RunKey, AppName);
    DeleteFileW(GetShortcutPath().c_str());
    if (!DeleteFiles() && !KeepChangingFiles(GetTargetFiles(), DeleteFiles)) return Report(L"Some files are in use. Sign out and in again to finish removing Taskbar Studio.", true, Quiet);
    DeleteUninstaller();
    RemoveDirectoryW(Target.c_str());
    RegDeleteKeyW(HKEY_CURRENT_USER, UninstallKey);
    return Report(L"Taskbar Studio is removed. Your settings are kept in case you install it again.\n\nIf you put folders between your icons, right-click them and choose Unpin from taskbar.", false, Quiet);
}
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR CommandLine, int)
{
    const bool Quiet = wcsstr(CommandLine, L"/quiet") != nullptr;
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    const int Result = wcsstr(CommandLine, L"/uninstall") ? Uninstall(Quiet) : Install(Quiet);
    CoUninitialize();
    return Result;
}
