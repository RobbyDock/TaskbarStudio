#include "TaskbarMenu.h"
#include "MenuState.h"
#include <shellapi.h>
#undef GetCurrentTime
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.UI.Xaml.h>
#include <winrt/Windows.UI.Xaml.Controls.h>
#include <winrt/Windows.UI.Xaml.Controls.Primitives.h>
#include <winrt/Windows.UI.Xaml.Media.h>
#include <MinHook.h>
#include <memory>

using namespace winrt::Windows::UI::Xaml;
using namespace winrt::Windows::UI::Xaml::Controls;

namespace
{
using MenuItems = winrt::Windows::Foundation::Collections::IVector<MenuFlyoutItemBase>;
using ShowMenuFunction = void (*)(const FrameworkElement&, const void*, const void*, ULONGLONG);

constexpr wchar_t OwnTag[] = L"TaskbarStudio";
const wchar_t* const EdgeNames[] = { L"Left", L"Top", L"Right", L"Bottom" };

ShowMenuFunction OriginalShowMenu;
bool (*ReadCurrentEdge)(HMONITOR, DWORD&);
bool MenuInstalled;

HMONITOR GetTaskbarMonitor(HWND Window)
{
    Window = GetAncestor(Window, GA_ROOT);
    wchar_t Name[64] = L"";
    GetClassNameW(Window, Name, ARRAYSIZE(Name));
    if (wcscmp(Name, L"Shell_TrayWnd") != 0 && wcscmp(Name, L"Shell_SecondaryTrayWnd") != 0) return nullptr;
    return MonitorFromWindow(Window, MONITOR_DEFAULTTONEAREST);
}

void SendRequest(HMONITOR Monitor, LPARAM Request)
{
    static const UINT RequestMessage = RegisterWindowMessageW(RequestMessageName);
    HWND App = FindWindowW(AppWindowClassName, nullptr);
    if (!App) return;
    DWORD Process = 0;
    GetWindowThreadProcessId(App, &Process);
    AllowSetForegroundWindow(Process);
    PostMessageW(App, RequestMessage, reinterpret_cast<WPARAM>(Monitor), Request);
}

FontIcon CreateIcon(const wchar_t* Glyph)
{
    FontIcon Icon;
    Icon.FontFamily(Media::FontFamily(L"Segoe Fluent Icons"));
    Icon.Glyph(Glyph);
    return Icon;
}

// Adds the items that the user chose in the app.
void AddUserItems(const MenuState& State, HMONITOR Monitor, const MenuItems& Items, uint32_t& Index)
{
    DWORD Display = 0;
    while (Display < State.MonitorCount && State.Monitors[Display] != reinterpret_cast<ULONGLONG>(Monitor)) Display++;
    for (DWORD Entry = 0; Entry < State.ItemCount; Entry++)
    {
        const MenuEntry& Source = State.Items[Entry];
        MenuFlyoutItem Item{ nullptr };
        if (Source.Toggle)
        {
            ToggleMenuFlyoutItem Toggle;
            Toggle.IsChecked(Display < State.MonitorCount && (Source.Checked >> Display) & 1);
            Item = Toggle;
        }
        else Item = MenuFlyoutItem();
        Item.Text(Source.Text);
        Item.Icon(CreateIcon(Source.Glyph));
        Item.Click([Monitor, Id = Source.Id](const auto&, const auto&) { SendRequest(Monitor, RequestMenuItem + Id); });
        Items.InsertAt(Index++, Item);
    }
    if (State.ItemCount) Items.InsertAt(Index++, MenuFlyoutSeparator());
}

// Follows the New menu of File Explorer.
MenuFlyoutSubItem CreateNewMenu(HMONITOR Monitor)
{
    MenuFlyoutSubItem Menu;
    Menu.Text(L"New");
    Menu.Icon(CreateIcon(L"\uE710"));
    const auto Add = [&](const wchar_t* Text, const wchar_t* Glyph, LPARAM Request)
    {
        MenuFlyoutItem Item;
        Item.Text(Text);
        Item.Icon(CreateIcon(Glyph));
        Item.Click([Monitor, Request](const auto&, const auto&) { SendRequest(Monitor, Request); });
        Menu.Items().Append(Item);
    };
    Add(L"Taskbar folder", L"\uF0E2", RequestNewFolder);
    Add(L"Shortcut", L"\uE8A7", RequestNewShortcut);
    return Menu;
}

// The settings item of Windows opens the app instead. The app has a link to the page of Windows.
void ReplaceSettingsItem(const MenuItems& Items, uint32_t Index, HMONITOR Monitor)
{
    const auto Original = Items.GetAt(Index).try_as<MenuFlyoutItem>();
    if (!Original) return;
    MenuFlyoutItem Item;
    Item.Text(Original.Text());
    Item.Icon(CreateIcon(L"\uE713"));
    Item.Click([Monitor](const auto&, const auto&) { SendRequest(Monitor, RequestOpenSettings); });
    Items.SetAt(Index, Item);
}

void AddItems(const MenuItems& Items)
{
    if (!FindWindowW(AppWindowClassName, nullptr)) return;

    // The keyboard can open the menu too, so the cursor may be elsewhere.
    POINT Cursor;
    GetCursorPos(&Cursor);
    HMONITOR Monitor = GetTaskbarMonitor(WindowFromPoint(Cursor));
    if (!Monitor) Monitor = GetTaskbarMonitor(GetForegroundWindow());
    DWORD Current;
    if (!Monitor || !ReadCurrentEdge(Monitor, Current)) return;

    const auto State = std::make_unique<MenuState>();
    const bool HasState = ReadMenuState(*State);
    const bool Locked = HasState && State->Locked;

    MenuFlyoutSubItem Position;
    Position.Text(L"Taskbar position");
    Position.Tag(winrt::box_value(OwnTag));
    Position.Icon(CreateIcon(Current == ABE_LEFT ? L"\uE90C" : Current == ABE_RIGHT ? L"\uE90D" : L"\uE90E"));
    for (DWORD Edge = 0; Edge < ARRAYSIZE(EdgeNames); Edge++)
    {
        ToggleMenuFlyoutItem Item;
        Item.Text(EdgeNames[Edge]);
        Item.IsChecked(Edge == Current);
        Item.IsEnabled(!Locked);
        Item.Click([Monitor, Edge](const auto&, const auto&) { SendRequest(Monitor, static_cast<LPARAM>(Edge)); });
        Position.Items().Append(Item);
    }
    if (HasState)
    {
        Position.Items().Append(MenuFlyoutSeparator());
        ToggleMenuFlyoutItem Lock;
        Lock.Text(L"Lock the taskbars");
        Lock.IsChecked(Locked);
        Lock.Click([Monitor](const auto&, const auto&) { SendRequest(Monitor, RequestToggleLock); });
        Position.Items().Append(Lock);
    }

    // Goes just above the settings item, which comes last.
    uint32_t Index = Items.Size() ? Items.Size() - 1 : 0;
    if (HasState) AddUserItems(*State, Monitor, Items, Index);
    Items.InsertAt(Index++, CreateNewMenu(Monitor));
    Items.InsertAt(Index++, Position);
    if (Index < Items.Size()) ReplaceSettingsItem(Items, Index, Monitor);
}

bool HasOwnItems(const MenuItems& Items)
{
    for (const MenuFlyoutItemBase& Item : Items) if (winrt::unbox_value_or<winrt::hstring>(Item.Tag(), L"") == OwnTag) return true;
    return false;
}

// Windows has more than one way to show the menu, so this looks for the menu that is open afterwards.
void ShowMenuHook(const FrameworkElement& Element, const void* Settings, const void* Arguments, ULONGLONG Context)
{
    OriginalShowMenu(Element, Settings, Arguments, Context);
    try
    {
        for (const Primitives::Popup& Popup : Media::VisualTreeHelper::GetOpenPopupsForXamlRoot(Element.XamlRoot()))
        {
            const auto Presenter = Popup.Child().try_as<MenuFlyoutPresenter>();
            const auto Items = Presenter ? Presenter.ItemsSource().try_as<MenuItems>() : nullptr;
            if (Items && !HasOwnItems(Items)) AddItems(Items);
        }
    }
    catch (...) {}
}
}

bool InstallTaskbarMenu(const ModuleOffsets& Offsets, bool (*ReadEdge)(HMONITOR, DWORD&))
{
    if (MenuInstalled) return true;
    BYTE* Base = FindMatchingModule(L"Taskbar.View.dll", Offsets, ViewFunctionCount);
    if (!Base) return false;

    ReadCurrentEdge = ReadEdge;
    void* Menu = Base + Offsets.Functions[ShowTaskbarMenu];
    if (MH_CreateHook(Menu, reinterpret_cast<void*>(ShowMenuHook), reinterpret_cast<void**>(&OriginalShowMenu)) == MH_OK && MH_EnableHook(Menu) == MH_OK)
    {
        MenuInstalled = true;
        return true;
    }
    MH_RemoveHook(Menu);
    return false;
}
