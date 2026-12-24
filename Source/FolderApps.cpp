// Keeps the windows of apps in folders off the taskbar, from a thread of its own.
#include "FolderApps.h"
#include "TaskbarWindows.h"
#include <dwmapi.h>
#include <propkey.h>
#include <shobjidl.h>
#include <wrl/client.h>
#include <algorithm>
#include <atomic>
#include <map>
#include <mutex>
#include <set>
#include <thread>

using Microsoft::WRL::ComPtr;

// Part of Windows, but not in the SDK. Gets the ID that the taskbar groups windows by.
struct __declspec(uuid("DE25675A-72DE-44B4-9373-05170450C140")) IAppResolver : IUnknown
{
    virtual HRESULT __stdcall GetAppIDForShortcut(IShellItem* Item, PWSTR* Id) = 0;
    virtual HRESULT __stdcall GetAppIDForShortcutObject(IUnknown* Link, IShellItem* Item, PWSTR* Id) = 0;
    virtual HRESULT __stdcall GetAppIDForWindow(HWND Window, PWSTR* Id, BOOL* PinningPrevented, BOOL* Explicit, BOOL* ValidShortcut) = 0;
};

namespace
{
constexpr CLSID AppResolverClass = { 0x660B90C8, 0x73A9, 0x4B58, { 0x8C, 0xAE, 0x35, 0x5B, 0x7F, 0x55, 0x34, 0x1B } };
constexpr wchar_t WatcherClass[] = L"TaskbarStudio.FolderApps";
constexpr wchar_t AppsFolder[] = L"shell:AppsFolder\\";
constexpr UINT_PTR UpdateTimer = 1;
constexpr UINT_PTR SoonTimer = 2;
constexpr UINT_PTR LaterTimer = 3;
constexpr UINT UpdateInterval = 1000;
constexpr UINT SoonDelay = 30;
constexpr UINT LaterDelay = 400;
// Some apps choose their ID after the window opens, and Explorer adds buttons late when it starts.
constexpr ULONGLONG SettleTime = 15000;
constexpr ULONGLONG IdLifetime = 5000;

// An item matches a window by the ID of the app, or by the program when it has no ID.
struct StepApp
{
    std::wstring Id;
    std::wstring Program;
    // The program behind the ID.
    std::wstring Main = L"";
};

struct KnownWindow
{
    std::wstring Id;
    std::wstring Program;
    ULONGLONG FirstSeen;
    ULONGLONG ReadTime;
};

struct StepStatus
{
    AppState State = AppState::Closed;
    std::vector<HWND> Windows;

    bool operator==(const StepStatus&) const = default;
};

std::mutex Lock;
std::vector<std::wstring> WantedSteps;
std::vector<HWND> ParkedWindows;
std::map<std::wstring, StepStatus> Statuses;
std::vector<HWND> OpenOrder;
std::atomic<HWND> LastActive;
HWND OwnerWindow;
UINT OwnerMessage;

std::atomic<ULONGLONG> HoldEnd;
std::atomic<bool> Restored;

std::thread Worker;
HANDLE Ready;
HWND Watcher;

// Only the worker thread uses these.
ComPtr<IAppResolver> Resolver;
ComPtr<ITaskbarList> Buttons;
std::map<std::wstring, StepApp> StepApps;
std::map<HWND, KnownWindow> Known;
std::set<HWND> Hidden;
std::set<HWND> Flashing;
bool Held;
UINT ShellMessage;
UINT RestartMessage;

std::wstring TakeText(PWSTR Text)
{
    std::wstring Result = Text ? Text : L"";
    CoTaskMemFree(Text);
    return Result;
}

std::wstring ReadProgram(HWND Window)
{
    DWORD Process = 0;
    GetWindowThreadProcessId(Window, &Process);
    HANDLE Handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, Process);
    if (!Handle) return L"";
    wchar_t Path[1024] = L"";
    DWORD Length = ARRAYSIZE(Path);
    if (!QueryFullProcessImageNameW(Handle, 0, Path, &Length)) Path[0] = 0;
    CloseHandle(Handle);
    return Path;
}

std::wstring ReadAppId(IAppResolver* Source, HWND Window)
{
    PWSTR Id = nullptr;
    BOOL PinningPrevented;
    BOOL Explicit;
    BOOL ValidShortcut;
    if (!Source || FAILED(Source->GetAppIDForWindow(Window, &Id, &PinningPrevented, &Explicit, &ValidShortcut))) return L"";
    return TakeText(Id);
}

// Gets the program that a shortcut or an app of Start opens.
std::wstring ReadTarget(const std::wstring& File)
{
    ComPtr<IShellItem2> Item;
    PWSTR Target = nullptr;
    if (FAILED(SHCreateItemFromParsingName(File.c_str(), nullptr, IID_PPV_ARGS(&Item))) || FAILED(Item->GetString(PKEY_Link_TargetParsingPath, &Target))) return L"";
    return TakeText(Target);
}

StepApp ReadStepApp(const std::wstring& Step)
{
    const ShellCommand Command = SplitCommand(Step);
    if (_wcsnicmp(Command.File.c_str(), AppsFolder, wcslen(AppsFolder)) == 0) return { Command.File.substr(wcslen(AppsFolder)), L"", ReadTarget(Command.File) };
    // A program with arguments can be one of many uses, such as a command prompt.
    if (!Command.Arguments.empty() || Command.File.size() < 5) return {};
    const std::wstring Extension = Command.File.substr(Command.File.size() - 4);
    if (_wcsicmp(Extension.c_str(), L".exe") == 0) return { L"", Command.File, Command.File };
    if (_wcsicmp(Extension.c_str(), L".lnk") != 0) return {};
    ComPtr<IShellItem> Item;
    PWSTR Id = nullptr;
    if (!Resolver || FAILED(SHCreateItemFromParsingName(Command.File.c_str(), nullptr, IID_PPV_ARGS(&Item))) || FAILED(Resolver->GetAppIDForShortcut(Item.Get(), &Id))) return {};
    return { TakeText(Id), L"", ReadTarget(Command.File) };
}

// Whether a window has a button on the taskbar.
bool HasButton(HWND Window)
{
    const LONG Style = GetWindowLongW(Window, GWL_EXSTYLE);
    if (!IsWindowVisible(Window)) return false;
    if (!(Style & WS_EX_APPWINDOW) && (GetWindow(Window, GW_OWNER) || (Style & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)))) return false;
    // The content of a Store app is a second window, and apps in the background are cloaked.
    wchar_t Name[64] = L"";
    GetClassNameW(Window, Name, ARRAYSIZE(Name));
    DWORD Cloaked = 0;
    return wcscmp(Name, L"Windows.UI.Core.CoreWindow") != 0 && (FAILED(DwmGetWindowAttribute(Window, DWMWA_CLOAKED, &Cloaked, sizeof(Cloaked))) || !Cloaked);
}

BOOL CALLBACK AddWindow(HWND Window, LPARAM Context)
{
    reinterpret_cast<std::vector<HWND>*>(Context)->push_back(Window);
    return TRUE;
}

const KnownWindow& Identify(HWND Window, ULONGLONG Now)
{
    KnownWindow& Entry = Known[Window];
    if (!Entry.FirstSeen) Entry.FirstSeen = Now;
    if (!Entry.ReadTime || Now - Entry.ReadTime > IdLifetime)
    {
        Entry.Id = ReadAppId(Resolver.Get(), Window);
        if (Entry.Program.empty()) Entry.Program = ReadProgram(Window);
        Entry.ReadTime = Now;
    }
    return Entry;
}

bool IsMatch(const StepApp& App, const KnownWindow& Window)
{
    const auto Same = [](const std::wstring& First, const std::wstring& Second) { return !First.empty() && _wcsicmp(First.c_str(), Second.c_str()) == 0; };
    return Same(App.Id, Window.Id) || Same(App.Program, Window.Program) || IsHelperProgram(App.Main, Window.Program);
}

void ShowButton(HWND Window)
{
    RemovePropW(Window, FolderAppProperty);
    if (Buttons) Buttons->AddTab(Window);
}

void Update(bool Event)
{
    const ULONGLONG Now = GetTickCount64();
    // New taskbars start with every button.
    if (Held && Now >= HoldEnd) Event = true;
    Held = Now < HoldEnd;
    std::vector<std::wstring> Steps;
    std::vector<HWND> Put;
    {
        const std::lock_guard Guard(Lock);
        Steps = WantedSteps;
        Put = ParkedWindows;
    }
    std::erase_if(StepApps, [&](const auto& Entry) { return std::find(Steps.begin(), Steps.end(), Entry.first) == Steps.end(); });
    for (const std::wstring& Step : Steps) if (!StepApps.count(Step)) StepApps[Step] = ReadStepApp(Step);

    std::vector<HWND> Windows;
    EnumWindows(AddWindow, reinterpret_cast<LPARAM>(&Windows));
    std::erase_if(Known, [](const auto& Entry) { return !IsWindow(Entry.first); });
    std::erase_if(Hidden, [](HWND Window) { return !IsWindow(Window); });
    std::erase_if(Flashing, [](HWND Window) { return !IsWindow(Window); });

    HWND Active = GetForegroundWindow();
    Flashing.erase(Active);
    if (Active && !IsTaskbar(Active)) LastActive = Active;
    std::map<std::wstring, StepStatus> Next;
    for (HWND Window : Windows)
    {
        const bool Marked = Hidden.count(Window) || GetPropW(Window, FolderAppProperty);
        const bool Shown = HasButton(Window);
        if (!Marked && !Shown) continue;
        const KnownWindow& Info = Identify(Window, Now);
        bool Matched = std::find(Put.begin(), Put.end(), Window) != Put.end();
        for (const auto& [Step, App] : StepApps)
        {
            if (!IsMatch(App, Info)) continue;
            Matched = true;
            if (!Shown) continue;
            StepStatus& Status = Next[Step];
            Status.Windows.push_back(Window);
            Status.State = std::max(Status.State, Flashing.count(Window) ? AppState::Attention : Window == Active ? AppState::Active : AppState::Running);
        }
        if (!Matched)
        {
            if (Held) continue;
            if (Marked) ShowButton(Window);
            Hidden.erase(Window);
        }
        else if (Shown && Buttons && !Held && (Event || !Hidden.count(Window) || Now - Info.FirstSeen < SettleTime))
        {
            Buttons->DeleteTab(Window);
            SetPropW(Window, FolderAppProperty, reinterpret_cast<HANDLE>(1));
            Hidden.insert(Window);
        }
    }

    const std::lock_guard Guard(Lock);
    std::erase_if(OpenOrder, [](HWND Window) { return !IsWindow(Window); });
    // Of windows that are new at the same time, the lowest one is usually the oldest.
    for (auto Window = Windows.rbegin(); Window != Windows.rend(); ++Window)
    {
        if (std::find(OpenOrder.begin(), OpenOrder.end(), *Window) == OpenOrder.end()) OpenOrder.push_back(*Window);
    }
    if (Next == Statuses) return;
    Statuses = std::move(Next);
    PostMessageW(OwnerWindow, OwnerMessage, 0, 0);
}

LRESULT CALLBACK WatcherProcedure(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == ShellMessage && ShellMessage)
    {
        HWND Source = reinterpret_cast<HWND>(LParam);
        if (WParam == HSHELL_FLASH) Flashing.insert(Source);
        // Explorer gets the same message, so its button may come a little later.
        if (WParam == HSHELL_WINDOWCREATED || WParam == HSHELL_WINDOWDESTROYED || WParam == HSHELL_FLASH || WParam == HSHELL_WINDOWACTIVATED || WParam == HSHELL_RUDEAPPACTIVATED)
        {
            Update(true);
            SetTimer(Window, SoonTimer, SoonDelay, nullptr);
            SetTimer(Window, LaterTimer, LaterDelay, nullptr);
        }
        return 0;
    }
    if (Message == RestartMessage && RestartMessage)
    {
        for (auto& [Entry, Info] : Known) Info.FirstSeen = GetTickCount64();
        Update(true);
        return 0;
    }
    switch (Message)
    {
    case WM_APP:
        Update(true);
        return 0;

    case WM_TIMER:
        if (WParam != UpdateTimer) KillTimer(Window, WParam);
        Update(WParam != UpdateTimer);
        return 0;

    case WM_CLOSE:
        Restored = !Hidden.empty();
        for (HWND Entry : Hidden) ShowButton(Entry);
        DeregisterShellHookWindow(Window);
        DestroyWindow(Window);
        return 0;

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

void RunWatcher()
{
    const bool HasCom = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE));
    CoCreateInstance(AppResolverClass, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&Resolver));
    if (SUCCEEDED(CoCreateInstance(CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&Buttons)))) Buttons->HrInit();
    ShellMessage = RegisterWindowMessageW(L"SHELLHOOK");
    RestartMessage = RegisterWindowMessageW(L"TaskbarCreated");

    WNDCLASSW Class = {};
    Class.lpfnWndProc = WatcherProcedure;
    Class.hInstance = GetModuleHandleW(nullptr);
    Class.lpszClassName = WatcherClass;
    RegisterClassW(&Class);
    Watcher = CreateWindowExW(WS_EX_TOOLWINDOW, WatcherClass, L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, Class.hInstance, nullptr);
    SetEvent(Ready);
    if (Watcher)
    {
        RegisterShellHookWindow(Watcher);
        SetTimer(Watcher, UpdateTimer, UpdateInterval, nullptr);
        MSG Message;
        while (GetMessageW(&Message, nullptr, 0, 0) > 0) DispatchMessageW(&Message);
    }
    Hidden.clear();
    Known.clear();
    StepApps.clear();
    Flashing.clear();
    Buttons.Reset();
    Resolver.Reset();
    if (HasCom) CoUninitialize();
}
}

void WatchFolderApps(const std::vector<Shortcut>& Folders, HWND Owner, UINT Message)
{
    {
        const std::lock_guard Guard(Lock);
        WantedSteps.clear();
        for (const Shortcut& Folder : Folders) WantedSteps.insert(WantedSteps.end(), Folder.Steps.begin(), Folder.Steps.end());
        OwnerWindow = Owner;
        OwnerMessage = Message;
    }
    if (!Worker.joinable())
    {
        // Runs without folders too, to clean up after a copy that crashed.
        Ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        Worker = std::thread(RunWatcher);
        WaitForSingleObject(Ready, INFINITE);
        CloseHandle(Ready);
    }
    PostMessageW(Watcher, WM_APP, 0, 0);
}

void SetParkedWindows(const std::vector<HWND>& Windows)
{
    {
        const std::lock_guard Guard(Lock);
        if (ParkedWindows == Windows) return;
        ParkedWindows = Windows;
    }
    if (Watcher) PostMessageW(Watcher, WM_APP, 0, 0);
}

bool HasTaskbarButton(HWND Window) { return HasButton(Window); }

std::wstring FindWindowStep(HWND Window)
{
    ComPtr<IAppResolver> Source;
    CoCreateInstance(AppResolverClass, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&Source));
    const std::wstring Id = ReadAppId(Source.Get(), Window);
    ComPtr<IShellItem> Item;
    // Some apps have an ID that Start does not know.
    if (!Id.empty() && SUCCEEDED(SHCreateItemFromParsingName((AppsFolder + Id).c_str(), nullptr, IID_PPV_ARGS(&Item)))) return AppsFolder + Id;
    return L"\"" + ReadProgram(Window) + L"\"";
}

void HoldFolderApps(DWORD Time) { HoldEnd = Time ? GetTickCount64() + Time : 0; }

bool StopFolderApps()
{
    if (!Worker.joinable()) return false;
    Restored = false;
    PostMessageW(Watcher, WM_CLOSE, 0, 0);
    Worker.join();
    Watcher = nullptr;
    return Restored;
}

AppState GetStepState(const std::wstring& Step)
{
    const std::lock_guard Guard(Lock);
    const auto Entry = Statuses.find(Step);
    return Entry == Statuses.end() ? AppState::Closed : Entry->second.State;
}

AppState GetFolderState(const Shortcut& Folder)
{
    AppState State = AppState::Closed;
    for (const std::wstring& Step : Folder.Steps) State = std::max(State, GetStepState(Step));
    return State;
}

std::vector<AppWindow> FindStepWindows(const std::wstring& Step)
{
    std::vector<HWND> Windows;
    {
        const std::lock_guard Guard(Lock);
        if (const auto Entry = Statuses.find(Step); Entry != Statuses.end()) Windows = Entry->second.Windows;
    }
    std::vector<AppWindow> Result;
    for (HWND Window : Windows)
    {
        wchar_t Title[128] = L"";
        if (!IsWindow(Window)) continue;
        InternalGetWindowText(Window, Title, ARRAYSIZE(Title));
        Result.push_back({ Window, Title });
    }
    return Result;
}

void SortByAge(std::vector<AppWindow>& Windows)
{
    const std::lock_guard Guard(Lock);
    const auto GetAge = [](const AppWindow& Item) { return std::find(OpenOrder.begin(), OpenOrder.end(), Item.Window); };
    std::stable_sort(Windows.begin(), Windows.end(), [&](const AppWindow& First, const AppWindow& Second) { return GetAge(First) < GetAge(Second); });
}

bool WasActive(HWND Window) { return LastActive == Window && !IsIconic(Window); }

void SwitchToApp(HWND Window)
{
    // Only the second call reaches windows of programs that run as administrator.
    if (IsIconic(Window) && !ShowWindowAsync(Window, SW_RESTORE)) SwitchToThisWindow(Window, TRUE);
    else SetForegroundWindow(Window);
}
