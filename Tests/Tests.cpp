// Tests for the parts that make decisions. They do not touch Explorer or the settings of the user.
#include "../Source/Actions.h"
#include "../Source/AutoHide.h"
#include "../Source/Backup.h"
#include "../Source/CrashGuard.h"
#include "../Source/Edges.h"
#include "../Source/FolderLinks.h"
#include "../Source/FolderPlacement.h"
#include "../Source/Light.h"
#include "../Source/Media.h"
#include "../Source/RetryDelay.h"
#include "../Source/SavedState.h"
#include "../Source/SettingsStore.h"
#include "../Source/Shortcuts.h"
#include "../Source/SiteIcons.h"
#include "../Source/Sound.h"
#include "../Source/StartPlacement.h"
#include "../Source/SystemPanels.h"
#include "../Source/FolderApps.h"
#include "../Source/Tray.h"
#include "../Source/StartRecord.h"
#include "../Source/Symbols.h"
#include "../Source/TaskbarSpace.h"
#include "../Source/TaskbarValues.h"
#include "../Source/TrayMonitor.h"
#include "../Source/WindowsVersion.h"
#include <algorithm>
#include <cstdio>
#include <iterator>

using namespace winrt::Windows::UI::Xaml;

namespace
{
int Failures;

void Check(bool Passed, const char* Text, int Line)
{
    if (Passed) return;
    Failures++;
    printf("  line %d: %s\n", Line, Text);
}
#define CHECK(Condition) Check((Condition), #Condition, __LINE__)

bool IsSame(const RECT& Area, LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    return Area.left == Left && Area.top == Top && Area.right == Right && Area.bottom == Bottom;
}

// An empty folder that is deleted after the test.
struct TestFolder
{
    std::wstring Path;

    TestFolder()
    {
        wchar_t Root[MAX_PATH] = L"";
        GetTempPathW(ARRAYSIZE(Root), Root);
        Path = std::wstring(Root) + L"TaskbarStudioTests" + std::to_wstring(GetCurrentProcessId());
        CreateDirectoryW(Path.c_str(), nullptr);
    }

    ~TestFolder()
    {
        DeleteFileW((Path + L"\\Settings.ini").c_str());
        DeleteFileW((Path + L"\\Shortcuts.ini").c_str());
        RemoveDirectoryW(Path.c_str());
    }
};

void DropsOnTheNearestEdge()
{
    // The second monitor is left of the main one.
    const RECT Monitor = { -1920, 0, 0, 1080 };
    CHECK(FindNearestEdge(Monitor, { -1900, 500 }) == ABE_LEFT);
    CHECK(FindNearestEdge(Monitor, { -900, 20 }) == ABE_TOP);
    CHECK(FindNearestEdge(Monitor, { -10, 500 }) == ABE_RIGHT);
    CHECK(FindNearestEdge(Monitor, { -900, 1070 }) == ABE_BOTTOM);
}

void DropsInsideTheMonitorWhenThePointerLeavesIt()
{
    const RECT Monitor = { 0, 0, 1080, 1920 };
    CHECK(FindNearestEdge(Monitor, { 3000, 900 }) == ABE_RIGHT);
    CHECK(FindNearestEdge(Monitor, { 500, -400 }) == ABE_TOP);
}

void PreviewCoversTheChosenEdge()
{
    const RECT Monitor = { 100, 50, 1100, 850 };
    CHECK(IsSame(GetEdgeArea(Monitor, ABE_LEFT, 48), 100, 50, 148, 850));
    CHECK(IsSame(GetEdgeArea(Monitor, ABE_TOP, 48), 100, 50, 1100, 98));
    CHECK(IsSame(GetEdgeArea(Monitor, ABE_RIGHT, 48), 1052, 50, 1100, 850));
    CHECK(IsSame(GetEdgeArea(Monitor, ABE_BOTTOM, 48), 100, 802, 1100, 850));
}

void DesktopCornerIsAtTheFarEnd()
{
    CHECK(IsSame(GetEndArea({ 0, 0, 1920, 48 }, 12, false), 1908, 0, 1920, 48));
    CHECK(IsSame(GetEndArea({ 0, 0, 1920, 48 }, 12, true), 0, 0, 12, 48));
    CHECK(IsSame(GetEndArea({ 0, 0, 48, 1080 }, 12, false), 0, 1068, 48, 1080));
}

void SettingsAreKeptPerDisplay()
{
    const TestFolder Folder;
    SettingsStore Store;
    Store.Open(Folder.Path + L"\\Settings.ini");
    const std::wstring Left = L"\\\\?\\DISPLAY#AAA0001#5&1&0&UID1#{e6f07b5f}";
    const std::wstring Right = L"\\\\?\\DISPLAY#BBB0002#5&1&0&UID2#{e6f07b5f}";

    int Value = 7;
    CHECK(!Store.ReadValue(L"Monitors", Left, 3, Value));
    CHECK(Value == 7);

    Store.WriteValue(L"Monitors", Left, ABE_LEFT);
    Store.WriteValue(L"Monitors", Right, ABE_RIGHT);
    CHECK(Store.ReadValue(L"Monitors", Left, 3, Value) && Value == ABE_LEFT);
    CHECK(Store.ReadValue(L"Monitors", Right, 3, Value) && Value == ABE_RIGHT);

    Store.ClearValue(L"Monitors", Left);
    CHECK(!Store.ReadValue(L"Monitors", Left, 3, Value));
    CHECK(Store.ReadValue(L"Monitors", Right, 3, Value));
}

void DamagedValuesAreIgnored()
{
    const TestFolder Folder;
    SettingsStore Store;
    Store.Open(Folder.Path + L"\\Settings.ini");
    int Value = 1;
    Store.WriteValue(L"Monitors", L"Display", 9);
    CHECK(!Store.ReadValue(L"Monitors", L"Display", 3, Value));
    Store.WriteValue(L"Monitors", L"Display", -5);
    CHECK(!Store.ReadValue(L"Monitors", L"Display", 3, Value));
    CHECK(Value == 1);
}

void OptionsAreOnUntilTheUserTurnsThemOff()
{
    const TestFolder Folder;
    SettingsStore Store;
    Store.Open(Folder.Path + L"\\Settings.ini");
    CHECK(Store.ReadFlag(L"Drag"));
    CHECK(!Store.ReadFlag(L"Configured", false));
    Store.WriteFlag(L"Drag", false);
    CHECK(!Store.ReadFlag(L"Drag"));
    Store.WriteFlag(L"Drag", true);
    CHECK(Store.ReadFlag(L"Drag"));
}

void ChangesToTheFileShowUp()
{
    const TestFolder Folder;
    const std::wstring Path = Folder.Path + L"\\Settings.ini";
    SettingsStore Store;
    Store.Open(Path);
    int Value = 0;
    Store.WriteValue(L"Monitors", L"Display", 1);
    CHECK(Store.ReadValue(L"monitors", L"DISPLAY", 3, Value) && Value == 1);
    // Two changes in the same clock tick have the same file time.
    Sleep(50);
    WritePrivateProfileStringW(L"Monitors", L"Display", L"2", Path.c_str());
    WritePrivateProfileStringW(L"Sound", L"Display", L"\"A = B\"", Path.c_str());
    Sleep(150);
    CHECK(Store.ReadValue(L"Monitors", L"Display", 3, Value) && Value == 2);
    CHECK(Store.ReadText(L"Sound", L"Display") == L"A = B");
    Store.WriteText(L"Sound", L"Display", L"");
    CHECK(Store.ReadText(L"Sound", L"Display").empty());
    DeleteFileW(Path.c_str());
    Sleep(150);
    CHECK(!Store.ReadValue(L"Monitors", L"Display", 3, Value));
}

void EveryDisplayWithSettingsIsListedOnce()
{
    const TestFolder Folder;
    SettingsStore Store;
    Store.Open(Folder.Path + L"\\Settings.ini");
    CHECK(Store.ReadDevices({ L"Monitors", L"TaskbarSize" }).empty());
    Store.WriteValue(L"Monitors", L"One", 0);
    Store.WriteValue(L"Monitors", L"Two", 2);
    Store.WriteValue(L"TaskbarSize", L"TWO", 1);
    Store.WriteValue(L"TaskbarSize", L"Three", 1);
    const std::vector<std::wstring> Devices = Store.ReadDevices({ L"Monitors", L"TaskbarSize" });
    CHECK((Devices == std::vector<std::wstring>{ L"One", L"Two", L"Three" }));
}

void WindowsVersionsWithoutAMovableTaskbarAreRefused()
{
    CHECK(CheckSupport({ 19045, 6000, false }) == WindowsSupport::TooOld);
    CHECK(CheckSupport({ 22631, 6000, false }) == WindowsSupport::TooOld);
    CHECK(CheckSupport({ 26100, 9277, false }) == WindowsSupport::UpdateNeeded);
    CHECK(CheckSupport({ 26200, 8000, false }) == WindowsSupport::UpdateNeeded);
    CHECK(CheckSupport({ 26300, 10253, true }) == WindowsSupport::ArmProcessor);
}

void WindowsVersionsWithAMovableTaskbarAreAccepted()
{
    CHECK(CheckSupport({ 26100, 9278, false }) == WindowsSupport::Ready);
    CHECK(CheckSupport({ 26200, 10253, false }) == WindowsSupport::Ready);
    CHECK(CheckSupport({ 26300, 1, false }) == WindowsSupport::Ready);
    CHECK(CheckSupport({ 28000, 3784, false }) == WindowsSupport::Ready);
}

void EveryRefusalIsExplained()
{
    for (const WindowsSupport Support : { WindowsSupport::UpdateNeeded, WindowsSupport::TooOld, WindowsSupport::ArmProcessor }) CHECK(*GetSupportText(Support));
    CHECK(!*GetSupportText(WindowsSupport::Ready));
}

void ThisWindowsHasABuildNumber()
{
    CHECK(ReadWindowsBuild().Build >= 10240);
}

void RepeatedCrashesStopTheApp()
{
    CrashGuard Guard;
    Guard.OnConnect(1000);
    CHECK(!Guard.OnExit(5000));
    CHECK(!Guard.OnExit(9000));
    CHECK(Guard.OnExit(13000));
    Guard.Reset();
    CHECK(!Guard.OnExit(14000));
}

void RareRestartsDoNotStopTheApp()
{
    CrashGuard Guard;
    CHECK(!Guard.OnExit(1000));
    for (unsigned long long Time = 60000; Time < 600000; Time += 60000) CHECK(!Guard.OnExit(Time));
}

void ClosingTaskbarsKeepTheirValues()
{
    TaskbarValues Values;
    int Settings = 0;
    HWND Taskbar = reinterpret_cast<HWND>(static_cast<INT_PTR>(1));
    Values.Add(&Settings, Taskbar);
    CHECK(Values.FindTaskbar(&Settings) == Taskbar);
    CHECK(Values.Read(&Settings, SettingEdge, [] { return ABE_LEFT; }) == ABE_LEFT);
    CHECK(Values.Read(&Settings, SettingEdge, [] { return ABE_TOP; }) == ABE_TOP);

    Values.KeepCurrent();
    CHECK(Values.Read(&Settings, SettingEdge, [] { return ABE_RIGHT; }) == ABE_TOP);

    // The new taskbar can reuse the address of the old one.
    Values.Add(&Settings, Taskbar);
    CHECK(Values.Read(&Settings, SettingEdge, [] { return ABE_RIGHT; }) == ABE_RIGHT);
    Values.Remove(&Settings);
    CHECK(!Values.FindTaskbar(&Settings));
}

void OtherTaskbarsReadCurrentValues()
{
    TaskbarValues Values;
    int Unknown = 0;
    Values.KeepCurrent();
    CHECK(Values.Read(&Unknown, SettingSize, [] { return 1; }) == 1);
    CHECK(Values.Read(&Unknown, SettingSize, [] { return 0; }) == 0);
}

void StartOpensNextToTheTaskbar()
{
    const StartPlacement Windows = { HorizontalAlignment::Center, VerticalAlignment::Bottom, { 4, 6, 8, 10 } };
    const StartPlacement Left = PlaceStartAtEdge(Windows, ABE_LEFT, true, false);
    CHECK(Left.Horizontal == HorizontalAlignment::Left && Left.Vertical == VerticalAlignment::Top && Left.Margin.Bottom == 16);
    CHECK(PlaceStartAtEdge(Windows, ABE_RIGHT, true, false).Horizontal == HorizontalAlignment::Right);

    const StartPlacement Top = PlaceStartAtEdge(Windows, ABE_TOP, true, false);
    CHECK(Top.Horizontal == HorizontalAlignment::Center && Top.Vertical == VerticalAlignment::Top && Top.Margin.Right == 0);
    const StartPlacement Bottom = PlaceStartAtEdge(Windows, ABE_BOTTOM, false, false);
    CHECK(Bottom.Horizontal == HorizontalAlignment::Left && Bottom.Vertical == VerticalAlignment::Bottom && Bottom.Margin.Right == 12);
}

void StartIsMirroredForRightToLeftLanguages()
{
    const StartPlacement Windows = { HorizontalAlignment::Center, VerticalAlignment::Bottom, { 0, 0, 0, 0 } };
    CHECK(PlaceStartAtEdge(Windows, ABE_LEFT, true, true).Horizontal == HorizontalAlignment::Right);
    CHECK(PlaceStartAtEdge(Windows, ABE_RIGHT, true, true).Horizontal == HorizontalAlignment::Left);
    CHECK(PlaceStartAtEdge(Windows, ABE_TOP, true, true).Horizontal == HorizontalAlignment::Center);
}

void LocationsAreUsedOnlyForTheExactModule()
{
    const BYTE* Base = reinterpret_cast<BYTE*>(GetModuleHandleW(L"kernel32.dll"));
    const auto Headers = reinterpret_cast<const IMAGE_NT_HEADERS*>(Base + reinterpret_cast<const IMAGE_DOS_HEADER*>(Base)->e_lfanew);
    ModuleOffsets Offsets = { Headers->FileHeader.TimeDateStamp, Headers->OptionalHeader.SizeOfImage, { 0x1000, 0x2000 } };
    CHECK(FindMatchingModule(L"kernel32.dll", Offsets, 2) == Base);
    CHECK(!FindMatchingModule(L"kernel32.dll", Offsets, 3));
    CHECK(!FindMatchingModule(L"NotLoaded.dll", Offsets, 2));

    ModuleOffsets Outside = Offsets;
    Outside.Functions[1] = Offsets.SizeOfImage;
    CHECK(!FindMatchingModule(L"kernel32.dll", Outside, 2));
    ModuleOffsets Updated = Offsets;
    Updated.TimeDateStamp++;
    CHECK(!FindMatchingModule(L"kernel32.dll", Updated, 2));
}

void AnUnknownWindowsBuildHasNoSavedLocations()
{
    const TestFolder Folder;
    const std::vector<const wchar_t*> Names = { L"First", L"Second" };
    wchar_t System[MAX_PATH] = L"";
    GetSystemDirectoryW(System, ARRAYSIZE(System));
    ModuleOffsets Offsets;
    CHECK(!ReadCachedOffsets(Folder.Path, std::wstring(System) + L"\\kernel32.dll", Names, 2, Offsets));
    CHECK(!ReadCachedOffsets(Folder.Path, Folder.Path + L"\\Missing.dll", Names, 2, Offsets));

    std::wstring Error;
    CHECK(ResolveOffsets(Folder.Path, Folder.Path + L"\\Missing.dll", Names, 2, Offsets, Error) == ResolveStatus::NotReachable);
    CHECK(!Error.empty());
}

void ShortcutsKeepTheirText()
{
    const TestFolder Folder;
    ShortcutStore Store;
    Store.Open(Folder.Path + L"\\Shortcuts.ini");
    CHECK(Store.Read().empty());
    const std::vector<std::wstring> Steps = { L"\"C:\\My Apps\\Tool.exe\" \"one two\"", L"wait 2", L"https://example.com/?a=1&b=2" };
    const int First = Store.Save({ 0, L" \u65E5\u672C\u8A9E caf\u00E9 ", Steps });
    CHECK(First == 1);
    CHECK(Store.Save({ 0, L"Second", { L"notepad.exe" } }) == 2);
    const std::vector<Shortcut> Items = Store.Read();
    CHECK(Items.size() == 2 && Items[0].Name == L"\u65E5\u672C\u8A9E caf\u00E9" && Items[0].Steps == Steps);

    // A shorter list must not leave old steps behind.
    CHECK(Store.Save({ First, L"Changed", { L"calc.exe" } }) == First);
    CHECK(Store.Read()[0].Steps.size() == 1);
    Store.Remove(First);
    CHECK(Store.Read().size() == 1 && Store.Read()[0].Name == L"Second");
}

void IncompleteShortcutsAreNotSaved()
{
    const TestFolder Folder;
    ShortcutStore Store;
    Store.Open(Folder.Path + L"\\Shortcuts.ini");
    CHECK(!Store.Save({ 0, L"  ", { L"notepad.exe" } }));
    CHECK(!Store.Save({ 0, L"Name", { L"  ", L"" } }));
    for (size_t Index = 0; Index < ShortcutStore::MaxShortcuts; Index++) CHECK(Store.Save({ 0, L"Name", { L"calc.exe" } }));
    CHECK(!Store.Save({ 0, L"Name", { L"calc.exe" } }));
}

void StepsAreSplitIntoProgramAndArguments()
{
    const ShellCommand Quoted = SplitCommand(L"\"C:\\My Apps\\Tool.exe\" /one two");
    CHECK(Quoted.File == L"C:\\My Apps\\Tool.exe" && Quoted.Arguments == L"/one two");
    const ShellCommand Plain = SplitCommand(L"notepad.exe C:\\a.txt");
    CHECK(Plain.File == L"notepad.exe" && Plain.Arguments == L"C:\\a.txt");
    CHECK(SplitCommand(L"https://example.com").File == L"https://example.com");

    // An existing path with spaces works without quotes.
    const ShellCommand Path = SplitCommand(L"%ProgramFiles%\\Common Files /x");
    CHECK(Path.File.ends_with(L"\\Common Files") && Path.Arguments == L"/x");
}

void StepsAreDescribedInPlainWords()
{
    CHECK(DescribeStep(L"wait 1").Text == L"Wait 1 second");
    CHECK(DescribeStep(L"wait 5").Text == L"Wait 5 seconds" && DescribeStep(L"wait 5").Name.empty());
    CHECK(DescribeStep(L"https://example.com/news/").Text == L"Open example.com/news" && DescribeStep(L"https://example.com/news/").Name == L"example.com");
    CHECK(DescribeStep(L"\"%SystemRoot%\\System32\"").Text == L"Open the folder System32");
    CHECK(DescribeStep(L"%SystemRoot%\\System32\\notepad.exe").Text == L"Open notepad");
    CHECK(DescribeStep(L"notepad.exe a.txt").Text == L"Run notepad a.txt");
}

void WebAddressesAreCompleted()
{
    CHECK(CompleteWebAddress(L" example.com ") == L"https://example.com");
    CHECK(CompleteWebAddress(L"http://example.com") == L"http://example.com");
    CHECK(CompleteWebAddress(L"localhost:3000") == L"http://localhost:3000");
    CHECK(CompleteWebAddress(L"hello").empty() && CompleteWebAddress(L"two words.com").empty() && CompleteWebAddress(L"").empty());
}

void WaitStepsAreRecognized()
{
    CHECK(ReadWaitSeconds(L"wait 2") == 2);
    CHECK(ReadWaitSeconds(L" WAIT  15 ") == 15);
    CHECK(ReadWaitSeconds(L"wait 9999") == 300);
    CHECK(ReadWaitSeconds(L"wait.exe 2") == -1);
    CHECK(ReadWaitSeconds(L"wait -1") == -1);
}

void HiddenTaskbarsShowAtTheEdge()
{
    HideTimer Timer;
    CHECK(Timer.Update(false, false, 1000));
    CHECK(!Timer.Update(false, false, 1700));
    // Passing over the edge is not enough.
    CHECK(!Timer.Update(true, false, 1750));
    CHECK(!Timer.Update(false, false, 1800));
    CHECK(!Timer.Update(true, false, 2000));
    CHECK(Timer.Update(true, false, 2100));
    CHECK(Timer.Update(false, true, 5000));
    CHECK(Timer.Update(false, false, 5600));
    CHECK(!Timer.Update(false, false, 5700));
}

void HiddenTaskbarsGiveTheirSpaceToWindows()
{
    const RECT Monitor = { 2560, 0, 5120, 1440 };
    const RECT Right = { 5072, 0, 5120, 1440 };
    const RECT Work = { 2560, 0, 5072, 1440 };
    CHECK(IsSame(ChangeTaskbarSpace(Work, Monitor, Right, false), 2560, 0, 5120, 1440));
    CHECK(IsSame(ChangeTaskbarSpace(Monitor, Monitor, Right, true), 2560, 0, 5072, 1440));
    // Other bars on the display keep their space.
    CHECK(IsSame(ChangeTaskbarSpace({ 2560, 30, 5120, 1392 }, Monitor, { 2560, 1392, 5120, 1440 }, false), 2560, 30, 5120, 1440));

    CHECK(IsSame(FitMaximizedArea({ 2552, -8, 5080, 1448 }, Monitor, 2), 2552, -8, 5128, 1448));
    CHECK(IsSame(FitMaximizedArea({ 2552, -8, 5128, 1448 }, Work, 2), 2552, -8, 5080, 1448));
    CHECK(IsSame(FitMaximizedArea({ 2600, -8, 5128, 1448 }, Monitor, 0), 2552, -8, 5128, 1448));
}

void TheStatusStripUsesOnlyFreeSpace()
{
    using Gap = std::pair<int, int>;
    CHECK((FindFreeSpace({ { 0, 50 }, { 400, 900 } }, 1000, 100) == Gap{ 900, 1000 }));
    CHECK((FindFreeSpace({ { 850, 1000 }, { 0, 50 }, { 400, 700 } }, 1000, 100) == Gap{ 700, 850 }));
    CHECK(FindFreeSpace({ { 0, 900 }, { 200, 300 } }, 1000, 101).first == -1);
    CHECK((FindFreeSpace({}, 1000, 200) == Gap{ 0, 1000 }));
}

void FoldersOpenBesideTheirTile()
{
    const RECT Monitor = { 2560, 0, 5120, 1440 };
    CHECK(IsSame(PlaceBesideTile({ 5072, 700, 5120, 740 }, Monitor, 2, { 300, 200 }, 12), 4760, 620, 5060, 820));
    CHECK(IsSame(PlaceBesideTile({ 2560, 700, 2608, 740 }, Monitor, 0, { 300, 200 }, 12), 2620, 620, 2920, 820));
    CHECK(IsSame(PlaceBesideTile({ 3000, 1392, 3040, 1440 }, Monitor, 3, { 300, 200 }, 12), 2870, 1180, 3170, 1380));
    // A tile near the corner must not push the folder off the display.
    CHECK(IsSame(PlaceBesideTile({ 5072, 1400, 5120, 1440 }, Monitor, 2, { 300, 200 }, 12), 4760, 1228, 5060, 1428));
}

void FoldersFitTheirDisplay()
{
    const auto Same = [](SIZE Room, long Width, long Height) { return Room.cx == Width && Room.cy == Height; };
    CHECK(Same(GetRoomBesideTaskbar({ 0, 432, 853, 480 }, { 0, 0, 853, 480 }, 3, 12), 829, 408));
    CHECK(Same(GetRoomBesideTaskbar({ 0, 0, 48, 853 }, { 0, 0, 480, 853 }, 0, 12), 408, 829));
}

void FolderGridsStayCompact()
{
    const auto Same = [](SIZE Grid, long Columns, long Rows) { return Grid.cx == Columns && Grid.cy == Rows; };
    CHECK(Same(GetFolderGrid(1), 3, 1));
    CHECK(Same(GetFolderGrid(3), 3, 1));
    CHECK(Same(GetFolderGrid(4), 3, 2));
    CHECK(Same(GetFolderGrid(9), 3, 3));
    CHECK(Same(GetFolderGrid(20), 5, 4));
    // A narrow display gets fewer columns.
    CHECK(Same(GetFolderGrid(20, 4), 4, 5));
    CHECK(Same(GetFolderGrid(4, 2), 2, 2));
    CHECK(Same(GetFolderGrid(2, 0), 1, 2));
}

void NewFoldersCanBeEmpty()
{
    const TestFolder Folder;
    ShortcutStore Store;
    Store.Open(Folder.Path + L"\\Shortcuts.ini", true);
    CHECK(Store.Save({ 0, L"Folder", {} }) == 1);
    CHECK(Store.Read().size() == 1);
    CHECK(Store.Save({ 0, L" ", {} }) == 0);
}

void SetupsKeepEverything()
{
    const TestFolder Folder;
    const std::wstring Path = Folder.Path + L"\\Setup.ini";
    Backup Setup;
    Setup.Displays = { { { L"TaskbarLocation", 0 } }, { { L"TaskbarLocation", 2 }, { L"Tint", 7 } } };
    Setup.Sections[L"Gestures"] = { { L"Scroll", 1 } };
    Setup.Folders = { { 3, L"\u65E5\u672C", { L"shell:AppsFolder\\App" } }, { 5, L"Empty", {} } };
    Setup.Shortcuts = { { 2, L"Work", { L"https://example.com", L"wait 2" } } };
    CHECK(WriteBackup(Path, Setup));
    Backup Read;
    CHECK(ReadBackup(Path, Read));
    CHECK(Read.Displays == Setup.Displays && Read.Folders == Setup.Folders && Read.Shortcuts == Setup.Shortcuts);
    CHECK(Read.Sections[L"Gestures"] == Setup.Sections[L"Gestures"]);
    // Saving again must leave nothing of the old file.
    CHECK(WriteBackup(Path, {}) && ReadBackup(Path, Read) && Read.Displays.empty() && Read.Folders.empty());
    CHECK(!ReadBackup(Folder.Path + L"\\Missing.ini", Read));
}

void SetupsDoNotNameTheUser()
{
    const TestFolder Folder;
    const std::wstring Path = Folder.Path + L"\\Setup.ini";
    wchar_t Profile[MAX_PATH] = L"";
    GetEnvironmentVariableW(L"USERPROFILE", Profile, MAX_PATH);
    Backup Setup;
    Setup.Shortcuts = { { 1, L"Notes", { L"\"" + std::wstring(Profile) + L"\\Notes.txt\"" } } };
    CHECK(WriteBackup(Path, Setup));
    wchar_t Text[MAX_PATH] = L"";
    GetPrivateProfileStringW(L"Shortcut 1", L"Step1", L"", Text, MAX_PATH, Path.c_str());
    CHECK(wcsstr(Text, L"%USERPROFILE%") && !wcsstr(Text, Profile));
    Backup Read;
    CHECK(ReadBackup(Path, Read) && Read.Shortcuts == Setup.Shortcuts);
}

void SetupsDoNotBringCommandsUnasked()
{
    CHECK(!RunsCommand(L"https://example.com") && !RunsCommand(L"shell:AppsFolder\\App") && !RunsCommand(L"wait 3"));
    CHECK(!RunsCommand(L"\"shell:AppsFolder\\App\"") && !RunsCommand(L"https://example.com/a%20b"));
    for (const wchar_t* Step : { L"cmd.exe /c del", L"\"C:\\Tool.exe\"", L"\\\\server\\share\\a.lnk", L"file://server/a", L"shell:Startup", L" https://example.com", L"httpx://a", L"\"shell:AppsFolder\\App\" /c del", L"shell:AppsFolder\\App /c del", L"https://example.com/%USERNAME%", L"https://example.com/C:\\Users" }) CHECK(RunsCommand(Step));
    Backup Setup;
    Setup.Folders = { { 1, L"Mixed", { L"cmd.exe", L"https://example.com" } } };
    Setup.Shortcuts = { { 1, L"Bad", { L"https://example.com", L"cmd.exe" } }, { 2, L"Good", { L"https://example.com" } } };
    CHECK(ListCommands(Setup).size() == 1);
    RemoveCommands(Setup);
    CHECK(Setup.Folders[0].Steps.size() == 1 && Setup.Shortcuts.size() == 1 && Setup.Shortcuts[0].Name == L"Good" && ListCommands(Setup).empty());

    // A picture on another computer is not loaded.
    const TestFolder Folder;
    const std::wstring Path = Folder.Path + L"\\Setup.ini";
    Setup.Shortcuts[0].Icon = L"\\\\server\\share\\a.png";
    Backup Read;
    CHECK(WriteBackup(Path, Setup) && ReadBackup(Path, Read) && Read.Shortcuts[0].Icon.empty());
}

void TrayShowsTheRightSigns()
{
    CHECK(wcscmp(GetNetworkGlyph({}), L"\uF384") == 0 && wcscmp(GetNetworkGlyph({ true, false, 0 }), L"\uE839") == 0);
    CHECK(wcscmp(GetNetworkGlyph({ true, true, 1 }), L"\uE872") == 0 && wcscmp(GetNetworkGlyph({ true, true, 5 }), L"\uE701") == 0);
    CHECK(GetBatteryGlyph(0, false) == L"\uE850" && GetBatteryGlyph(52, true) == L"\uE85F" && GetBatteryGlyph(100, false) == L"\uE83F" && GetBatteryGlyph(100, true) == L"\uEA93");
    CHECK(wcscmp(GetVolumeGlyph(80, true), L"\uE74F") == 0 && wcscmp(GetVolumeGlyph(80, false), L"\uE995") == 0);
}

void PanelsStayBesideTheTaskbar()
{
    const RECT Monitor = { 1000, 0, 3000, 1000 };
    const SIZE Size = { 400, 1000 };
    const auto IsAt = [&](const RECT& Taskbar, DWORD Edge, long Left, long Top)
    {
        const RECT Area = PlacePanelAtCorner(Size, Monitor, Taskbar, Edge);
        return Area.left == Left && Area.top == Top && Area.right - Area.left == Size.cx && Area.bottom - Area.top == Size.cy;
    };
    CHECK(IsAt({ 1000, 0, 1048, 1000 }, 0, 1048, 0) && IsAt({ 2952, 0, 3000, 1000 }, 2, 2552, 0));
    CHECK(IsAt({ 1000, 952, 3000, 1000 }, 3, 2600, -48) && IsAt({ 1000, 0, 3000, 48 }, 1, 2600, 0));
}

void PicturesKeepTheirShape()
{
    const auto IsAt = [](const RECT& Area, long Left, long Top, long Right, long Bottom) { return Area.left == Left && Area.top == Top && Area.right == Right && Area.bottom == Bottom; };
    CHECK(IsAt(FitPicture({ 400, 200 }, { 0, 0, 200, 200 }), 0, 50, 200, 150));
    CHECK(IsAt(FitPicture({ 200, 800 }, { 10, 10, 210, 210 }), 85, 10, 135, 210));
    CHECK(IsAt(FitPicture({ 100, 50 }, { 0, 0, 200, 200 }), 50, 75, 150, 125));
}

void HelpersBelongToTheirProgram()
{
    const std::wstring Steam = L"C:\\Program Files (x86)\\Steam\\steam.exe";
    CHECK(IsHelperProgram(Steam, L"c:\\program files (x86)\\steam\\bin\\cef\\cef.win64\\steamwebhelper.exe"));
    CHECK(!IsHelperProgram(Steam, L"C:\\Program Files (x86)\\Steam\\steamapps\\common\\Game\\Game.exe"));
    CHECK(!IsHelperProgram(Steam, L"C:\\Other\\steamwebhelper.exe"));
    CHECK(!IsHelperProgram(L"C:\\Tools\\a.exe", L"C:\\Tools\\abc.exe"));
    CHECK(!IsHelperProgram(L"", L"C:\\Tools\\abc.exe"));
}

// The numbers come from the previews of Windows for windows of these sizes.
void PreviewsMatchWindows()
{
    const PreviewLayout Side = LayoutPreview({ { 586, 393 }, { 1986, 293 }, { 286, 1193 }, { 1586, 993 } }, true, 1400);
    CHECK(Side.Panel.cx == 216 && Side.Cards.size() == 4 && Side.Pictures.size() == 4);
    CHECK(Side.Cards[0].bottom == 158 && Side.Cards[1].top == 158 && Side.Pictures[0].top == 40 && Side.Pictures[0].bottom == 150);
    CHECK(Side.Pictures[1].left == 8 && Side.Pictures[1].right == 208);
    const PreviewLayout Narrow = LayoutPreview({ { 286, 1193 } }, true, 1400);
    CHECK(Narrow.Panel.cx == 100 && Narrow.Panel.cy == 158);
    const PreviewLayout Flat = LayoutPreview({ { 586, 393 }, { 286, 1193 } }, false, 1400);
    CHECK(Flat.Panel.cy == 158 && Flat.Cards[1].left == Flat.Cards[0].right && Flat.Cards[1].right - Flat.Cards[1].left == 100);
    const PreviewLayout Titles = LayoutPreview(std::vector<SIZE>(12, { 586, 393 }), true, 1400);
    CHECK(Titles.Pictures.empty() && Titles.Cards.size() == 12 && Titles.Panel.cy == 480);
}

void ShelfPartsFollowTheLine()
{
    const std::vector<RECT> Side = GetShelfParts({ 48, 9 + 2 * 40 }, true, 40);
    CHECK(Side.size() == 2 && Side[0].top == 9 && Side[1].bottom == 89 && Side[1].right == 48);
    const std::vector<RECT> Flat = GetShelfParts({ 9 + 44, 48 }, false, 44);
    CHECK(Flat.size() == 1 && Flat[0].left == 9 && Flat[0].right == 53);
    CHECK(GetShelfParts({ 48, 48 }, true, 0).empty());
}

void VolumeStaysInRange()
{
    CHECK(GetNextVolume(50, 1) == 52 && GetNextVolume(50, -3) == 44);
    CHECK(GetNextVolume(99, 1) == 100 && GetNextVolume(1, -1) == 0);
}

void MediaTimesAreReadable()
{
    CHECK(FormatMediaTime(0) == L"0:00" && FormatMediaTime(187.9) == L"3:07" && FormatMediaTime(3765) == L"1:02:45" && FormatMediaTime(-5) == L"0:00");
    MediaState State;
    State.Position = 10;
    State.Length = 20;
    State.Time = 1000;
    CHECK(GetMediaPosition(State, 6000) == 10);
    State.Playing = true;
    CHECK(GetMediaPosition(State, 6000) == 15 && GetMediaPosition(State, 60000) == 20);
}

void FolderButtonsAreRecognized()
{
    CHECK(ReadFolderArgument(L"--folder 7") == 7);
    CHECK(ReadFolderArgument(L"--shortcut 7") == ShortcutButton + 7);
    CHECK(GetFolderAppId(ShortcutButton + 7) != GetFolderAppId(7));
    CHECK(ReadFolderArgument(L"--background") == 0);
    CHECK(ReadFolderArgument(L"--folder x") == 0);
    CHECK(ReadFolderArgument(L"--folder 5000") == 0);
    CHECK(ReadFolderLink(L"C:\\Missing.lnk") == 0);
}

void FolderIconsShowTheirItems()
{
    const std::vector<DWORD> Red(ItemIconSize * ItemIconSize, 0xFFFF0000);
    const std::vector<DWORD> Icon = DrawFolderIcon({ Red }, 32, { RGB(128, 128, 128), 0.4, RGB(0, 0, 255) });
    CHECK(Icon.size() == 32 * 32);
    // The corner is round, the first item is at the top left and the last place is empty.
    CHECK(Icon[0] == 0);
    CHECK(Icon[10 * 32 + 10] == 0xFFFF0000);
    CHECK((Icon[22 * 32 + 22] >> 24) > 90 && (Icon[22 * 32 + 22] >> 24) < 115);
}

void ShortcutsRememberWhereTheyShow()
{
    const TestFolder Folder;
    ShortcutStore Store;
    Store.Open(Folder.Path + L"\\Shortcuts.ini");
    const Shortcut Usual = { 1, L"Usual", { L"notepad.exe" } };
    const Shortcut Placed = { 2, L"Placed", { L"notepad.exe" }, L"C:\\Icons\\My icon.png", false, true };
    Store.Save(Usual);
    Store.Save(Placed);
    CHECK((Store.Read() == std::vector<Shortcut>{ Usual, Placed }));
    // Choices that go back to the usual ones must not stay behind.
    Store.Save({ 2, L"Placed", { L"notepad.exe" } });
    CHECK(Store.Read()[1].InMenu && !Store.Read()[1].OnTaskbar && Store.Read()[1].Icon.empty());
}

void WebsitesNameTheirIcons()
{
    CHECK(FindIconAddress("<html><link rel=stylesheet href=a.css></html>").empty());
    CHECK(FindIconAddress("<link rel=\"shortcut icon\" href='/small.ico'>") == "/small.ico");
    CHECK(FindIconAddress("<LINK REL=\"icon\" HREF=\"/A.png?x=1&amp;y=2\" SIZES=\"96x96\"><link rel=icon href=/b.png sizes=32x32>") == "/A.png?x=1&y=2");
    CHECK(FindIconAddress("<link rel=icon sizes=192x192 href=/logo.svg><link rel=apple-touch-icon href=/touch.png>") == "/touch.png");
    CHECK(FindIconAddress("<link rel=\"mask-icon\" href=\"/mask.png\"><link rel=icon data-href=/wrong.png href=/right.png>") == "/right.png");
}

void SiteIconsGetRoundCorners()
{
    std::vector<DWORD> Full(32 * 32, 0xFF336699);
    RoundCorners(Full, 32);
    CHECK(Full[0] == 0 && Full[16 * 32 + 16] == 0xFF336699);
    // A picture with its own shape stays as it is.
    std::vector<DWORD> Shaped(32 * 32, 0xFF336699);
    Shaped[0] = 0;
    const std::vector<DWORD> Before = Shaped;
    RoundCorners(Shaped, 32);
    CHECK(Shaped == Before);
    CHECK(DrawSymbolIcon(L"\uE756", 24, RGB(0, 90, 160)).size() == 24 * 24);
}

void IconsAreReadyToDraw()
{
    // Raw colors get their opacity applied. Colors that have it already stay the same.
    std::vector<DWORD> Raw = { 0x80FFFFFF, 0x00FFFFFF, 0xFF102030 };
    PrepareIcon(Raw);
    CHECK((Raw == std::vector<DWORD>{ 0x80808080, 0, 0xFF102030 }));
    std::vector<DWORD> Prepared = { 0x80402010, 0xFF102030 };
    PrepareIcon(Prepared);
    CHECK((Prepared == std::vector<DWORD>{ 0x80402010, 0xFF102030 }));
    std::vector<DWORD> Old = { 0x00102030 };
    PrepareIcon(Old);
    CHECK(Old[0] == 0xFF102030);
}

void FoldersSlideOutFromTheTaskbar()
{
    const RECT Monitor = { 2560, 0, 5120, 1440 };
    const RECT Taskbar = { 5072, 0, 5120, 1440 };
    const RECT Area = { 4760, 600, 5060, 800 };
    const POINT Start = GetSlideStart(Area, Taskbar, Monitor, 2, true);
    CHECK(Start.x == 5072 && Start.y == 600);
    const POINT Near = GetSlideStart(Area, Taskbar, Monitor, 2, false);
    CHECK(Near.x == 4820 && Near.y == 600);
    const POINT Below = GetSlideStart({ 3000, 1180, 3300, 1380 }, { 2560, 1392, 5120, 1440 }, Monitor, 3, true);
    CHECK(Below.x == 3000 && Below.y == 1392);
    CHECK(GetSlideProgress(0, false) == 0 && GetSlideProgress(2, false) == 1);
    CHECK(GetSlideProgress(0.5, false) > 0.9 && GetSlideProgress(0.5, true) < 0.3);
}

void OuterEdgesFaceAwayFromTheMiddle()
{
    const RECT Left = { 0, 0, 2560, 1440 };
    const RECT Right = { 2560, 0, 5120, 1440 };
    CHECK((GetOuterEdges({ Left, Right }) == std::vector<DWORD>{ 0, 2 }));
    const RECT Above = { 0, -1440, 2560, 0 };
    CHECK((GetOuterEdges({ Above, Left }) == std::vector<DWORD>{ 1, 3 }));
    CHECK((GetOuterEdges({ Left }) == std::vector<DWORD>{ 3 }));
}

void MovedWindowsStayOnTheDisplay()
{
    const RECT From = { 0, 0, 2000, 1000 };
    const RECT To = { 2000, 0, 3000, 500 };
    CHECK(IsSame(MoveToDisplay({ 0, 0, 400, 300 }, From, To), 2000, 0, 2400, 300));
    CHECK(IsSame(MoveToDisplay({ 1600, 700, 2000, 1000 }, From, To), 2600, 200, 3000, 500));
    CHECK(IsSame(MoveToDisplay({ 0, 0, 2000, 1000 }, From, To), 2000, 0, 3000, 500));
}

// Draws a light on a bottom taskbar and returns how strong each pixel is.
std::vector<int> DrawTestLight(const LightStyle& Look, double Level)
{
    std::vector<DWORD> Pixels(200 * 48);
    DrawLight({ Pixels.data(), 200, 48, 1, 3 }, Level, Look);
    std::vector<int> Strengths;
    for (const DWORD Pixel : Pixels) Strengths.push_back(static_cast<int>(Pixel >> 24));
    return Strengths;
}

void LightsFollowTheirOptions()
{
    LightStyle Look;
    Look.Paint = PaintCustom;
    Look.Custom = RGB(255, 0, 0);
    const auto At = [](const std::vector<int>& Picture, int X, int Y) { return Picture[static_cast<size_t>(Y) * 200 + X]; };

    // The lowest intensity is a soft line without a glow.
    Look.Intensity = 0;
    const std::vector<int> Soft = DrawTestLight(Look, 0.5);
    CHECK(At(Soft, 50, 1) > 60 && At(Soft, 50, 1) < 120 && At(Soft, 50, 2) == 0);
    CHECK(At(Soft, 150, 1) > 0 && At(Soft, 150, 1) < At(Soft, 50, 1));

    Look.Intensity = 100;
    const std::vector<int> Strong = DrawTestLight(Look, 1);
    CHECK(At(Strong, 100, 0) > 230 && At(Strong, 100, 4) > 100 && At(Strong, 100, 40) == 0);

    Look.Side = SideScreen;
    CHECK(At(DrawTestLight(Look, 1), 100, 47) > 230 && At(DrawTestLight(Look, 1), 100, 0) == 0);
}

struct Test
{
    const char* Name;
    void (*Run)();
};
void FailedStartsLowerTheLevel()
{
    StartRecord Record = {};
    for (const DWORD Level : { StartFull, StartFull, StartReduced, StartReduced, StartOff, StartOff })
    {
        Record = BeginStart(Record, 7);
        CHECK(Record.Level == Level);
    }
    // A Windows update gets a new chance.
    CHECK(GetStartLevel(Record, 7) == StartOff);
    CHECK(GetStartLevel(Record, 8) == StartFull);
    CHECK(BeginStart(Record, 8).Level == StartFull);
}

void GoodStartsKeepTheLevel()
{
    StartRecord Record = {};
    for (int Start = 0; Start < 10; Start++)
    {
        Record = BeginStart(Record, 7);
        Record.Starts = 0;
    }
    CHECK(Record.Level == StartFull);
}

SharedState CreateState()
{
    SharedState State = {};
    State.Version = SharedVersion;
    State.Enabled = TRUE;
    State.MonitorCount = 2;
    wcscpy_s(State.Monitors[0].DeviceId, L"First");
    wcscpy_s(State.Monitors[1].DeviceId, L"Second");
    State.Monitors[1].Values[SettingEdge] = ABE_RIGHT;
    return State;
}

void SavedSettingsAreReadBack()
{
    const TestFolder Folder;
    const std::wstring Path = GetSavedStatePath(Folder.Path);
    SharedState Read = {};
    CHECK(!ReadState(Path, Read));
    CHECK(SaveState(Path, CreateState()));
    CHECK(ReadState(Path, Read) && HasSameSettings(Read, CreateState()));

    // One changed byte makes the file useless.
    HANDLE File = CreateFileW(Path.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    SetFilePointer(File, 100, nullptr, FILE_BEGIN);
    DWORD Written;
    WriteFile(File, "x", 1, &Written, nullptr);
    CloseHandle(File);
    CHECK(!ReadState(Path, Read));
    DeleteFileW(Path.c_str());
}

void OnlyRealChangesRebuildTheTaskbars()
{
    const SharedState First = CreateState();
    SharedState Second = First;
    std::swap(Second.Monitors[0], Second.Monitors[1]);
    CHECK(HasSameSettings(First, Second));
    Second.Monitors[0].Values[SettingEdge] = ABE_TOP;
    CHECK(!HasSameSettings(First, Second));
    Second = First;
    Second.Enabled = FALSE;
    CHECK(!HasSameSettings(First, Second));
}

void TheDisplayOfATaskbarIsFoundAnywhere()
{
    const auto IsMonitor = [](HMONITOR Monitor) { return Monitor == reinterpret_cast<HMONITOR>(0x10001) || Monitor == reinterpret_cast<HMONITOR>(0x10003); };
    const ULONG_PTR One[] = { 0x7FF612345678, 0, 5, 0x10003, 0x10003 };
    const ULONG_PTR Two[] = { 0x10001, 0x10003 };
    const ULONG_PTR None[] = { 1, 2 };
    CHECK(FindMonitorSlot(One, 5, IsMonitor) == 3);
    CHECK(FindMonitorSlot(Two, 2, IsMonitor) == 2);
    CHECK(FindMonitorSlot(None, 2, IsMonitor) == 2);
}

void DownloadsWaitLongerEachTime()
{
    CHECK(GetRetryMinutes(1) == 1);
    CHECK(GetRetryMinutes(2) == 5);
    CHECK(GetRetryMinutes(50) == 360);
}

#define TEST(Name) { #Name, Name }

const Test Tests[] = {
    TEST(DropsOnTheNearestEdge),
    TEST(DropsInsideTheMonitorWhenThePointerLeavesIt),
    TEST(PreviewCoversTheChosenEdge),
    TEST(DesktopCornerIsAtTheFarEnd),
    TEST(SettingsAreKeptPerDisplay),
    TEST(DamagedValuesAreIgnored),
    TEST(OptionsAreOnUntilTheUserTurnsThemOff),
    TEST(ChangesToTheFileShowUp),
    TEST(EveryDisplayWithSettingsIsListedOnce),
    TEST(WindowsVersionsWithoutAMovableTaskbarAreRefused),
    TEST(WindowsVersionsWithAMovableTaskbarAreAccepted),
    TEST(EveryRefusalIsExplained),
    TEST(ThisWindowsHasABuildNumber),
    TEST(RepeatedCrashesStopTheApp),
    TEST(RareRestartsDoNotStopTheApp),
    TEST(FailedStartsLowerTheLevel),
    TEST(GoodStartsKeepTheLevel),
    TEST(SavedSettingsAreReadBack),
    TEST(OnlyRealChangesRebuildTheTaskbars),
    TEST(TheDisplayOfATaskbarIsFoundAnywhere),
    TEST(DownloadsWaitLongerEachTime),
    TEST(ClosingTaskbarsKeepTheirValues),
    TEST(OtherTaskbarsReadCurrentValues),
    TEST(StartOpensNextToTheTaskbar),
    TEST(StartIsMirroredForRightToLeftLanguages),
    TEST(LocationsAreUsedOnlyForTheExactModule),
    TEST(AnUnknownWindowsBuildHasNoSavedLocations),
    TEST(ShortcutsKeepTheirText),
    TEST(IncompleteShortcutsAreNotSaved),
    TEST(StepsAreSplitIntoProgramAndArguments),
    TEST(StepsAreDescribedInPlainWords),
    TEST(WebAddressesAreCompleted),
    TEST(WaitStepsAreRecognized),
    TEST(HiddenTaskbarsShowAtTheEdge),
    TEST(HiddenTaskbarsGiveTheirSpaceToWindows),
    TEST(TheStatusStripUsesOnlyFreeSpace),
    TEST(FoldersOpenBesideTheirTile),
    TEST(FoldersFitTheirDisplay),
    TEST(FolderGridsStayCompact),
    TEST(NewFoldersCanBeEmpty),
    TEST(SetupsKeepEverything),
    TEST(SetupsDoNotNameTheUser),
    TEST(SetupsDoNotBringCommandsUnasked),
    TEST(VolumeStaysInRange),
    TEST(ShelfPartsFollowTheLine),
    TEST(PreviewsMatchWindows),
    TEST(HelpersBelongToTheirProgram),
    TEST(PicturesKeepTheirShape),
    TEST(TrayShowsTheRightSigns),
    TEST(PanelsStayBesideTheTaskbar),
    TEST(MediaTimesAreReadable),
    TEST(FolderButtonsAreRecognized),
    TEST(FolderIconsShowTheirItems),
    TEST(IconsAreReadyToDraw),
    TEST(ShortcutsRememberWhereTheyShow),
    TEST(WebsitesNameTheirIcons),
    TEST(SiteIconsGetRoundCorners),
    TEST(FoldersSlideOutFromTheTaskbar),
    TEST(OuterEdgesFaceAwayFromTheMiddle),
    TEST(MovedWindowsStayOnTheDisplay),
    TEST(LightsFollowTheirOptions),
};
}

int main()
{
    int FailedTests = 0;
    for (const Test& Entry : Tests)
    {
        const int Before = Failures;
        Entry.Run();
        const bool Passed = Failures == Before;
        FailedTests += !Passed;
        printf("%s %s\n", Passed ? "ok    " : "FAILED", Entry.Name);
    }
    printf("%d of %d tests passed\n", static_cast<int>(std::size(Tests)) - FailedTests, static_cast<int>(std::size(Tests)));
    return FailedTests ? 1 : 0;
}
