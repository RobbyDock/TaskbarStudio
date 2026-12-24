// The window of a taskbar folder. It uses the same material and controls as the panels of Windows.
#include "XamlHost.h"
#include "FolderWindow.h"
#include "Flyout.h"
#include "WindowPreview.h"
#include "DropTarget.h"
#include "FolderApps.h"
#include "FolderPlacement.h"
#include "Slide.h"
#include "StepIcon.h"
#include "TaskbarWindows.h"
#include "Theme.h"
#include <dwmapi.h>
#include <shobjidl.h>
#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <thread>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.h>
#include <winrt/Windows.UI.Input.h>
#include <winrt/Windows.UI.Text.h>
#include <winrt/Windows.UI.Xaml.Automation.h>
#include <winrt/Windows.UI.Xaml.Controls.h>
#include <winrt/Windows.UI.Xaml.Controls.Primitives.h>
#include <winrt/Windows.UI.Xaml.Input.h>
#include <winrt/Windows.UI.Xaml.Markup.h>
#include <winrt/Windows.UI.Xaml.Media.h>
#include <winrt/Windows.UI.Xaml.Media.Animation.h>
#include <winrt/Windows.UI.Xaml.Media.Imaging.h>

using namespace winrt::Windows::UI::Xaml;
using namespace winrt::Windows::UI::Xaml::Controls;
using XamlObject = winrt::Windows::Foundation::IInspectable;
using winrt::Windows::Foundation::Point;
using winrt::Windows::System::VirtualKey;
using winrt::Windows::UI::Color;

namespace
{
constexpr UINT CloseMessage = WM_APP;
constexpr UINT ShowMessage = WM_APP + 1;
constexpr UINT DropMessage = WM_APP + 2;
constexpr UINT SlideMessage = WM_APP + 3;
constexpr UINT AppsMessage = WM_APP + 4;
constexpr UINT FocusMessage = WM_APP + 5;
constexpr UINT_PTR SaveTimer = 1;
constexpr UINT SaveDelay = 150;
constexpr ULONGLONG AppsLifetime = 60000;
constexpr int CellWidth = 96;
constexpr int CellHeight = 84;
// The icons are as large as the pinned apps in Start.
constexpr int IconSize = 32;
constexpr int LabelHeight = 16;
constexpr double MarkSize = 6;
constexpr double WideMarkSize = 16;
constexpr int ListIconSize = 24;
constexpr int Padding = 12;
constexpr int HeaderHeight = 36;
constexpr int HintHeight = 44;
// Room for the name and the buttons above a folder with only a few items.
constexpr int ShortestWidth = 264;
constexpr int EmptyHeight = 168;
constexpr int Distance = 12;
constexpr int AppsWidth = 320;
constexpr int AppsHeight = 440;
constexpr double DragDistance = 6;
constexpr ULONGLONG ReopenDelay = 1500;

enum class FolderView { Items, Apps };

// Something that the user can add. Typed text has a glyph and apps have an icon.
struct Choice
{
    std::wstring Name;
    std::wstring Step;
    const wchar_t* Glyph;
};

// Never deleted, because XAML can't shut down early.
struct FolderContent
{
    Hosting::DesktopWindowXamlSource Source{ nullptr };
    TextBox Title{ nullptr };
    TextBox Search{ nullptr };
    ListView List{ nullptr };
    std::vector<Button> Cells;
    // Shows below each item if its app is running.
    std::vector<Border> Marks;
    std::map<std::wstring, Media::ImageSource> Icons;
};

HWND FolderWindow;
HWND Island;
FolderContent* Host;
FolderHandlers Handlers;
Shortcut Folder;
FolderPlace Place;
int ContentHeight;
bool Placed;
FolderView ShownView;
bool Dragging;
bool Busy;
int OpenId;
int ClosedId;
ULONGLONG OpenTime;
ULONGLONG CloseTime;
std::vector<InstalledApp> Apps;
ULONGLONG AppsTime;
bool SavePending;
std::vector<Choice> Choices;

SlidingWindow Slide;

Button MovedCell{ nullptr };
Point MoveStart;
size_t MoveFrom;
size_t MoveTo;
bool Moving;

Media::SolidColorBrush Fill(const Color& Value) { return Media::SolidColorBrush(Value); }
Color GetTextColor(uint8_t Opacity) { return IsLightTheme() ? Color{ Opacity, 0, 0, 0 } : Color{ Opacity, 255, 255, 255 }; }

Color GetSystemColor(int Index)
{
    const COLORREF Value = GetSysColor(Index);
    return { 255, GetRValue(Value), GetGValue(Value), GetBValue(Value) };
}

// Fills in the theme colors. Parsing a style is slow, so they are shared.
XamlObject LoadXaml(std::wstring Text)
{
    static auto& Kept = *new std::map<std::wstring, XamlObject>();
    const std::pair<const wchar_t*, const wchar_t*> Names[] = {
        { L"{Over}", IsLightTheme() ? L"#000000" : L"#FFFFFF" },
        { L"{Text}", IsLightTheme() ? L"#E4000000" : L"#FFFFFFFF" },
        { L"{Plate}", IsLightTheme() ? L"#80FFFFFF" : L"#14FFFFFF" },
        { L"{PlateEdge}", IsLightTheme() ? L"#12000000" : L"#0FFFFFFF" },
        { L"{Popup}", IsLightTheme() ? L"#FFF9F9F9" : L"#FF2C2C2C" },
        { L"{Border}", IsLightTheme() ? L"#24000000" : L"#30FFFFFF" },
    };
    for (const auto& [Name, Value] : Names)
    {
        for (size_t At = Text.find(Name); At != std::wstring::npos; At = Text.find(Name, At)) Text.replace(At, wcslen(Name), Value);
    }
    if (const auto Known = Kept.find(Text); Known != Kept.end()) return Known->second;
    const std::wstring Key = Text;
    Text.insert(Text.find_first_of(L" >"), LR"( xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation" xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml")");
    return Kept.emplace(Key, Markup::XamlReader::Load(Text)).first->second;
}

constexpr wchar_t HoverStates[] = LR"(<VisualStateManager.VisualStateGroups><VisualStateGroup x:Name="CommonStates">
 <VisualState x:Name="Normal"/>
 <VisualState x:Name="PointerOver"><VisualState.Setters><Setter Target="Over.Opacity" Value="0.09"/></VisualState.Setters></VisualState>
 <VisualState x:Name="Pressed"><VisualState.Setters><Setter Target="Over.Opacity" Value="0.05"/><Setter Target="Content.Opacity" Value="0.7"/></VisualState.Setters></VisualState>
</VisualStateGroup></VisualStateManager.VisualStateGroups>)";

Style CreateButtonStyle()
{
    return LoadXaml(std::wstring(LR"(<Style TargetType="Button"><Setter Property="UseSystemFocusVisuals" Value="True"/><Setter Property="Background" Value="Transparent"/>
 <Setter Property="Template"><Setter.Value><ControlTemplate TargetType="Button"><Grid Background="Transparent">)") + HoverStates + LR"(
  <Border Background="{TemplateBinding Background}" CornerRadius="4"/>
  <Border x:Name="Over" CornerRadius="4" Opacity="0" Background="{Over}"/>
  <ContentPresenter x:Name="Content" Content="{TemplateBinding Content}" HorizontalAlignment="Center" VerticalAlignment="Center"/>
 </Grid></ControlTemplate></Setter.Value></Setter></Style>)").as<Style>();
}

// Items have a gap between their plates and give way when pressed, like the apps in Start.
Style CreateCellStyle()
{
    return LoadXaml(LR"(<Style TargetType="Button"><Setter Property="UseSystemFocusVisuals" Value="True"/><Setter Property="FocusVisualMargin" Value="3"/><Setter Property="CornerRadius" Value="6"/>
 <Setter Property="Template"><Setter.Value><ControlTemplate TargetType="Button"><Grid Background="Transparent">
  <VisualStateManager.VisualStateGroups><VisualStateGroup x:Name="CommonStates">
   <VisualState x:Name="Normal"><Storyboard><DoubleAnimation Storyboard.TargetName="Over" Storyboard.TargetProperty="Opacity" To="0" Duration="0:0:0.12"/>
    <DoubleAnimation Storyboard.TargetName="Zoom" Storyboard.TargetProperty="ScaleX" To="1" Duration="0:0:0.12"/><DoubleAnimation Storyboard.TargetName="Zoom" Storyboard.TargetProperty="ScaleY" To="1" Duration="0:0:0.12"/></Storyboard></VisualState>
   <VisualState x:Name="PointerOver"><Storyboard><DoubleAnimation Storyboard.TargetName="Over" Storyboard.TargetProperty="Opacity" To="1" Duration="0:0:0.08"/>
    <DoubleAnimation Storyboard.TargetName="Zoom" Storyboard.TargetProperty="ScaleX" To="1" Duration="0:0:0.12"/><DoubleAnimation Storyboard.TargetName="Zoom" Storyboard.TargetProperty="ScaleY" To="1" Duration="0:0:0.12"/></Storyboard></VisualState>
   <VisualState x:Name="Pressed"><Storyboard><DoubleAnimation Storyboard.TargetName="Over" Storyboard.TargetProperty="Opacity" To="0.6" Duration="0:0:0.05"/>
    <DoubleAnimation Storyboard.TargetName="Zoom" Storyboard.TargetProperty="ScaleX" To="0.92" Duration="0:0:0.08"/><DoubleAnimation Storyboard.TargetName="Zoom" Storyboard.TargetProperty="ScaleY" To="0.92" Duration="0:0:0.08"/></Storyboard></VisualState>
  </VisualStateGroup></VisualStateManager.VisualStateGroups>
  <Border x:Name="Over" Margin="2" CornerRadius="6" Opacity="0" Background="{Plate}" BorderBrush="{PlateEdge}" BorderThickness="1"/>
  <ContentPresenter x:Name="Content" Content="{TemplateBinding Content}" RenderTransformOrigin="0.5,0.5"><ContentPresenter.RenderTransform><ScaleTransform x:Name="Zoom"/></ContentPresenter.RenderTransform></ContentPresenter>
 </Grid></ControlTemplate></Setter.Value></Setter></Style>)").as<Style>();
}

Style CreateListItemStyle()
{
    return LoadXaml(std::wstring(LR"(<Style TargetType="ListViewItem"><Setter Property="UseSystemFocusVisuals" Value="True"/><Setter Property="MinHeight" Value="40"/>
 <Setter Property="Template"><Setter.Value><ControlTemplate TargetType="ListViewItem"><Grid Background="Transparent">)") + HoverStates + LR"(
  <Border x:Name="Over" CornerRadius="4" Opacity="0" Background="{Over}"/>
  <ContentPresenter x:Name="Content" Content="{TemplateBinding Content}" ContentTemplate="{TemplateBinding ContentTemplate}" VerticalAlignment="Center"/>
 </Grid></ControlTemplate></Setter.Value></Setter></Style>)").as<Style>();
}

DataTemplate CreateListTemplate()
{
    return LoadXaml(LR"(<DataTemplate><Grid Padding="10,0,10,0">
 <Grid.ColumnDefinitions><ColumnDefinition Width="36"/><ColumnDefinition Width="*"/><ColumnDefinition Width="Auto"/></Grid.ColumnDefinitions>
 <Image Width="24" Height="24" HorizontalAlignment="Left"/>
 <FontIcon FontFamily="Segoe Fluent Icons" FontSize="18" Foreground="{Text}" HorizontalAlignment="Left" Margin="3,0,0,0"/>
 <TextBlock Grid.Column="1" FontFamily="Segoe UI Variable Text, Segoe UI" FontSize="14" Foreground="{Text}" TextTrimming="CharacterEllipsis" VerticalAlignment="Center"/>
 <FontIcon Grid.Column="2" FontFamily="Segoe Fluent Icons" FontSize="14" Foreground="{Text}" Glyph="&#xE73E;"/>
</Grid></DataTemplate>)").as<DataTemplate>();
}

// Gives a menu the Windows 11 shape.
MenuFlyout CreateMenu()
{
    MenuFlyout Menu;
    Menu.MenuFlyoutPresenterStyle(LoadXaml(LR"(<Style TargetType="MenuFlyoutPresenter"><Setter Property="Background" Value="{Popup}"/><Setter Property="BorderBrush" Value="{Border}"/>
 <Setter Property="BorderThickness" Value="1"/><Setter Property="CornerRadius" Value="8"/><Setter Property="Padding" Value="0,3"/><Setter Property="MinWidth" Value="180"/></Style>)").as<Style>());
    Menu.ShouldConstrainToRootBounds(false);
    return Menu;
}

FontIcon CreateGlyph(const wchar_t* Glyph, double Size, const Color& Foreground)
{
    FontIcon Icon;
    Icon.FontFamily(Media::FontFamily(L"Segoe Fluent Icons"));
    Icon.Glyph(Glyph);
    Icon.FontSize(Size);
    Icon.Foreground(Fill(Foreground));
    return Icon;
}

void AddMenuItem(const MenuFlyout& Menu, const wchar_t* Glyph, const wchar_t* Text, std::function<void()> Click, bool Enabled = true)
{
    static constexpr wchar_t ItemStyle[] = LR"(<Style TargetType="MenuFlyoutItem"><Setter Property="UseSystemFocusVisuals" Value="True"/>
 <Setter Property="Template"><Setter.Value><ControlTemplate TargetType="MenuFlyoutItem"><Grid Background="Transparent" Padding="4,1">
  <VisualStateManager.VisualStateGroups><VisualStateGroup x:Name="CommonStates">
   <VisualState x:Name="Normal"/>
   <VisualState x:Name="PointerOver"><VisualState.Setters><Setter Target="Over.Opacity" Value="0.08"/></VisualState.Setters></VisualState>
   <VisualState x:Name="Pressed"><VisualState.Setters><Setter Target="Over.Opacity" Value="0.05"/></VisualState.Setters></VisualState>
   <VisualState x:Name="Disabled"><VisualState.Setters><Setter Target="Content.Opacity" Value="0.4"/></VisualState.Setters></VisualState>
  </VisualStateGroup></VisualStateManager.VisualStateGroups>
  <Border x:Name="Over" CornerRadius="4" Opacity="0" Background="{Over}"/>
  <StackPanel x:Name="Content" Orientation="Horizontal" Height="32"><ContentPresenter Content="{TemplateBinding Icon}" Width="40" VerticalAlignment="Center"/>
   <TextBlock Text="{TemplateBinding Text}" FontFamily="Segoe UI Variable Text, Segoe UI" FontSize="14" Foreground="{Text}" VerticalAlignment="Center" Margin="0,0,14,1"/></StackPanel>
 </Grid></ControlTemplate></Setter.Value></Setter></Style>)";
    MenuFlyoutItem Item;
    Item.Style(LoadXaml(ItemStyle).as<Style>());
    Item.Text(Text);
    Item.Icon(CreateGlyph(Glyph, 16, GetTextColor(0xE4)));
    Item.IsEnabled(Enabled);
    Item.Click([Click = std::move(Click)](const auto&, const auto&) { Click(); });
    Menu.Items().Append(Item);
}

TextBlock CreateText(const std::wstring& Text, double Size, uint8_t Opacity)
{
    TextBlock Block;
    Block.Text(Text);
    Block.FontFamily(Media::FontFamily(Size <= 12 ? L"Segoe UI Variable Small, Segoe UI" : L"Segoe UI Variable Text, Segoe UI"));
    Block.FontSize(Size);
    Block.Foreground(Fill(GetTextColor(Opacity)));
    return Block;
}

void SetControlName(const DependencyObject& Control, const std::wstring& Name) { Automation::AutomationProperties::SetName(Control, Name); }

Button CreateIconButton(const wchar_t* Glyph, const std::wstring& Name)
{
    Button Item;
    Item.Style(CreateButtonStyle());
    Item.Width(32);
    Item.Height(32);
    Item.Content(CreateGlyph(Glyph, 14, GetTextColor(0xC5)));
    SetControlName(Item, Name);
    ToolTipService::SetToolTip(Item, winrt::box_value(Name));
    return Item;
}

// Looks like plain text until the user edits it.
TextBox CreateBox(const std::wstring& Name, const std::wstring& Text, bool Framed)
{
    TextBox Box;
    Box.Text(Text);
    Box.FontFamily(Media::FontFamily(L"Segoe UI Variable Text, Segoe UI"));
    Box.FontSize(14);
    Box.MinHeight(32);
    // No autocorrect for names and addresses.
    Box.IsSpellCheckEnabled(false);
    Box.IsTextPredictionEnabled(false);
    Box.CornerRadius({ 4, 4, 4, 4 });
    Box.BorderThickness({ 1, 1, 1, 1 });
    Box.PlaceholderForeground(Fill(GetTextColor(0x9E)));
    const Color Clear = { 0, 0, 0, 0 };
    const COLORREF Accent = GetAccentColor(IsLightTheme());
    const std::pair<const wchar_t*, Color> Brushes[] = {
        { L"TextControlBackground", Framed ? GetTextColor(0x12) : Clear }, { L"TextControlBackgroundPointerOver", GetTextColor(0x18) }, { L"TextControlBackgroundFocused", GetTextColor(0x12) },
        { L"TextControlBorderBrush", Framed ? GetTextColor(0x20) : Clear }, { L"TextControlBorderBrushPointerOver", GetTextColor(0x20) },
        { L"TextControlBorderBrushFocused", Color{ 255, GetRValue(Accent), GetGValue(Accent), GetBValue(Accent) } },
        { L"TextControlForeground", GetTextColor(0xFF) }, { L"TextControlForegroundPointerOver", GetTextColor(0xFF) }, { L"TextControlForegroundFocused", GetTextColor(0xFF) },
        { L"TextControlButtonForeground", GetTextColor(0xC5) },
    };
    for (const auto& [Key, Value] : Brushes) Box.Resources().Insert(winrt::box_value(Key), Fill(Value));
    SetControlName(Box, Name);
    return Box;
}

void Save()
{
    KillTimer(FolderWindow, SaveTimer);
    SavePending = false;
    Handlers.Save(Folder);
}

// The mark in the list must not wait for the taskbar.
void SaveSoon()
{
    SavePending = true;
    SetTimer(FolderWindow, SaveTimer, SaveDelay, nullptr);
}

// Reads the installed apps and their icons before the user asks for them. Only a new list sends the message.
void LoadApps()
{
    const ULONGLONG Now = GetTickCount64();
    if (AppsTime && Now - AppsTime < AppsLifetime) return;
    AppsTime = Now;
    std::thread([Size = MulDiv(ListIconSize, Place.Dpi, 96)]
    {
        if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE))) return;
        auto Found = std::make_unique<std::vector<InstalledApp>>(ReadInstalledApps());
        const std::vector<InstalledApp> List = *Found;
        if (PostMessageW(FolderWindow, AppsMessage, 0, reinterpret_cast<LPARAM>(Found.get()))) Found.release();
        // The pauses let the taskbar and the folder load their own icons in between.
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        for (const InstalledApp& App : List)
        {
            LoadStepIcon(App.Step, Size);
            Sleep(1);
        }
        CoUninitialize();
    }).detach();
}

void ShowView(FolderView View) { PostMessageW(FolderWindow, ShowMessage, static_cast<WPARAM>(View), 0); }

void Rename()
{
    if (!Host->Title) return;
    const std::wstring Name(Host->Title.Text());
    if (Name.find_first_not_of(L' ') == std::wstring::npos) Host->Title.Text(Folder.Name);
    else if (Name != Folder.Name)
    {
        Folder.Name = Name;
        Save();
    }
}

void CloseFolder()
{
    if (!OpenId) return;
    ClosePreview();
    Rename();
    if (SavePending) Save();
    ClosedId = OpenId;
    OpenId = 0;
    Dragging = false;
    Slide.Start(Place, true);
    // An empty folder disappears, unless Windows still shows its button.
    if (Folder.Steps.empty() && !Placed) Handlers.Remove(Folder.Id);
}

bool AddSteps(const std::vector<std::wstring>& Steps, bool Soon = false)
{
    bool Added = false;
    for (const std::wstring& Step : Steps)
    {
        if (Folder.Steps.size() >= ShortcutStore::MaxSteps || std::find(Folder.Steps.begin(), Folder.Steps.end(), Step) != Folder.Steps.end()) continue;
        Folder.Steps.push_back(Handlers.KeepStep(Step));
        Added = true;
    }
    if (Added && Soon) SaveSoon();
    else if (Added) Save();
    return Added;
}

void PickFiles(bool Folders)
{
    winrt::com_ptr<IFileOpenDialog> Dialog;
    winrt::com_ptr<IShellItemArray> Items;
    DWORD Count = 0;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(Dialog.put())))) return;
    Dialog->SetOptions(FOS_FORCEFILESYSTEM | FOS_ALLOWMULTISELECT | (Folders ? FOS_PICKFOLDERS : FOS_FILEMUSTEXIST | FOS_NODEREFERENCELINKS));
    Busy = true;
    const bool Chosen = SUCCEEDED(Dialog->Show(FolderWindow)) && SUCCEEDED(Dialog->GetResults(Items.put())) && SUCCEEDED(Items->GetCount(&Count));
    Busy = false;
    SetForegroundWindow(FolderWindow);
    if (!Chosen) return;
    std::vector<std::wstring> Steps;
    for (DWORD Index = 0; Index < Count; Index++)
    {
        winrt::com_ptr<IShellItem> Item;
        PWSTR Path = nullptr;
        if (SUCCEEDED(Items->GetItemAt(Index, Item.put())) && SUCCEEDED(Item->GetDisplayName(SIGDN_FILESYSPATH, &Path))) Steps.push_back(L"\"" + std::wstring(Path) + L"\"");
        CoTaskMemFree(Path);
    }
    AddSteps(Steps);
    ShowView(FolderView::Items);
}

Media::ImageSource LoadIcon(const std::wstring& Step, int Size)
{
    const int Pixels = MulDiv(Size, Place.Dpi, 96);
    const std::wstring Key = std::to_wstring(Pixels) + Step;
    const auto Known = Host->Icons.find(Key);
    if (Known != Host->Icons.end()) return Known->second;
    const std::vector<DWORD> Colors = LoadStepIcon(Step, Pixels);
    Media::ImageSource Result{ nullptr };
    if (!Colors.empty())
    {
        Media::Imaging::WriteableBitmap Bitmap(Pixels, Pixels);
        memcpy(Bitmap.PixelBuffer().data(), Colors.data(), Colors.size() * sizeof(DWORD));
        Bitmap.Invalidate();
        Result = Bitmap;
    }
    Host->Icons.emplace(Key, Result);
    return Result;
}

FrameworkElement CreateIcon(const std::wstring& Step, const StepInfo& Info)
{
    const Media::ImageSource Source = LoadIcon(Step, IconSize);
    if (!Source) return CreateGlyph(Info.Glyph, 24, GetTextColor(0xFF));
    Image Picture;
    Picture.Source(Source);
    Picture.Width(IconSize);
    return Picture;
}

// Gets the room for the folder on its display, without scaling.
SIZE GetRoom()
{
    RECT Taskbar = Place.Tile;
    GetWindowRect(Place.Taskbar, &Taskbar);
    const SIZE Room = GetRoomBesideTaskbar(Taskbar, Place.Monitor, Place.Edge, MulDiv(Distance, Place.Dpi, 96));
    return { MulDiv(Room.cx, 96, Place.Dpi), MulDiv(Room.cy, 96, Place.Dpi) };
}

SIZE GetGrid() { return GetFolderGrid(Folder.Steps.size(), (GetRoom().cx - 2 * Padding) / CellWidth); }

int GetColumns() { return GetGrid().cx; }

void PlaceCell(const UIElement& Cell, size_t Index)
{
    const int Columns = GetColumns();
    Canvas::SetLeft(Cell, static_cast<double>(static_cast<int>(Index) % Columns * CellWidth));
    Canvas::SetTop(Cell, static_cast<double>(static_cast<int>(Index) / Columns * CellHeight));
}

Button CreateCell(const FrameworkElement& Icon, const std::wstring& Name)
{
    TextBlock Label = CreateText(Name, 12, 0xE4);
    Label.Width(CellWidth - 12);
    Label.Height(LabelHeight);
    Label.Margin({ 0, 6, 0, 0 });
    Label.TextAlignment(TextAlignment::Center);
    Label.TextTrimming(TextTrimming::CharacterEllipsis);
    // Only a shortened name needs a tip.
    Label.IsTextTrimmedChanged([Name](const TextBlock& Sender, const auto&) { ToolTipService::SetToolTip(Sender, Sender.IsTextTrimmed() ? winrt::box_value(Name) : XamlObject(nullptr)); });
    Icon.HorizontalAlignment(HorizontalAlignment::Center);
    Icon.Height(IconSize);
    StackPanel Item;
    Item.VerticalAlignment(VerticalAlignment::Center);
    Item.Children().Append(Icon);
    Item.Children().Append(Label);
    Border Mark;
    Mark.Height(3);
    Mark.CornerRadius({ 1.5, 1.5, 1.5, 1.5 });
    Mark.Margin({ 0, 0, 0, 5 });
    Mark.HorizontalAlignment(HorizontalAlignment::Center);
    Mark.VerticalAlignment(VerticalAlignment::Bottom);
    Mark.Opacity(0);
    Grid Content;
    Content.Width(CellWidth);
    Content.Height(CellHeight);
    Content.Children().Append(Item);
    Content.Children().Append(Mark);

    Button Cell;
    Cell.Style(CreateCellStyle());
    Cell.Width(CellWidth);
    Cell.Height(CellHeight);
    Cell.Content(Content);
    return Cell;
}

void ShowState(const Border& Mark, const std::wstring& Step)
{
    const AppState State = GetStepState(Step);
    const COLORREF Accent = GetAccentColor(IsLightTheme());
    Mark.Opacity(State == AppState::Closed ? 0 : 1);
    Mark.Width(State == AppState::Attention ? WideMarkSize : MarkSize);
    Mark.Background(Fill(State == AppState::Attention ? Color{ 255, GetRValue(Accent), GetGValue(Accent), GetBValue(Accent) } : GetTextColor(0x8B)));
}

void ShowStates()
{
    for (size_t Index = 0; Index < Host->Marks.size() && Index < Folder.Steps.size(); Index++) ShowState(Host->Marks[Index], Folder.Steps[Index]);
}

void PreviewCell(const UIElement& Cell, const std::wstring& Step, bool Now);

void OpenAgain(const std::wstring& Step)
{
    RunSteps({ Step });
    PostMessageW(FolderWindow, CloseMessage, 0, 0);
}

// Works like a click on a taskbar button. The folder is still open here, so it can pass on the focus.
void OpenItem(const UIElement& Cell, const std::wstring& Step)
{
    const std::vector<AppWindow> Windows = FindStepWindows(Step);
    if (Windows.empty() || (GetKeyState(VK_SHIFT) & 0x8000)) OpenAgain(Step);
    // The preview follows the mouse, so the keyboard goes to the window that was used last.
    else if (Windows.size() > 1 && Cell.as<Button>().IsPointerOver()) PreviewCell(Cell, Step, true);
    else
    {
        SwitchToApp(Windows[0].Window);
        PostMessageW(FolderWindow, CloseMessage, 0, 0);
    }
}

size_t FindCell(const Button& Cell) { return static_cast<size_t>(std::find(Host->Cells.begin(), Host->Cells.end(), Cell) - Host->Cells.begin()); }

void AddCellMenu(const Button& Cell, const std::wstring& Step, size_t Index);

void MoveItem(size_t From, size_t To)
{
    if (From >= Folder.Steps.size() || To >= Folder.Steps.size()) return;
    const auto Move = [&](auto& Items)
    {
        const auto First = Items.begin() + static_cast<ptrdiff_t>(std::min(From, To));
        const auto Last = Items.begin() + static_cast<ptrdiff_t>(std::max(From, To)) + 1;
        if (From < To) std::rotate(First, First + 1, Last);
        else std::rotate(First, Last - 1, Last);
    };
    Move(Folder.Steps);
    Move(Host->Cells);
    Move(Host->Marks);
    for (size_t Index = 0; Index < Host->Cells.size(); Index++)
    {
        PlaceCell(Host->Cells[Index], Index);
        AddCellMenu(Host->Cells[Index], Folder.Steps[Index], Index);
    }
    if (From != To) Save();
}

// Shows where the other items go while one of them is dragged.
void PreviewMove(const Point& Position)
{
    const int Columns = GetColumns();
    const int Column = std::clamp(static_cast<int>(Position.X) / CellWidth, 0, Columns - 1);
    const int Row = std::max(0, static_cast<int>(Position.Y) / CellHeight);
    MoveTo = std::min(static_cast<size_t>(Row * Columns + Column), Folder.Steps.size() - 1);
    size_t Next = 0;
    for (size_t Index = 0; Index < Host->Cells.size(); Index++)
    {
        if (Index == MoveFrom) continue;
        if (Next == MoveTo) Next++;
        PlaceCell(Host->Cells[Index], Next++);
    }
}

void EndMove(bool Keep)
{
    if (!MovedCell) return;
    const Button Cell = MovedCell;
    MovedCell = nullptr;
    if (!Moving) return;
    Cell.RenderTransform(nullptr);
    Cell.Opacity(1);
    Canvas::SetZIndex(Cell, 0);
    MoveItem(MoveFrom, Keep ? MoveTo : MoveFrom);
}

void AllowMove(const Button& Cell, const Canvas& Items)
{
    Cell.AddHandler(UIElement::PointerPressedEvent(), winrt::box_value(Input::PointerEventHandler([Items](const auto& Sender, const Input::PointerRoutedEventArgs& Event)
    {
        const auto Pointer = Event.GetCurrentPoint(Items);
        Moving = false;
        if (!Pointer.Properties().IsLeftButtonPressed()) return;
        MovedCell = Sender.template as<Button>();
        MoveStart = Pointer.Position();
        MoveFrom = MoveTo = FindCell(MovedCell);
    })), true);
    Cell.AddHandler(UIElement::PointerMovedEvent(), winrt::box_value(Input::PointerEventHandler([Items](const auto&, const Input::PointerRoutedEventArgs& Event)
    {
        if (!MovedCell) return;
        const Point Position = Event.GetCurrentPoint(Items).Position();
        const double Left = Position.X - MoveStart.X;
        const double Top = Position.Y - MoveStart.Y;
        if (!Moving && std::abs(Left) + std::abs(Top) < DragDistance) return;
        if (!Moving)
        {
            Moving = true;
            ClosePreview();
            Canvas::SetZIndex(MovedCell, 1);
            // The item lifts a little while it moves.
            Media::CompositeTransform Lift;
            Lift.CenterX(CellWidth / 2);
            Lift.CenterY(CellHeight / 2);
            Lift.ScaleX(1.08);
            Lift.ScaleY(1.08);
            MovedCell.RenderTransform(Lift);
            MovedCell.Opacity(0.9);
        }
        const auto Offset = MovedCell.RenderTransform().as<Media::CompositeTransform>();
        Offset.TranslateX(Left);
        Offset.TranslateY(Top);
        PreviewMove(Position);
    })), true);
    Cell.AddHandler(UIElement::PointerReleasedEvent(), winrt::box_value(Input::PointerEventHandler([](const auto&, const auto&) { EndMove(true); })), true);
    Cell.AddHandler(UIElement::PointerCaptureLostEvent(), winrt::box_value(Input::PointerEventHandler([](const auto&, const auto&) { EndMove(true); })), true);
}

std::wstring ShortenTitle(const std::wstring& Title) { return Title.size() > 40 ? Title.substr(0, 39) + L"\u2026" : Title.empty() ? L"Window" : Title; }

void FillCellMenu(const MenuFlyout& Menu, const std::wstring& Step, size_t Index)
{
    Menu.Items().Clear();
    const std::vector<AppWindow> Windows = FindStepWindows(Step);
    if (Windows.size() > 1)
    {
        for (const AppWindow& Item : Windows) AddMenuItem(Menu, L"\uE737", ShortenTitle(Item.Title).c_str(), [Window = Item.Window]
        {
            SwitchToApp(Window);
            PostMessageW(FolderWindow, CloseMessage, 0, 0);
        });
    }
    AddMenuItem(Menu, L"\uE8E5", Windows.empty() ? L"Open" : L"Open again", [Step] { OpenAgain(Step); });
    if (!Windows.empty()) AddMenuItem(Menu, L"\uE711", Windows.size() > 1 ? L"Close all windows" : L"Close window", [Windows]
    {
        for (const AppWindow& Item : Windows) PostMessageW(Item.Window, WM_CLOSE, 0, 0);
    });
    AddMenuItem(Menu, L"\uE72B", L"Move back", [Index]
    {
        MoveItem(Index, Index - 1);
    }, Index > 0);
    AddMenuItem(Menu, L"\uE72A", L"Move forward", [Index]
    {
        MoveItem(Index, Index + 1);
    }, Index + 1 < Folder.Steps.size());
    AddMenuItem(Menu, L"\uE74D", L"Remove from folder", [Step]
    {
        std::erase(Folder.Steps, Step);
        Save();
        ShowView(FolderView::Items);
    });
}

// Shows the windows of an app beside the folder, like a taskbar button does.
void PreviewCell(const UIElement& Cell, const std::wstring& Step, bool Now)
{
    const Point Corner = Cell.TransformToVisual(nullptr).TransformPoint({ 0, 0 });
    RECT Window;
    GetWindowRect(FolderWindow, &Window);
    const auto Scale = [](double Value) { return static_cast<long>(std::lround(Value * Place.Dpi / 96)); };
    const long Left = Window.left + Scale(Corner.X);
    const long Top = Window.top + Scale(Corner.Y);
    const RECT Area = { Left, Top, Left + Scale(CellWidth), Top + Scale(CellHeight) };
    FolderPlace Beside = Place;
    Beside.Tile = Place.Edge % 2 == 0 ? RECT{ Window.left, Area.top, Window.right, Area.bottom } : RECT{ Area.left, Window.top, Area.right, Window.bottom };
    (Now ? ShowPreview : HoverPreview)(GetModuleHandleW(nullptr), Beside, Area, FindPreviewItems(Step));
}

void AddCellPreview(const Button& Cell, const std::wstring& Step)
{
    Cell.PointerEntered([Step](const auto& Sender, const auto&)
    {
        if (!Moving && !Dragging && OpenId) PreviewCell(Sender.template as<UIElement>(), Step, false);
    });
    Cell.AddHandler(UIElement::PointerReleasedEvent(), winrt::box_value(Input::PointerEventHandler([Step](const auto& Sender, const Input::PointerRoutedEventArgs& Event)
    {
        const auto Change = Event.GetCurrentPoint(Sender.template as<UIElement>()).Properties().PointerUpdateKind();
        if (Change == winrt::Windows::UI::Input::PointerUpdateKind::MiddleButtonReleased) OpenAgain(Step);
    })), true);
}

void AddCellMenu(const Button& Cell, const std::wstring& Step, size_t Index)
{
    const MenuFlyout Menu = CreateMenu();
    FillCellMenu(Menu, Step, Index);
    // The windows of the app can change while the folder is open.
    Menu.Opening([Step, Index](const auto& Sender, const auto&)
    {
        ClosePreview();
        FillCellMenu(Sender.template as<MenuFlyout>(), Step, Index);
    });
    Cell.ContextFlyout(Menu);
}

Canvas CreateItems()
{
    Canvas Items;
    Host->Cells.clear();
    Host->Marks.clear();
    const SIZE Grid = GetGrid();
    // A single row is only as wide as its items, so that it stays in the middle.
    Items.Width(std::min(static_cast<double>(Grid.cx), static_cast<double>(Folder.Steps.size())) * CellWidth);
    Items.Height(Grid.cy * CellHeight);
    for (size_t Index = 0; Index < Folder.Steps.size(); Index++)
    {
        const std::wstring& Step = Folder.Steps[Index];
        const StepInfo Info = DescribeStep(Step);
        const Button Cell = CreateCell(CreateIcon(Step, Info), Info.Name);
        SetControlName(Cell, Info.Text);
        Cell.Click([Step](const auto& Sender, const auto&)
        {
            if (!Moving) OpenItem(Sender.template as<UIElement>(), Step);
        });
        AllowMove(Cell, Items);
        AddCellPreview(Cell, Step);
        PlaceCell(Cell, Index);
        Items.Children().Append(Cell);
        Host->Cells.push_back(Cell);
        Host->Marks.push_back(Cell.Content().as<Controls::Grid>().Children().GetAt(1).as<Border>());
    }
    ShowStates();
    for (size_t Index = 0; Index < Folder.Steps.size(); Index++) AddCellMenu(Host->Cells[Index], Folder.Steps[Index], Index);
    Media::Animation::TransitionCollection Transitions;
    Transitions.Append(Media::Animation::RepositionThemeTransition());
    Items.ChildrenTransitions(Transitions);
    return Items;
}

// The hint in an empty folder.
StackPanel CreateEmptyView()
{
    const FontIcon Icon = CreateGlyph(L"\uF0E2", 32, GetTextColor(0x9E));
    TextBlock Title = CreateText(L"This folder is empty", 14, 0xFF);
    Title.HorizontalAlignment(HorizontalAlignment::Center);
    Title.Margin({ 0, 10, 0, 2 });
    TextBlock Hint = CreateText(L"Drag apps and files here, or", 12, 0x9E);
    Hint.HorizontalAlignment(HorizontalAlignment::Center);
    const COLORREF Accent = GetAccentColor(IsLightTheme());
    const bool Dark = GetRValue(Accent) * 3 + GetGValue(Accent) * 6 + GetBValue(Accent) > 1150;
    TextBlock Text = CreateText(L"Add apps", 14, 0xFF);
    Text.Foreground(Fill(Dark ? Color{ 255, 0, 0, 0 } : Color{ 255, 255, 255, 255 }));
    Text.Margin({ 16, 0, 16, 1 });
    Button Add;
    Add.Style(CreateButtonStyle());
    Add.Height(32);
    Add.Background(Fill(Color{ 255, GetRValue(Accent), GetGValue(Accent), GetBValue(Accent) }));
    Add.Content(Text);
    Add.HorizontalAlignment(HorizontalAlignment::Center);
    Add.Margin({ 0, 12, 0, 0 });
    SetControlName(Add, L"Add apps");
    Add.Click([](const auto&, const auto&) { ShowView(FolderView::Apps); });
    Add.Loaded([](const auto& Sender, const auto&) { if (!Dragging) Sender.template as<Button>().Focus(FocusState::Programmatic); });
    StackPanel View;
    View.Height(EmptyHeight);
    View.Padding({ 0, 14, 0, 0 });
    View.Children().Append(Icon);
    View.Children().Append(Title);
    View.Children().Append(Hint);
    View.Children().Append(Add);
    return View;
}

int GetItemsWidth() { return std::max(ShortestWidth, GetColumns() * CellWidth); }

UIElement CreateItemsView(bool OpenMenu)
{
    Host->Title = CreateBox(L"Folder name", Folder.Name, false);
    Host->Title.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
    Host->Title.MaxLength(60);
    Host->Title.Margin({ 0, 0, 72, 0 });
    Host->Title.VerticalAlignment(VerticalAlignment::Top);
    Host->Title.LostFocus([](const auto&, const auto&) { Rename(); });

    const Button More = CreateIconButton(L"\uE712", L"More");
    More.HorizontalAlignment(HorizontalAlignment::Right);
    More.VerticalAlignment(VerticalAlignment::Top);
    const MenuFlyout Menu = CreateMenu();
    AddMenuItem(Menu, L"\uE8AC", L"Rename", []
    {
        Host->Title.Focus(FocusState::Programmatic);
        Host->Title.SelectAll();
    });
    AddMenuItem(Menu, L"\uE713", L"Manage folders", [] { PostMessageW(FolderWindow, CloseMessage, TRUE, 0); });
    AddMenuItem(Menu, L"\uE74D", L"Remove folder", []
    {
        const int Id = OpenId;
        Placed = true;
        CloseFolder();
        Handlers.Remove(Id);
    });
    Menu.Placement(Primitives::FlyoutPlacementMode::Bottom);
    More.Flyout(Menu);
    if (OpenMenu) More.Loaded([Menu](const auto& Sender, const auto&) { Menu.ShowAt(Sender.template as<FrameworkElement>()); });

    Grid Header;
    Header.Height(HeaderHeight);
    Header.Children().Append(Host->Title);
    if (Folder.Steps.size() < ShortcutStore::MaxSteps)
    {
        const Button Add = CreateIconButton(L"\uE710", L"Add to this folder");
        Add.HorizontalAlignment(HorizontalAlignment::Right);
        Add.VerticalAlignment(VerticalAlignment::Top);
        Add.Margin({ 0, 0, 34, 0 });
        Add.Click([](const auto&, const auto&) { ShowView(FolderView::Apps); });
        Header.Children().Append(Add);
    }
    Header.Children().Append(More);

    StackPanel View;
    Header.Width(GetItemsWidth());
    View.Children().Append(Header);
    const Canvas Items = CreateItems();
    if (Folder.Steps.empty())
    {
        View.Children().Append(CreateEmptyView());
        return View;
    }
    Items.HorizontalAlignment(HorizontalAlignment::Center);
    StackPanel Content;
    Content.Children().Append(Items);
    ScrollViewer Scroller;
    Scroller.Height(ContentHeight - HeaderHeight);
    Scroller.VerticalScrollBarVisibility(ScrollBarVisibility::Auto);
    Scroller.Content(Content);
    View.Children().Append(Scroller);
    if (!Placed)
    {
        TextBlock Hint = CreateText(L"Drag the folder's button on the taskbar to put it between your icons.", 12, 0x9E);
        Hint.TextWrapping(TextWrapping::Wrap);
        Hint.Width(GetItemsWidth() - 12);
        Hint.Margin({ 0, 6, 0, 0 });
        Content.Children().Append(Hint);
    }
    // The keyboard starts at the first item.
    const auto First = Items.Children().GetAt(0).as<Button>();
    First.Loaded([](const auto& Sender, const auto&) { if (!Dragging) Sender.template as<Button>().Focus(FocusState::Programmatic); });
    return View;
}

bool IsAdded(const Choice& Item) { return std::find(Folder.Steps.begin(), Folder.Steps.end(), Item.Step) != Folder.Steps.end(); }

// Lists the apps that match. An address or a command can be added as it is typed.
void FillList()
{
    const std::wstring Query(Host->Search.Text());
    Choices.clear();
    const std::wstring Address = CompleteWebAddress(Query);
    if (Query.find(L'\\') != std::wstring::npos || Query.find(L".exe") != std::wstring::npos) Choices.push_back({ L"Add the command " + Query, Query, L"\uE756" });
    else if (!Address.empty()) Choices.push_back({ L"Add " + DescribeStep(Address).Name, Address, L"\uE774" });
    for (const InstalledApp& App : Apps)
    {
        if (Query.empty() || FindStringOrdinal(FIND_FROMSTART, App.Name.c_str(), -1, Query.c_str(), -1, TRUE) >= 0) Choices.push_back({ App.Name, App.Step, nullptr });
    }
    std::vector<XamlObject> Items;
    for (size_t Index = 0; Index < Choices.size(); Index++) Items.push_back(winrt::box_value(static_cast<int32_t>(Index)));
    Host->List.ItemsSource(winrt::single_threaded_vector(std::move(Items)));
}

void ShowAdded(const DependencyObject& Container, const Choice& Item)
{
    const auto Line = Container.as<ListViewItem>().ContentTemplateRoot().as<Grid>();
    Line.Children().GetAt(3).Opacity(IsAdded(Item) ? 1 : 0);
    SetControlName(Container, Item.Name + (IsAdded(Item) ? L", added" : L""));
}

void Choose(size_t Index)
{
    if (Index >= Choices.size()) return;
    const Choice Item = Choices[Index];
    if (Item.Glyph)
    {
        AddSteps({ Item.Step });
        ShowView(FolderView::Items);
        return;
    }
    if (IsAdded(Item))
    {
        std::erase(Folder.Steps, Item.Step);
        SaveSoon();
    }
    else AddSteps({ Item.Step }, true);
    if (const auto Container = Host->List.ContainerFromIndex(static_cast<int>(Index))) ShowAdded(Container, Item);
}

void FillLine(const ListViewBase&, const ContainerContentChangingEventArgs& Event)
{
    const size_t Index = static_cast<size_t>(Event.ItemIndex());
    if (Event.InRecycleQueue() || Index >= Choices.size()) return;
    const Choice& Item = Choices[Index];
    const auto Parts = Event.ItemContainer().ContentTemplateRoot().as<Grid>().Children();
    Parts.GetAt(0).as<Image>().Source(nullptr);
    Parts.GetAt(1).as<FontIcon>().Glyph(Item.Glyph ? Item.Glyph : L"");
    Parts.GetAt(2).as<TextBlock>().Text(Item.Name);
    ShowAdded(Event.ItemContainer(), Item);
    // Icons load after the text, so that scrolling stays smooth.
    if (!Item.Glyph) Event.RegisterUpdateCallback([](const ListViewBase&, const ContainerContentChangingEventArgs& Later)
    {
        const size_t Line = static_cast<size_t>(Later.ItemIndex());
        if (Later.InRecycleQueue() || Line >= Choices.size()) return;
        Later.ItemContainer().ContentTemplateRoot().as<Grid>().Children().GetAt(0).as<Image>().Source(LoadIcon(Choices[Line].Step, ListIconSize));
    });
}

Button CreatePicker(const wchar_t* Glyph, const std::wstring& Text, bool Folders)
{
    StackPanel Content;
    Content.Orientation(Orientation::Horizontal);
    const FontIcon Icon = CreateGlyph(Glyph, 14, GetTextColor(0xE4));
    Icon.Margin({ 0, 1, 8, 0 });
    Content.Children().Append(Icon);
    Content.Children().Append(CreateText(Text, 14, 0xE4));
    Button Item;
    Item.Style(CreateButtonStyle());
    Item.Height(32);
    Item.Background(Fill(GetTextColor(0x12)));
    Item.Content(Content);
    Item.HorizontalAlignment(HorizontalAlignment::Stretch);
    SetControlName(Item, Text);
    Item.Click([Folders](const auto&, const auto&) { PickFiles(Folders); });
    return Item;
}

UIElement CreateAppsView()
{
    const Button Back = CreateIconButton(L"\uE72B", L"Back to the folder");
    Back.HorizontalAlignment(HorizontalAlignment::Left);
    Back.Click([](const auto&, const auto&) { ShowView(FolderView::Items); });

    Host->Search = CreateBox(L"Find an app or type a web address", L"", true);
    Host->Search.PlaceholderText(L"Find an app or type a web address");
    Host->Search.Margin({ 40, 0, 0, 0 });
    Host->Search.TextChanged([](const auto&, const auto&) { FillList(); });
    Host->Search.KeyDown([](const auto&, const Input::KeyRoutedEventArgs& Event)
    {
        if (Event.Key() != VirtualKey::Enter) return;
        Event.Handled(true);
        Choose(0);
    });
    Host->Search.Loaded([](const auto& Sender, const auto&) { Sender.template as<TextBox>().Focus(FocusState::Programmatic); });

    Host->List = ListView();
    Host->List.SelectionMode(ListViewSelectionMode::None);
    Host->List.IsItemClickEnabled(true);
    Host->List.ItemContainerStyle(CreateListItemStyle());
    Host->List.ItemTemplate(CreateListTemplate());
    Host->List.Height(std::max(40, ContentHeight - 2 * 40));
    Host->List.Margin({ 0, 8, 0, 8 });
    Host->List.ContainerContentChanging(FillLine);
    Host->List.ItemClick([](const auto&, const ItemClickEventArgs& Event) { Choose(static_cast<size_t>(winrt::unbox_value<int32_t>(Event.ClickedItem()))); });
    SetControlName(Host->List, L"Apps");
    FillList();

    Grid Header;
    Header.Children().Append(Back);
    Header.Children().Append(Host->Search);
    Grid Footer;
    for (int Column = 0; Column < 2; Column++) Footer.ColumnDefinitions().Append(ColumnDefinition());
    Footer.ColumnSpacing(8);
    const Button Folders = CreatePicker(L"\uE8B7", L"Choose a folder", true);
    Grid::SetColumn(Folders, 1);
    Footer.Children().Append(CreatePicker(L"\uE8A5", L"Choose a file", false));
    Footer.Children().Append(Folders);

    StackPanel View;
    View.Children().Append(Header);
    View.Children().Append(Host->List);
    View.Children().Append(Footer);
    return View;
}

void ShowContent(FolderView View, bool OpenMenu = false)
{
    Slide.End();
    ShownView = View;
    Host->Title = nullptr;
    SIZE Size = { AppsWidth, AppsHeight };
    if (View == FolderView::Items)
    {
        const int Height = Folder.Steps.empty() ? EmptyHeight : GetGrid().cy * CellHeight + (Placed ? 0 : HintHeight);
        Size = { GetItemsWidth() + 2 * Padding, Height + HeaderHeight + 2 * Padding };
    }
    const SIZE Room = GetRoom();
    Size = { std::min(Size.cx, Room.cx), std::min(Size.cy, Room.cy) };
    ContentHeight = Size.cy - 2 * Padding;
    Size = { MulDiv(Size.cx, Place.Dpi, 96), MulDiv(Size.cy, Place.Dpi, 96) };
    const RECT Area = PlaceBesideTile(Place.Tile, Place.Monitor, Place.Edge, Size, MulDiv(Distance, Place.Dpi, 96));
    // Moving the window first gives the content the scale of the display.
    SetWindowPos(FolderWindow, HWND_TOPMOST, Area.left, Area.top, Size.cx, Size.cy, SWP_NOACTIVATE);
    SetWindowPos(Island, nullptr, 0, 0, Size.cx, Size.cy, SWP_NOZORDER | SWP_SHOWWINDOW);

    Border Page;
    Page.Padding({ Padding, Padding, Padding, Padding });
    Page.RequestedTheme(IsLightTheme() ? ElementTheme::Light : ElementTheme::Dark);
    // Without the material the page needs its own background.
    if (IsHighContrast()) Page.Background(Fill(GetSystemColor(COLOR_WINDOW)));
    // The tint gives the material the same shade as the menus of Windows.
    else Page.Background(Fill(IsLightTheme() ? Color{ 0xB0, 0xF9, 0xF9, 0xF9 } : Color{ 0xD0, 0x24, 0x24, 0x24 }));
    Page.Child(View == FolderView::Items ? CreateItemsView(OpenMenu) : CreateAppsView());
    Page.KeyDown([View](const auto&, const Input::KeyRoutedEventArgs& Event)
    {
        if (Event.Key() == VirtualKey::Escape)
        {
            Event.Handled(true);
            if (View == FolderView::Apps && !Folder.Steps.empty()) ShowView(FolderView::Items);
            else PostMessageW(FolderWindow, CloseMessage, 0, 0);
        }
        else if (Event.Key() == VirtualKey::Enter && Host->Title && Event.OriginalSource() == Host->Title)
        {
            Event.Handled(true);
            Rename();
            if (!Host->Cells.empty()) Host->Cells[0].Focus(FocusState::Programmatic);
        }
    });
    Host->Source.Content(Page);
}

void OnDeactivated()
{
    if (Busy || Dragging) return;
    // A press on the button of the folder closes it here. The click must not open it again.
    POINT Cursor;
    GetCursorPos(&Cursor);
    const bool Pressed = GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON) & 0x8000;
    if (!Pressed && GetTickCount64() - OpenTime < SettleTime)
    {
        PostMessageW(FolderWindow, FocusMessage, 0, 0);
        return;
    }
    CloseTime = Pressed && PtInRect(&Place.Tile, Cursor) ? GetTickCount64() : 0;
    CloseFolder();
}

LRESULT CALLBACK WindowProcedure(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    switch (Message)
    {
    case CloseMessage:
        CloseFolder();
        if (WParam) Handlers.OpenSettings();
        return 0;

    case AppsMessage:
    {
        const std::unique_ptr<std::vector<InstalledApp>> Found(reinterpret_cast<std::vector<InstalledApp>*>(LParam));
        const bool Same = std::equal(Apps.begin(), Apps.end(), Found->begin(), Found->end(), [](const InstalledApp& First, const InstalledApp& Second) { return First.Step == Second.Step && First.Name == Second.Name; });
        if (Same) return 0;
        Apps = std::move(*Found);
        if (OpenId && ShownView == FolderView::Apps) FillList();
        return 0;
    }

    case WM_TIMER:
        if (WParam != SaveTimer) break;
        if (SavePending) Save();
        return 0;

    case SlideMessage:
        Slide.Continue(static_cast<int>(WParam));
        return 0;

    case WM_WINDOWPOSCHANGING:
        Slide.KeepBehind(*reinterpret_cast<WINDOWPOS*>(LParam));
        return 0;

    case ShowMessage:
        if (OpenId) try { ShowContent(static_cast<FolderView>(WParam)); } catch (const winrt::hresult_error&) { CloseFolder(); }
        return 0;

    case DropMessage:
    {
        const std::unique_ptr<std::vector<std::wstring>> Steps(reinterpret_cast<std::vector<std::wstring>*>(LParam));
        if (!OpenId) return 0;
        Dragging = false;
        AddSteps(*Steps);
        ShowView(FolderView::Items);
        SetForegroundWindow(Window);
        return 0;
    }

    case WM_DISPLAYCHANGE:
        // The folder no longer sits next to its button.
        CloseFolder();
        return 0;

    case WM_DPICHANGED:
        // Opening on another display also changes the scale of the window.
        if (OpenId && LOWORD(WParam) != Place.Dpi) CloseFolder();
        return 0;

    case FocusMessage:
        if (OpenId && !TakeFocusBack(FolderWindow)) CloseFolder();
        return 0;

    case WM_ACTIVATE:
        if (LOWORD(WParam) == WA_INACTIVE) OnDeactivated();
        return 0;

    case WM_SETFOCUS:
        if (Island) SetFocus(Island);
        return 0;

    case WM_ERASEBKGND:
        return 1;

    case WM_CLOSE:
        CloseFolder();
        return 0;
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

// Windows asks only the window below the mouse, so the windows of the controls need the drop target too.
BOOL CALLBACK AcceptFolderDrops(HWND Window, LPARAM)
{
    RevokeDragDrop(Window);
    AcceptDrops(Window, [] { return L"Add to " + Folder.Name; }, [](const std::vector<std::wstring>& Steps)
    {
        auto Copy = std::make_unique<std::vector<std::wstring>>(Steps);
        if (PostMessageW(FolderWindow, DropMessage, 0, reinterpret_cast<LPARAM>(Copy.get()))) Copy.release();
    });
    return TRUE;
}

bool CreateFolderWindow(HINSTANCE Instance)
{
    if (FolderWindow) return true;
    WNDCLASSW Class = {};
    Class.lpfnWndProc = WindowProcedure;
    Class.hInstance = Instance;
    Class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    Class.lpszClassName = FolderWindowClass;
    RegisterClassW(&Class);
    HWND Window = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW | WS_EX_TOPMOST, FolderWindowClass, L"", WS_POPUP, 0, 0, 100, 100, nullptr, nullptr, Instance, nullptr);
    if (!Window) return false;
    try
    {
        PrepareXaml();
        Host = new FolderContent{ Hosting::DesktopWindowXamlSource() };
        const auto Native = Host->Source.as<IDesktopWindowXamlSourceNative>();
        winrt::check_hresult(Native->AttachToWindow(Window));
        winrt::check_hresult(Native->get_WindowHandle(&Island));
        RemoveBlackLayer();
    }
    catch (const winrt::hresult_error&)
    {
        DestroyWindow(Window);
        return false;
    }
    FolderWindow = Window;
    Slide.Attach(Window, SlideMessage);
    return true;
}

void ApplyMaterial()
{
    const BOOL Dark = !IsLightTheme();
    const DWM_WINDOW_CORNER_PREFERENCE Corners = DWMWCP_ROUND;
    const DWM_SYSTEMBACKDROP_TYPE Backdrop = IsHighContrast() ? DWMSBT_NONE : DWMSBT_TRANSIENTWINDOW;
    const MARGINS Frame = { -1, -1, -1, -1 };
    DwmSetWindowAttribute(FolderWindow, DWMWA_USE_IMMERSIVE_DARK_MODE, &Dark, sizeof(Dark));
    DwmSetWindowAttribute(FolderWindow, DWMWA_WINDOW_CORNER_PREFERENCE, &Corners, sizeof(Corners));
    DwmSetWindowAttribute(FolderWindow, DWMWA_SYSTEMBACKDROP_TYPE, &Backdrop, sizeof(Backdrop));
    DwmExtendFrameIntoClientArea(FolderWindow, &Frame);
    const BOOL Stays = TRUE;
    DwmSetWindowAttribute(FolderWindow, DWMWA_EXCLUDED_FROM_PEEK, &Stays, sizeof(Stays));
}
}

void PrepareFolder(HINSTANCE Instance, const Shortcut& First, const FolderPlace& NewPlace)
{
    if (FolderWindow || !CreateFolderWindow(Instance)) return;
    Folder = First;
    Place = NewPlace;
    try { CreateItemsView(false); }
    catch (const winrt::hresult_error&) {}
    Host->Title = nullptr;
    Host->Cells.clear();
    Host->Marks.clear();
}

void ToggleFolder(HINSTANCE Instance, const Shortcut& NewFolder, const FolderPlace& NewPlace, bool IsPlaced, FolderStart Start, const FolderHandlers& NewHandlers)
{
    const bool Reopened = !OpenId && ClosedId == NewFolder.Id && CloseTime && GetTickCount64() - CloseTime < ReopenDelay;
    CloseTime = 0;
    if (Start == FolderStart::Items && (OpenId == NewFolder.Id || Reopened))
    {
        CloseFolder();
        return;
    }
    if (OpenId == NewFolder.Id && Start == FolderStart::Drag) return;
    CloseFolder();
    if (!CreateFolderWindow(Instance)) return;

    Handlers = NewHandlers;
    Folder = NewFolder;
    Place = NewPlace;
    Placed = IsPlaced;
    Dragging = Start == FolderStart::Drag;
    Host->Icons.clear();
    LoadApps();
    ApplyMaterial();
    try { ShowContent(Start == FolderStart::Apps ? FolderView::Apps : FolderView::Items, Start == FolderStart::Menu); }
    catch (const winrt::hresult_error&) { return; }
    OpenId = Folder.Id;
    OpenTime = GetTickCount64();
    // The first frame must be complete before it shows.
    Host->Source.Content().UpdateLayout();
    AcceptFolderDrops(FolderWindow, 0);
    EnumChildWindows(FolderWindow, AcceptFolderDrops, 0);
    Slide.Start(Place, false);
    ShowWindow(FolderWindow, Dragging ? SW_SHOWNOACTIVATE : SW_SHOW);
    if (!Dragging) SetForegroundWindow(FolderWindow);
}

void RefreshFolder(const Shortcut& Changed)
{
    if (OpenId != Changed.Id) return;
    Folder = Changed;
    ShowView(FolderView::Items);
}

void RefreshFolderIcons()
{
    if (!OpenId || !Host) return;
    Host->Icons.clear();
    if (ShownView == FolderView::Items && !Moving) ShowView(FolderView::Items);
}

void RefreshFolderStates()
{
    if (OpenId && Host) ShowStates();
}

void EndFolderDrag()
{
    if (!Dragging) return;
    Dragging = false;
    if (GetForegroundWindow() != FolderWindow) CloseFolder();
}

bool IsFolderOpen(int Id) { return OpenId == Id; }

bool TranslateFolderMessage(MSG& Message) { return OpenId && Host && TranslateXamlMessage(Host->Source, Message); }
