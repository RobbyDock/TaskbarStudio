// The settings window, built with the XAML controls in Windows.
#include "XamlHost.h"
#include "SettingsWindow.h"
#include "SliderLook.h"
#include "FolderIcon.h"
#include "StepIcon.h"
#include "Theme.h"
#include <dwmapi.h>
#include <shobjidl.h>
#include <algorithm>
#include <map>
#include <memory>
#include <set>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.UI.Core.h>
#include <winrt/Windows.UI.h>
#include <winrt/Windows.UI.Text.h>
#include <winrt/Windows.UI.Xaml.Automation.h>
#include <winrt/Windows.UI.Xaml.Automation.Peers.h>
#include <winrt/Windows.UI.Xaml.Controls.h>
#include <winrt/Windows.UI.Xaml.Controls.Primitives.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.Xaml.Input.h>
#include <winrt/Windows.UI.Xaml.Markup.h>
#include <winrt/Windows.UI.Xaml.Media.h>
#include <winrt/Windows.UI.Xaml.Media.Animation.h>
#include <winrt/Windows.UI.Xaml.Media.Imaging.h>

using namespace winrt::Windows::UI::Xaml;
using namespace winrt::Windows::UI::Xaml::Controls;
using winrt::Windows::UI::Color;

namespace
{
constexpr wchar_t WindowClassName[] = L"TaskbarStudio.Settings";
constexpr UINT ChangeMessage = WM_APP;
constexpr UINT_PTR ThemeTimer = 1;
constexpr UINT_PTR RebuildTimer = 2;
constexpr UINT_PTR BodyTimer = 3;
constexpr UINT_PTR SlideTimer = 4;
constexpr uint32_t FirstRows = 7;
constexpr UINT SlideInterval = 40;
constexpr double MapWidth = 560;
constexpr double MapHeight = 170;
constexpr double RowInset = 58;
// Room for the arrow, so that the controls of the options line up with the one above them.
constexpr double ArrowSpace = 28;
constexpr double SwatchSize = 50;
constexpr int SwatchColumns = 9;
constexpr int TileColumns = 3;
constexpr double PickerHeight = 264;
constexpr double EditorWidth = 620;
const wchar_t* const EdgeNames[] = { L"Left", L"Top", L"Right", L"Bottom" };

struct Palette
{
    Color Text;
    Color SubtleText;
    Color Card;
    Color CardBorder;
    Color Control;
    Color ControlHover;
    Color ControlBorder;
    Color SwitchBorder;
    Color Popup;
    Color Screen;
    Color Accent;
    Color OnAccent;
    Color Workspace;
    Color Separator;
};

struct ValueView
{
    ToggleSwitch Switch{ nullptr };
    TextBlock State{ nullptr };
    ComboBox List{ nullptr };
    Slider Slide{ nullptr };
    std::vector<std::pair<Button, COLORREF>> Swatches;
};

struct RowView
{
    size_t Index = 0;
    TextBlock Description{ nullptr };
    ValueView Main;
};

struct TabView
{
    Button Item{ nullptr };
    Border Mark{ nullptr };
    TextBlock Label{ nullptr };
};

struct DialogView
{
    Grid Layer{ nullptr };
    TextBlock Title{ nullptr };
    Border Body{ nullptr };
    TextBlock Problem{ nullptr };
    Grid Buttons{ nullptr };
};

struct View
{
    Hosting::DesktopWindowXamlSource Source{ nullptr };
    ResourceDictionary Styles{ nullptr };
    Grid Root{ nullptr };
    Border Map{ nullptr };
    Border Body{ nullptr };
    TextBox Search{ nullptr };
    TextBlock Status{ nullptr };
    Border Notice{ nullptr };
    std::vector<TabView> Tabs;
    // The display that the page changes. Hidden when all displays share their settings.
    ComboBox Scopes{ nullptr };
    std::vector<RowView> Rows;
    DialogView Editor;
};

HWND PageWindow;
HWND Island;
SettingsHandler Handler;
SettingsModel Model;
std::wstring PageName;
std::set<int> Expanded;
// The ID of the display that the page changes, or empty for all displays.
std::wstring Scope;
std::vector<DisplayModel> ShownDisplays;
std::wstring ShownScope;
std::wstring Query;
std::wstring ShownPage;
std::wstring ShownQuery;

// The shortcut or taskbar folder in the editor. Its ID is 0 for a new one.
enum class StepInput { None, App, Website, Wait, Command };
bool EditorOpen;
bool EditorFolder;
// Icons in the editor that can change later.
std::vector<std::pair<Border, std::wstring>> StepIcons;
Border ShortcutIcon{ nullptr };
Border StepList{ nullptr };
bool EditorChanged;
Shortcut Draft;
StepInput Input;
std::wstring InputText;
std::wstring EditorProblem;
std::vector<InstalledApp> Apps;
Palette Colors;
// Rows that wait until the window is visible.
std::vector<size_t> LateRows;
bool Updating;
bool Transparent;

// Changes from sliders and the color picker, by setting and display. They are applied a few times a second.
std::map<std::pair<int, std::wstring>, int> Slides;

// Stays alive until the process ends. XAML does not support an early shutdown.
View* Current;

Color FromArgb(DWORD Value)
{
    return { static_cast<uint8_t>(Value >> 24), static_cast<uint8_t>(Value >> 16), static_cast<uint8_t>(Value >> 8), static_cast<uint8_t>(Value) };
}

Color FromColorRef(COLORREF Value) { return { 255, GetRValue(Value), GetGValue(Value), GetBValue(Value) }; }

Media::SolidColorBrush Fill(const Color& Value) { return Media::SolidColorBrush(Value); }

Palette ReadPalette()
{
    if (IsHighContrast())
    {
        const Color Back = FromColorRef(GetSysColor(COLOR_WINDOW));
        const Color Text = FromColorRef(GetSysColor(COLOR_WINDOWTEXT));
        return { Text, Text, Back, Text, Back, Back, Text, Text, Back, Back, FromColorRef(GetSysColor(COLOR_HIGHLIGHT)), FromColorRef(GetSysColor(COLOR_HIGHLIGHTTEXT)), Back, Text };
    }
    const bool Light = IsLightTheme();
    const Color Accent = FromColorRef(GetAccentColor(Light));
    const double Luminance = (0.2126 * Accent.R + 0.7152 * Accent.G + 0.0722 * Accent.B) / 255;
    const Color OnAccent = FromArgb(Luminance > 0.45 ? 0xFF000000 : 0xFFFFFFFF);
    if (Light)
    {
        return { FromArgb(0xE4000000), FromArgb(0x9E000000), FromArgb(0xB3FFFFFF), FromArgb(0x0F000000), FromArgb(0xB3FFFFFF), FromArgb(0x14000000),
            FromArgb(0x29000000), FromArgb(0x9C000000), FromArgb(0xFFF9F9F9), FromArgb(0xFFC8C8C8), Accent, OnAccent, FromArgb(0xFFE6E6E6), FromArgb(0x14000000) };
    }
    return { FromArgb(0xFFFFFFFF), FromArgb(0xC5FFFFFF), FromArgb(0x0DFFFFFF), FromArgb(0x19000000), FromArgb(0x0FFFFFFF), FromArgb(0x15FFFFFF),
        FromArgb(0x18FFFFFF), FromArgb(0x99FFFFFF), FromArgb(0xFF2C2C2C), FromArgb(0xFF2F2F2F), Accent, OnAccent, FromArgb(0xFF171717), FromArgb(0x60000000) };
}

std::wstring ToHex(const Color& Value)
{
    wchar_t Text[10];
    swprintf_s(Text, L"#%02X%02X%02X%02X", Value.A, Value.R, Value.G, Value.B);
    return Text;
}

// Gives the built-in controls the Windows 11 shape and colors.
ResourceDictionary CreateStyles()
{
    std::wstring Text = LR"(<ResourceDictionary xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation" xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml">
<CornerRadius x:Key="ControlCornerRadius">4</CornerRadius>
<CornerRadius x:Key="OverlayCornerRadius">8</CornerRadius>
<Thickness x:Key="ComboBoxDropdownBorderThickness">1</Thickness>
<SolidColorBrush x:Key="ComboBoxBackground" Color="{Control}"/>
<SolidColorBrush x:Key="ComboBoxBackgroundPointerOver" Color="{ControlHover}"/>
<SolidColorBrush x:Key="ComboBoxBackgroundPressed" Color="{ControlHover}"/>
<SolidColorBrush x:Key="ComboBoxBackgroundUnfocused" Color="{Control}"/>
<SolidColorBrush x:Key="ComboBoxBackgroundDisabled" Color="{Control}"/>
<SolidColorBrush x:Key="ComboBoxBorderBrush" Color="{ControlBorder}"/>
<SolidColorBrush x:Key="ComboBoxBorderBrushPointerOver" Color="{ControlBorder}"/>
<SolidColorBrush x:Key="ComboBoxBorderBrushPressed" Color="{ControlBorder}"/>
<SolidColorBrush x:Key="ComboBoxBorderBrushDisabled" Color="{ControlBorder}"/>
<SolidColorBrush x:Key="ComboBoxBackgroundBorderBrushFocused" Color="{Accent}"/>
<SolidColorBrush x:Key="ComboBoxBackgroundBorderBrushUnfocused" Color="{ControlBorder}"/>
<SolidColorBrush x:Key="ComboBoxForeground" Color="{Text}"/>
<SolidColorBrush x:Key="ComboBoxForegroundFocused" Color="{Text}"/>
<SolidColorBrush x:Key="ComboBoxForegroundFocusedPressed" Color="{Text}"/>
<SolidColorBrush x:Key="ComboBoxPlaceHolderForeground" Color="{SubtleText}"/>
<SolidColorBrush x:Key="ComboBoxPlaceHolderForegroundFocusedPressed" Color="{SubtleText}"/>
<SolidColorBrush x:Key="ComboBoxDropDownGlyphForeground" Color="{SubtleText}"/>
<SolidColorBrush x:Key="ComboBoxDropDownGlyphForegroundFocused" Color="{SubtleText}"/>
<SolidColorBrush x:Key="ComboBoxDropDownGlyphForegroundFocusedPressed" Color="{SubtleText}"/>
<SolidColorBrush x:Key="ComboBoxDropDownBackground" Color="{Popup}"/>
<SolidColorBrush x:Key="ComboBoxDropDownBorderBrush" Color="{ControlBorder}"/>
<SolidColorBrush x:Key="TextControlBackground" Color="{Control}"/>
<SolidColorBrush x:Key="TextControlBackgroundPointerOver" Color="{ControlHover}"/>
<SolidColorBrush x:Key="TextControlBackgroundFocused" Color="{Popup}"/>
<SolidColorBrush x:Key="TextControlForeground" Color="{Text}"/>
<SolidColorBrush x:Key="TextControlForegroundPointerOver" Color="{Text}"/>
<SolidColorBrush x:Key="TextControlForegroundFocused" Color="{Text}"/>
<SolidColorBrush x:Key="TextControlBorderBrush" Color="{ControlBorder}"/>
<SolidColorBrush x:Key="TextControlBorderBrushPointerOver" Color="{ControlBorder}"/>
<SolidColorBrush x:Key="TextControlBorderBrushFocused" Color="{Accent}"/>
<SolidColorBrush x:Key="TextControlPlaceholderForeground" Color="{SubtleText}"/>
<SolidColorBrush x:Key="TextControlPlaceholderForegroundPointerOver" Color="{SubtleText}"/>
<SolidColorBrush x:Key="TextControlPlaceholderForegroundFocused" Color="{SubtleText}"/>
<Style x:Key="ListItem" TargetType="ComboBoxItem">
 <Setter Property="Foreground" Value="{Text}"/>
 <Setter Property="MinHeight" Value="36"/>
 <Setter Property="FontSize" Value="14"/>
 <Setter Property="UseSystemFocusVisuals" Value="True"/>
 <Setter Property="Template"><Setter.Value><ControlTemplate TargetType="ComboBoxItem">
  <Grid Background="Transparent" Padding="4,2">
   <VisualStateManager.VisualStateGroups><VisualStateGroup x:Name="CommonStates">
    <VisualState x:Name="Normal"/>
    <VisualState x:Name="PointerOver"><VisualState.Setters><Setter Target="Back.Opacity" Value="1"/></VisualState.Setters></VisualState>
    <VisualState x:Name="Pressed"><VisualState.Setters><Setter Target="Back.Opacity" Value="0.7"/></VisualState.Setters></VisualState>
    <VisualState x:Name="Selected"><VisualState.Setters><Setter Target="Back.Opacity" Value="1"/><Setter Target="Mark.Opacity" Value="1"/></VisualState.Setters></VisualState>
    <VisualState x:Name="SelectedUnfocused"><VisualState.Setters><Setter Target="Back.Opacity" Value="1"/><Setter Target="Mark.Opacity" Value="1"/></VisualState.Setters></VisualState>
    <VisualState x:Name="SelectedPointerOver"><VisualState.Setters><Setter Target="Back.Opacity" Value="1"/><Setter Target="Mark.Opacity" Value="1"/></VisualState.Setters></VisualState>
    <VisualState x:Name="SelectedPressed"><VisualState.Setters><Setter Target="Back.Opacity" Value="0.7"/><Setter Target="Mark.Opacity" Value="1"/></VisualState.Setters></VisualState>
   </VisualStateGroup></VisualStateManager.VisualStateGroups>
   <Border x:Name="Back" Background="{ControlHover}" CornerRadius="4" Opacity="0"/>
   <Border x:Name="Mark" Width="3" Height="16" CornerRadius="1.5" Background="{Accent}" HorizontalAlignment="Left" Opacity="0"/>
   <ContentPresenter Margin="11,5,11,7" VerticalAlignment="Center" Content="{TemplateBinding Content}" ContentTemplate="{TemplateBinding ContentTemplate}"/>
  </Grid></ControlTemplate></Setter.Value></Setter>
</Style>
<Style x:Key="ScrollButton" TargetType="RepeatButton">
 <Setter Property="IsTabStop" Value="False"/>
 <Setter Property="Template"><Setter.Value><ControlTemplate TargetType="RepeatButton">
  <Grid Background="Transparent"><ContentPresenter Content="{TemplateBinding Content}" HorizontalAlignment="Center" VerticalAlignment="Center"/></Grid>
 </ControlTemplate></Setter.Value></Setter>
</Style>
<Style TargetType="ScrollBar">
 <Setter Property="MinWidth" Value="12"/>
 <Setter Property="IsTabStop" Value="False"/>
 <Setter Property="Template"><Setter.Value><ControlTemplate TargetType="ScrollBar">
  <Grid x:Name="Root">
   <VisualStateManager.VisualStateGroups>
    <VisualStateGroup x:Name="ScrollingIndicatorStates">
     <VisualState x:Name="TouchIndicator"/>
     <VisualState x:Name="MouseIndicator"/>
     <VisualState x:Name="NoIndicator"><VisualState.Setters><Setter Target="Root.Opacity" Value="0"/></VisualState.Setters></VisualState>
    </VisualStateGroup>
    <VisualStateGroup x:Name="ConsciousStates">
     <VisualState x:Name="Collapsed"/>
     <VisualState x:Name="CollapsedWithoutAnimation"/>
     <VisualState x:Name="Expanded"><VisualState.Setters><Setter Target="VerticalThumb.Width" Value="6"/><Setter Target="Track.Opacity" Value="1"/><Setter Target="VerticalSmallDecrease.Opacity" Value="1"/><Setter Target="VerticalSmallIncrease.Opacity" Value="1"/></VisualState.Setters></VisualState>
     <VisualState x:Name="ExpandedWithoutAnimation"><VisualState.Setters><Setter Target="VerticalThumb.Width" Value="6"/><Setter Target="Track.Opacity" Value="1"/><Setter Target="VerticalSmallDecrease.Opacity" Value="1"/><Setter Target="VerticalSmallIncrease.Opacity" Value="1"/></VisualState.Setters></VisualState>
    </VisualStateGroup>
   </VisualStateManager.VisualStateGroups>
   <Grid x:Name="VerticalRoot" Width="12" HorizontalAlignment="Right">
    <Grid.RowDefinitions><RowDefinition Height="Auto"/><RowDefinition Height="Auto"/><RowDefinition Height="Auto"/><RowDefinition Height="*"/><RowDefinition Height="Auto"/></Grid.RowDefinitions>
    <Border x:Name="Track" Grid.RowSpan="5" CornerRadius="6" Background="{Popup}" Opacity="0"/>
    <RepeatButton x:Name="VerticalSmallDecrease" Style="{StaticResource ScrollButton}" Height="16" Opacity="0"><FontIcon FontFamily="Segoe Fluent Icons" FontSize="8" Glyph="&#xEDDB;" Foreground="{SwitchBorder}"/></RepeatButton>
    <RepeatButton x:Name="VerticalLargeDecrease" Grid.Row="1" Style="{StaticResource ScrollButton}" Height="0"/>
    <Thumb x:Name="VerticalThumb" Grid.Row="2" Width="2" MinHeight="30" Margin="0,0,3,0" HorizontalAlignment="Right"><Thumb.Template><ControlTemplate TargetType="Thumb"><Border Background="{SwitchBorder}" CornerRadius="3"/></ControlTemplate></Thumb.Template></Thumb>
    <RepeatButton x:Name="VerticalLargeIncrease" Grid.Row="3" Style="{StaticResource ScrollButton}"/>
    <RepeatButton x:Name="VerticalSmallIncrease" Grid.Row="4" Style="{StaticResource ScrollButton}" Height="16" Opacity="0"><FontIcon FontFamily="Segoe Fluent Icons" FontSize="8" Glyph="&#xEDDC;" Foreground="{SwitchBorder}"/></RepeatButton>
   </Grid>
  </Grid></ControlTemplate></Setter.Value></Setter>
</Style>
<Style x:Key="Switch" TargetType="ToggleSwitch">
 <Setter Property="MinWidth" Value="0"/>
 <Setter Property="VerticalAlignment" Value="Center"/>
 <Setter Property="UseSystemFocusVisuals" Value="True"/>
 <Setter Property="FocusVisualMargin" Value="-6"/>
 <Setter Property="ManipulationMode" Value="System,TranslateX"/>
 <Setter Property="Template"><Setter.Value><ControlTemplate TargetType="ToggleSwitch">
  <Grid x:Name="Layout" Width="40" Height="20" Background="Transparent">
   <VisualStateManager.VisualStateGroups>
    <VisualStateGroup x:Name="CommonStates">
     <VisualState x:Name="Normal"/>
     <VisualState x:Name="PointerOver"><VisualState.Setters><Setter Target="Dot.Width" Value="14"/><Setter Target="Dot.Height" Value="14"/></VisualState.Setters></VisualState>
     <VisualState x:Name="Pressed"><VisualState.Setters><Setter Target="Dot.Width" Value="17"/><Setter Target="Dot.Height" Value="14"/></VisualState.Setters></VisualState>
     <VisualState x:Name="Disabled"><VisualState.Setters><Setter Target="Layout.Opacity" Value="0.4"/></VisualState.Setters></VisualState>
    </VisualStateGroup>
    <VisualStateGroup x:Name="ToggleStates">
     <VisualState x:Name="Dragging"/>
     <VisualState x:Name="Off"/>
     <VisualState x:Name="On"><Storyboard>
      <DoubleAnimation Storyboard.TargetName="KnobTranslateTransform" Storyboard.TargetProperty="X" To="20" Duration="0:0:0.12"/>
      <DoubleAnimation Storyboard.TargetName="SwitchKnobBounds" Storyboard.TargetProperty="Opacity" To="1" Duration="0:0:0.08"/>
      <ObjectAnimationUsingKeyFrames Storyboard.TargetName="Dot" Storyboard.TargetProperty="Background"><DiscreteObjectKeyFrame KeyTime="0" Value="{OnAccent}"/></ObjectAnimationUsingKeyFrames>
     </Storyboard></VisualState>
    </VisualStateGroup>
   </VisualStateManager.VisualStateGroups>
   <Border CornerRadius="10" BorderThickness="1" BorderBrush="{SwitchBorder}" Background="{Control}"/>
   <Border x:Name="SwitchKnobBounds" CornerRadius="10" Background="{Accent}" Opacity="0"/>
   <Grid x:Name="SwitchKnob" Width="20" Height="20" HorizontalAlignment="Left">
    <Grid.RenderTransform><TranslateTransform x:Name="KnobTranslateTransform"/></Grid.RenderTransform>
    <Border x:Name="Dot" Width="12" Height="12" CornerRadius="6" Background="{SubtleText}"/>
   </Grid>
   <Thumb x:Name="SwitchThumb" AutomationProperties.AccessibilityView="Raw"><Thumb.Template><ControlTemplate TargetType="Thumb"><Border Background="Transparent"/></ControlTemplate></Thumb.Template></Thumb>
  </Grid></ControlTemplate></Setter.Value></Setter>
</Style>
)";
    Text += std::wstring(LR"(<Style x:Key="Slide" )") + SliderLook + LR"(
<Style x:Key="Flat" TargetType="Button">
 <Setter Property="VerticalContentAlignment" Value="Center"/>
 <Setter Property="Padding" Value="0"/>
 <Setter Property="MinWidth" Value="0"/>
 <Setter Property="MinHeight" Value="0"/>
 <Setter Property="BorderThickness" Value="1"/>
 <Setter Property="BorderBrush" Value="{SwitchBorder}"/>
 <Setter Property="CornerRadius" Value="4"/>
 <Setter Property="UseSystemFocusVisuals" Value="True"/>
 <Setter Property="Template"><Setter.Value><ControlTemplate TargetType="Button"><Grid x:Name="Whole">
  <VisualStateManager.VisualStateGroups><VisualStateGroup x:Name="CommonStates">
   <VisualState x:Name="Normal"/>
   <VisualState x:Name="PointerOver"><VisualState.Setters><Setter Target="Over.Opacity" Value="0.1"/></VisualState.Setters></VisualState>
   <VisualState x:Name="Pressed"><VisualState.Setters><Setter Target="Over.Opacity" Value="0.06"/></VisualState.Setters></VisualState>
   <VisualState x:Name="Disabled"><VisualState.Setters><Setter Target="Whole.Opacity" Value="0.4"/></VisualState.Setters></VisualState>
  </VisualStateGroup></VisualStateManager.VisualStateGroups>
  <Border Background="{TemplateBinding Background}" BorderBrush="{TemplateBinding BorderBrush}" BorderThickness="{TemplateBinding BorderThickness}" CornerRadius="{TemplateBinding CornerRadius}"/>
  <Border x:Name="Over" Background="{Text}" CornerRadius="{TemplateBinding CornerRadius}" Opacity="0"/>
  <ContentPresenter Content="{TemplateBinding Content}" HorizontalAlignment="{TemplateBinding HorizontalContentAlignment}" VerticalAlignment="{TemplateBinding VerticalContentAlignment}"/>
 </Grid></ControlTemplate></Setter.Value></Setter>
</Style>
</ResourceDictionary>)";

    const std::pair<const wchar_t*, Color> Names[] = {
        { L"{Text}", Colors.Text }, { L"{SubtleText}", Colors.SubtleText }, { L"{Control}", Colors.Control },
        { L"{ControlHover}", Colors.ControlHover }, { L"{ControlBorder}", Colors.ControlBorder }, { L"{SwitchBorder}", Colors.SwitchBorder },
        { L"{Popup}", Colors.Popup }, { L"{Accent}", Colors.Accent }, { L"{OnAccent}", Colors.OnAccent }, { L"{Knob}", IsHighContrast() ? Colors.Popup : FromArgb(IsLightTheme() ? 0xFFFFFFFF : 0xFF454545) },
    };
    for (const auto& [Name, Value] : Names)
    {
        const std::wstring Hex = ToHex(Value);
        for (size_t At = Text.find(Name); At != std::wstring::npos; At = Text.find(Name, At + Hex.size())) Text.replace(At, wcslen(Name), Hex);
    }
    return Markup::XamlReader::Load(Text).as<ResourceDictionary>();
}

Style FindStyle(const wchar_t* Name) { return Current->Styles.Lookup(winrt::box_value(Name)).as<Style>(); }

TextBlock CreateText(const std::wstring& Text, double Size, const Color& Foreground, bool Strong = false)
{
    const wchar_t* Family = Size >= 20 ? L"Segoe UI Variable Display, Segoe UI" : Size <= 12 ? L"Segoe UI Variable Small, Segoe UI" : L"Segoe UI Variable Text, Segoe UI";
    TextBlock Block;
    Block.Text(Text);
    Block.FontFamily(Media::FontFamily(Family));
    Block.FontSize(Size);
    if (Strong) Block.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
    Block.Foreground(Fill(Foreground));
    Block.TextWrapping(TextWrapping::Wrap);
    return Block;
}

Border CreateCard(const UIElement& Content)
{
    Border Card;
    Card.Background(Fill(Colors.Card));
    Card.BorderBrush(Fill(Colors.CardBorder));
    Card.BorderThickness({ 1, 1, 1, 1 });
    Card.CornerRadius({ 4, 4, 4, 4 });
    Card.Padding({ 16, 12, 16, 12 });
    Card.Child(Content);
    return Card;
}

ComboBox CreateList()
{
    ComboBox List;
    // The width follows the text, as in Windows.
    List.MinWidth(130);
    List.HorizontalAlignment(HorizontalAlignment::Right);
    List.CornerRadius({ 4, 4, 4, 4 });
    List.BorderThickness({ 1, 1, 1, 1 });
    List.FontSize(14);
    List.VerticalAlignment(VerticalAlignment::Center);
    List.ItemContainerStyle(FindStyle(L"ListItem"));
    return List;
}

void AddColumn(const Grid& Target, GridUnitType Type)
{
    ColumnDefinition Column;
    Column.Width({ 1, Type });
    Target.ColumnDefinitions().Append(Column);
}

FontIcon CreateIcon(const wchar_t* Glyph, double Size, const Color& Foreground)
{
    FontIcon Icon;
    Icon.FontFamily(Media::FontFamily(L"Segoe Fluent Icons"));
    Icon.Glyph(Glyph);
    Icon.FontSize(Size);
    Icon.Foreground(Fill(Foreground));
    return Icon;
}

// Changes run after the control event ends, because they can rebuild the page.
void Submit(std::function<void()> Change)
{
    if (Updating || !PageWindow) return;
    auto Pending = std::make_unique<std::function<void()>>(std::move(Change));
    if (PostMessageW(PageWindow, ChangeMessage, 0, reinterpret_cast<LPARAM>(Pending.get()))) Pending.release();
}

void SetControlName(const DependencyObject& Control, const std::wstring& Name) { Automation::AutomationProperties::SetName(Control, Name); }

// Stores a value and opens the options of a setting that was just turned on.
void ChangeValue(int Id, const std::wstring& DeviceId, int Value)
{
    const auto Row = std::find_if(Model.Rows.begin(), Model.Rows.end(), [&](const RowModel& Item) { return Item.Id == Id; });
    if (Row != Model.Rows.end() && !Row->Choices.empty() && !Row->Value && Value) Expanded.insert(Id);
    Handler.SetValue(Id, DeviceId, Value);
}

// Settings without a value for each display always change all of them.
std::wstring GetRowScope(const RowModel& Row) { return Row.Displays.empty() ? L"" : Scope; }

// Gets the value of the chosen display, or of all displays together.
DisplayValue GetShownValue(const RowModel& Row)
{
    for (size_t Index = 0; Index < Model.Displays.size() && Index < Row.Displays.size(); Index++)
    {
        if (Model.Displays[Index].DeviceId == Scope) return { Row.Displays[Index].Value, Row.Displays[Index].Enabled && Row.Enabled };
    }
    return { Row.Value, Row.Enabled };
}

StackPanel CreateSwitch(const RowModel& Row, const std::wstring& DeviceId, const std::wstring& Name, ValueView& Entry)
{
    Entry.State = CreateText(L"", 14, Colors.Text);
    Entry.State.Margin({ 0, 0, 12, 0 });
    Entry.State.VerticalAlignment(VerticalAlignment::Center);
    Automation::AutomationProperties::SetAccessibilityView(Entry.State, Automation::Peers::AccessibilityView::Raw);

    Entry.Switch = ToggleSwitch();
    Entry.Switch.Style(FindStyle(L"Switch"));
    SetControlName(Entry.Switch, Name);
    Entry.Switch.Toggled([Id = Row.Id, DeviceId](const auto& Sender, const auto&)
    {
        const int Value = Sender.template as<ToggleSwitch>().IsOn();
        Submit([Id, DeviceId, Value] { ChangeValue(Id, DeviceId, Value); });
    });

    StackPanel Group;
    Group.Orientation(Orientation::Horizontal);
    Group.VerticalAlignment(VerticalAlignment::Center);
    Group.Children().Append(Entry.State);
    Group.Children().Append(Entry.Switch);
    return Group;
}

// Dragging sends many values, so collect them and apply a few times a second.
void SlideValue(int Id, const std::wstring& DeviceId, int Value)
{
    if (Updating || !PageWindow) return;
    if (Slides.empty()) SetTimer(PageWindow, SlideTimer, SlideInterval, nullptr);
    Slides[{ Id, DeviceId }] = Value;
}

void ApplySlides()
{
    std::map<std::pair<int, std::wstring>, int> Values;
    Values.swap(Slides);
    for (const auto& [Key, Value] : Values) Handler.SetValue(Key.first, Key.second, Value);
}

bool IsSliding(int Id) { return std::any_of(Slides.begin(), Slides.end(), [&](const auto& Entry) { return Entry.first.first == Id; }); }

Slider CreateSlider(const RowModel& Row, const std::wstring& DeviceId, const std::wstring& Name, ValueView& Entry)
{
    Entry.Slide = Slider();
    Entry.Slide.Style(FindStyle(L"Slide"));
    Entry.Slide.Width(200);
    Entry.Slide.VerticalAlignment(VerticalAlignment::Center);
    Entry.Slide.Maximum(Row.Highest);
    Entry.Slide.Minimum(Row.Lowest);
    Entry.Slide.SmallChange(1);
    Entry.Slide.LargeChange(std::max(1, (Row.Highest - Row.Lowest) / 10));
    SetControlName(Entry.Slide, Name);
    Entry.Slide.ValueChanged([Id = Row.Id, DeviceId](const auto&, const Primitives::RangeBaseValueChangedEventArgs& Change) { SlideValue(Id, DeviceId, static_cast<int>(Change.NewValue() + 0.5)); });
    return Entry.Slide;
}

ComboBox CreateChoices(const RowModel& Row, const std::wstring& DeviceId, const std::wstring& Name, ValueView& Entry)
{
    Entry.List = CreateList();
    Entry.List.PlaceholderText(L"Different");
    SetControlName(Entry.List, Name);
    std::vector<int> Values;
    for (const ChoiceModel& Choice : Row.Choices)
    {
        Entry.List.Items().Append(winrt::box_value(Choice.Name));
        Values.push_back(Choice.Value);
    }
    Entry.List.SelectionChanged([Id = Row.Id, DeviceId, Values](const auto& Sender, const auto&)
    {
        const int Index = Sender.template as<ComboBox>().SelectedIndex();
        if (Index < 0 || Index >= static_cast<int>(Values.size())) return;
        Submit([Id, DeviceId, Value = Values[static_cast<size_t>(Index)]] { ChangeValue(Id, DeviceId, Value); });
    });
    return Entry.List;
}

// The colors of the color page of Windows.
constexpr struct { const wchar_t* Name; DWORD Value; } WindowsColors[] = {
    { L"Yellow gold", 0xFFB900 }, { L"Gold", 0xFF8C00 }, { L"Orange bright", 0xF7630C }, { L"Orange dark", 0xCA5010 },
    { L"Rust", 0xDA3B01 }, { L"Pale rust", 0xEF6950 }, { L"Brick red", 0xD13438 }, { L"Mod red", 0xFF4343 },
    { L"Pale red", 0xE74856 }, { L"Red", 0xE81123 }, { L"Rose bright", 0xEA005E }, { L"Rose", 0xC30052 },
    { L"Plum light", 0xE3008C }, { L"Plum", 0xBF0077 }, { L"Orchid light", 0xC239B3 }, { L"Orchid", 0x9A0089 },
    { L"Blue", 0x0078D7 }, { L"Navy blue", 0x0063B1 }, { L"Purple shadow", 0x8E8CD8 }, { L"Purple shadow dark", 0x6B69D6 },
    { L"Iris pastel", 0x8764B8 }, { L"Iris spring", 0x744DA9 }, { L"Violet red light", 0xB146C2 }, { L"Violet red", 0x881798 },
    { L"Cool blue bright", 0x0099BC }, { L"Cool blue", 0x2D7D9A }, { L"Seafoam", 0x00B7C3 }, { L"Seafoam teal", 0x038387 },
    { L"Mint light", 0x00B294 }, { L"Mint dark", 0x018574 }, { L"Turf green", 0x00CC6A }, { L"Sport green", 0x10893E },
    { L"Gray", 0x7A7574 }, { L"Gray brown", 0x5D5A58 }, { L"Steel blue", 0x68768A }, { L"Metal blue", 0x515C6B },
    { L"Pale moss", 0x567C73 }, { L"Moss", 0x486860 }, { L"Meadow green", 0x498205 }, { L"Green", 0x107C10 },
    { L"Overcast", 0x767676 }, { L"Storm", 0x4C4A48 }, { L"Blue gray", 0x69797E }, { L"Gray dark", 0x4A5459 },
    { L"Liddy green", 0x647C64 }, { L"Sage", 0x525E54 }, { L"Camouflage desert", 0x847545 }, { L"Camouflage", 0x7E735F },
};

std::wstring GetColorName(COLORREF Value)
{
    for (const auto& Item : WindowsColors) if (Item.Value == (static_cast<DWORD>(GetRValue(Value)) << 16 | GetGValue(Value) << 8 | GetBValue(Value))) return Item.Name;
    return L"Color " + ToHex(FromColorRef(Value)).erase(1, 2);
}

StackPanel CreateSwatches(const std::vector<COLORREF>& Values, int Id, const std::wstring& DeviceId, ValueView& Entry)
{
    StackPanel Lines;
    Lines.Spacing(3);
    StackPanel Line{ nullptr };
    for (size_t Index = 0; Index < Values.size(); Index++)
    {
        if (Index % SwatchColumns == 0)
        {
            Line = StackPanel();
            Line.Orientation(Orientation::Horizontal);
            Line.Spacing(3);
            Lines.Children().Append(Line);
        }
        const COLORREF Value = Values[Index];
        Button Item;
        Item.Style(FindStyle(L"Flat"));
        Item.Width(SwatchSize);
        Item.Height(SwatchSize);
        Item.CornerRadius({ 4, 4, 4, 4 });
        Item.Background(Fill(FromColorRef(Value)));
        Item.BorderBrush(Fill(Colors.Text));
        Item.HorizontalContentAlignment(HorizontalAlignment::Right);
        Item.VerticalContentAlignment(VerticalAlignment::Top);
        SetControlName(Item, GetColorName(Value));
        ToolTipService::SetToolTip(Item, winrt::box_value(GetColorName(Value)));
        Item.Click([Id, DeviceId, Value](const auto&, const auto&)
        {
            Submit([Id, DeviceId, Value]
            {
                Handler.SetValue(Id, DeviceId, static_cast<int>(Value));
                Handler.KeepColor(Value);
            });
        });
        Line.Children().Append(Item);
        Entry.Swatches.push_back({ Item, Value });
    }
    return Lines;
}

// Marks the chosen color with a frame and a check mark.
void ShowSwatch(const Button& Item, bool Chosen)
{
    const double Frame = Chosen ? 2 : 0;
    Item.BorderThickness({ Frame, Frame, Frame, Frame });
    Automation::AutomationProperties::SetItemStatus(Item, Chosen ? L"Selected" : L"");
    if (!Chosen)
    {
        Item.Content(nullptr);
        return;
    }
    Border Corner;
    Corner.Width(20);
    Corner.Height(20);
    Corner.Background(Fill(Colors.Text));
    Corner.Child(CreateIcon(L"\uE73E", 12, IsLightTheme() ? FromArgb(0xFFFFFFFF) : FromArgb(0xFF000000)));
    Item.Content(Corner);
}

void RestoreColor(const RowModel& Row, const std::wstring& DeviceId)
{
    if (Row.Value != RowModel::Mixed && DeviceId.empty()) return Handler.SetValue(Row.Id, DeviceId, Row.Value);
    for (size_t Index = 0; Index < Model.Displays.size() && Index < Row.Displays.size(); Index++)
    {
        if (DeviceId.empty() || Model.Displays[Index].DeviceId == DeviceId) Handler.SetValue(Row.Id, Model.Displays[Index].DeviceId, Row.Displays[Index].Value);
    }
}

// Creates a dialog that looks like the ones in Windows.
DialogView CreateDialogView(double Width, std::function<void()> Cancel)
{
    DialogView Dialog;
    Dialog.Title = CreateText(L"", 20, Colors.Text, true);
    Dialog.Body = Border();
    Dialog.Body.Margin({ 0, 14, 0, 0 });
    StackPanel Main;
    Main.Padding({ 24, 24, 24, 24 });
    Main.Children().Append(Dialog.Title);
    Main.Children().Append(Dialog.Body);
    ScrollViewer Scroller;
    Scroller.VerticalScrollBarVisibility(ScrollBarVisibility::Auto);
    Scroller.Content(Main);

    Dialog.Problem = CreateText(L"", 14, Colors.Accent);
    Dialog.Problem.Margin({ 0, 0, 0, 12 });
    Dialog.Problem.Visibility(Visibility::Collapsed);
    Automation::AutomationProperties::SetLiveSetting(Dialog.Problem, Automation::Peers::AutomationLiveSetting::Polite);
    Dialog.Buttons = Grid();
    Dialog.Buttons.ColumnSpacing(8);
    StackPanel Foot;
    Foot.Padding({ 24, 24, 24, 24 });
    Foot.CornerRadius({ 0, 0, 7, 7 });
    Foot.Background(Fill(FromArgb(IsHighContrast() ? 0 : IsLightTheme() ? 0x06000000 : 0x40000000)));
    Foot.BorderBrush(Fill(Colors.Separator));
    Foot.BorderThickness({ 0, 1, 0, 0 });
    Foot.Children().Append(Dialog.Problem);
    Foot.Children().Append(Dialog.Buttons);

    Grid Content;
    Content.RowDefinitions().Append(RowDefinition());
    RowDefinition Last;
    Last.Height({ 1, GridUnitType::Auto });
    Content.RowDefinitions().Append(Last);
    Grid::SetRow(Foot, 1);
    Content.Children().Append(Scroller);
    Content.Children().Append(Foot);
    Border Frame;
    Frame.Width(Width);
    Frame.CornerRadius({ 8, 8, 8, 8 });
    Frame.Background(Fill(Colors.Popup));
    Frame.BorderBrush(Fill(Colors.ControlBorder));
    Frame.BorderThickness({ 1, 1, 1, 1 });
    Frame.Margin({ 0, 16, 0, 16 });
    Frame.HorizontalAlignment(HorizontalAlignment::Center);
    Frame.VerticalAlignment(VerticalAlignment::Center);
    Frame.Child(Content);

    Dialog.Layer = Grid();
    Dialog.Layer.Background(Fill(FromArgb(0x4D000000)));
    Dialog.Layer.TabFocusNavigation(Input::KeyboardNavigationMode::Cycle);
    Dialog.Layer.KeyDown([Cancel = std::move(Cancel)](const auto&, const Input::KeyRoutedEventArgs& Event)
    {
        if (Event.Key() != winrt::Windows::System::VirtualKey::Escape) return;
        Event.Handled(true);
        Cancel();
    });
    Grid::SetRowSpan(Dialog.Layer, 2);
    Dialog.Layer.Children().Append(Frame);
    Current->Root.Children().Append(Dialog.Layer);
    return Dialog;
}

void AddDialogButton(const DialogView& Dialog, const std::wstring& Name, bool Main, std::function<void()> Click)
{
    const int Column = static_cast<int>(Dialog.Buttons.Children().Size());
    AddColumn(Dialog.Buttons, GridUnitType::Star);
    Button Item;
    Item.Style(FindStyle(L"Flat"));
    Item.Height(32);
    Item.Background(Fill(Main ? Colors.Accent : Colors.Control));
    Item.BorderBrush(Fill(Colors.ControlBorder));
    Item.HorizontalAlignment(HorizontalAlignment::Stretch);
    Item.HorizontalContentAlignment(HorizontalAlignment::Center);
    Item.Content(CreateText(Name, 14, Main ? Colors.OnAccent : Colors.Text));
    SetControlName(Item, Name);
    Item.Click([Click = std::move(Click)](const auto&, const auto&) { Click(); });
    Grid::SetColumn(Item, Column);
    Dialog.Buttons.Children().Append(Item);
}

void RemoveDialog(const Grid& Layer)
{
    uint32_t Place = 0;
    if (Layer && Current->Root && Current->Root.Children().IndexOf(Layer, Place)) Current->Root.Children().RemoveAt(Place);
}

// Opens the color picker of Windows in a dialog. The taskbar changes while the user drags.
void OpenPicker(const Button& Opener, const RowModel& Row, const std::wstring& DeviceId)
{
    const int Shown = GetShownValue(Row).Value;
    ColorPicker Picker;
    Picker.IsAlphaEnabled(false);
    Picker.IsMoreButtonVisible(true);
    Picker.HorizontalAlignment(HorizontalAlignment::Left);
    Picker.Color(Shown == RowModel::Mixed ? FromArgb(0xFFFFFFFF) : FromColorRef(static_cast<COLORREF>(Shown)));
    Picker.ColorChanged([Id = Row.Id, DeviceId](const auto&, const ColorChangedEventArgs& Change)
    {
        const Color Value = Change.NewColor();
        SlideValue(Id, DeviceId, static_cast<int>(RGB(Value.R, Value.G, Value.B)));
    });

    const auto Layer = std::make_shared<winrt::weak_ref<Grid>>();
    const auto Close = [Layer, Opener]
    {
        RemoveDialog(Layer->get());
        Opener.Focus(FocusState::Pointer);
        Slides.clear();
    };
    const auto Cancel = [Close, Row, DeviceId] { Submit([Close, Row, DeviceId] { Close(); RestoreColor(Row, DeviceId); }); };
    const auto Accept = [Close, Id = Row.Id, DeviceId, Picker]
    {
        const Color Value = Picker.Color();
        Submit([Close, Id, DeviceId, Value = RGB(Value.R, Value.G, Value.B)]
        {
            Close();
            Handler.SetValue(Id, DeviceId, static_cast<int>(Value));
            Handler.KeepColor(Value);
        });
    };

    const DialogView Dialog = CreateDialogView(440, Cancel);
    *Layer = winrt::make_weak(Dialog.Layer);
    Dialog.Title.Text(L"Choose a custom color");
    Dialog.Body.Child(Picker);
    AddDialogButton(Dialog, L"Done", false, Accept);
    AddDialogButton(Dialog, L"Cancel", false, Cancel);
    Picker.Loaded([](const auto& Sender, const auto&) { Sender.template as<ColorPicker>().Focus(FocusState::Programmatic); });
}

// Shows the recent colors, the colors of Windows and a way to any other color.
StackPanel CreateColors(const RowModel& Row, ValueView& Entry)
{
    const std::wstring DeviceId = GetRowScope(Row);
    StackPanel Samples;
    Samples.Padding({ RowInset, 8, 16, 22 });
    Samples.BorderBrush(Fill(Colors.Separator));
    Samples.BorderThickness({ 0, 1, 0, 0 });
    const auto Add = [&](const wchar_t* Title, const std::vector<COLORREF>& Values)
    {
        TextBlock Label = CreateText(Title, 14, Colors.Text);
        Label.Margin({ 0, Samples.Children().Size() ? 31.0 : 0.0, 0, 6 });
        Samples.Children().Append(Label);
        Samples.Children().Append(CreateSwatches(Values, Row.Id, DeviceId, Entry));
    };
    if (!Model.RecentColors.empty()) Add(L"Recent colors", Model.RecentColors);
    std::vector<COLORREF> Fixed;
    for (const auto& [Name, Value] : WindowsColors) Fixed.push_back(RGB(Value >> 16, (Value >> 8) & 0xFF, Value & 0xFF));
    Add(L"Windows colors", Fixed);

    TextBlock Label = CreateText(L"Custom colors", 14, Colors.Text);
    Label.VerticalAlignment(VerticalAlignment::Center);
    TextBlock Text = CreateText(L"View colors", 14, Colors.Text);
    Text.Margin({ 12, 0, 12, 1 });
    Button View;
    View.Style(FindStyle(L"Flat"));
    View.MinWidth(130);
    View.Height(32);
    View.Background(Fill(Colors.Control));
    View.BorderBrush(Fill(Colors.ControlBorder));
    View.HorizontalContentAlignment(HorizontalAlignment::Center);
    View.HorizontalAlignment(HorizontalAlignment::Right);
    View.Content(Text);
    SetControlName(View, Row.Title + L", view colors");
    View.Click([Id = Row.Id, DeviceId](const auto& Sender, const auto&)
    {
        const auto Now = std::find_if(Model.Rows.begin(), Model.Rows.end(), [&](const RowModel& Item) { return Item.Id == Id; });
        if (Now != Model.Rows.end()) OpenPicker(Sender.template as<Button>(), *Now, DeviceId);
    });
    Grid Custom;
    Custom.MinHeight(50);
    Custom.Padding({ RowInset, 8, 16 + ArrowSpace, 8 });
    Custom.BorderBrush(Fill(Colors.Separator));
    Custom.BorderThickness({ 0, 1, 0, 0 });
    Custom.Children().Append(Label);
    Custom.Children().Append(View);
    StackPanel Content;
    Content.Children().Append(Samples);
    Content.Children().Append(Custom);
    return Content;
}

Button CreateButton(const std::wstring& Text, bool Main, std::function<void()> Click, const wchar_t* Glyph = nullptr);

FrameworkElement CreateControl(const RowModel& Row, const std::wstring& DeviceId, const std::wstring& Name, ValueView& Entry)
{
    if (!Row.Button.empty())
    {
        Button Item = CreateButton(Row.Button, false, [Id = Row.Id] { Handler.Press(Id, PageWindow); });
        Item.MinWidth(130);
        Item.HorizontalContentAlignment(HorizontalAlignment::Center);
        Item.Margin({ 0, 0, 0, 0 });
        SetControlName(Item, Name + L", " + Row.Button);
        return Item;
    }
    if (Row.Highest) return CreateSlider(Row, DeviceId, Name, Entry);
    if (Row.Choices.empty()) return CreateSwitch(Row, DeviceId, Name, Entry);
    return CreateChoices(Row, DeviceId, Name, Entry);
}

bool ContainsText(const std::wstring& Text, const std::wstring& Part)
{
    return FindStringOrdinal(FIND_FROMSTART, Text.c_str(), static_cast<int>(Text.size()), Part.c_str(), static_cast<int>(Part.size()), TRUE) >= 0;
}

Button CreateExpander(const RowModel& Row, const StackPanel& Panel, const Grid& Line)
{
    // A search opens a card when the match is inside.
    const bool Found = !Query.empty() && !ContainsText(Row.Title, Query) && std::any_of(Model.Rows.begin(), Model.Rows.end(), [&](const RowModel& Item) { return Item.Parent == Row.Id && ContainsText(Item.Title, Query); });
    const bool Open = Found || Expanded.count(Row.Id) != 0;
    Panel.Visibility(Open ? Visibility::Visible : Visibility::Collapsed);
    Button Expander;
    Expander.Style(FindStyle(L"Flat"));
    Expander.Background(Fill(FromArgb(0)));
    Expander.BorderThickness({ 0, 0, 0, 0 });
    Expander.Width(32);
    Expander.Height(32);
    Expander.Margin({ 4, 0, -8, 0 });
    Expander.HorizontalContentAlignment(HorizontalAlignment::Center);
    const FontIcon Arrow = CreateIcon(Open ? L"\uE70E" : L"\uE70D", 12, Colors.Text);
    Expander.Content(Arrow);
    SetControlName(Expander, Row.Title + (Open ? L", hide options" : L", show options"));
    const auto Toggle = [Id = Row.Id, Title = Row.Title, Panel, Arrow, Button = winrt::make_weak(Expander)]
    {
        const auto Expander = Button.get();
        if (!Expander) return;
        const bool Show = Panel.Visibility() == Visibility::Collapsed;
        if (Show) Expanded.insert(Id);
        else Expanded.erase(Id);
        Panel.Visibility(Show ? Visibility::Visible : Visibility::Collapsed);
        Arrow.Glyph(Show ? L"\uE70E" : L"\uE70D");
        SetControlName(Expander, Title + (Show ? L", hide options" : L", show options"));
    };
    Expander.Click([Toggle](const auto&, const auto&) { Toggle(); });
    // The whole card opens too, except its controls.
    Line.Background(Fill(FromArgb(0)));
    Line.Tapped([Toggle](const auto&, const Input::TappedRoutedEventArgs& Event)
    {
        for (auto Item = Event.OriginalSource().try_as<DependencyObject>(); Item; Item = Media::VisualTreeHelper::GetParent(Item))
        {
            if (Item.try_as<ToggleSwitch>() || Item.try_as<ComboBox>() || Item.try_as<Primitives::ButtonBase>() || Item.try_as<Slider>()) return;
        }
        Toggle();
    });
    return Expander;
}

Grid CreateLine(const RowModel& Row, size_t Index)
{
    Grid Layout;
    for (const GridUnitType Type : { GridUnitType::Auto, GridUnitType::Star, GridUnitType::Auto, GridUnitType::Auto }) AddColumn(Layout, Type);
    if (Row.Parent)
    {
        Layout.MinHeight(Row.Choices.empty() && !Row.Highest ? 58 : 50);
        Layout.Padding({ RowInset, 8, 16 + ArrowSpace, 8 });
        Layout.BorderBrush(Fill(Colors.Separator));
        Layout.BorderThickness({ 0, 1, 0, 0 });
        if (Row.Icon[0])
        {
            const FontIcon Icon = CreateIcon(Row.Icon, 18, Colors.Text);
            Icon.Margin({ 1, 0, 13, 0 });
            Layout.Children().Append(Icon);
        }
    }
    else
    {
        Layout.MinHeight(67);
        Layout.Padding({ 16, 12, 16, 12 });
        const FontIcon Icon = CreateIcon(Row.Icon, 20, Colors.Text);
        Icon.Margin({ 2, 0, 20, 0 });
        Layout.Children().Append(Icon);
    }
    RowView Entry;
    Entry.Index = Index;
    Entry.Description = CreateText(L"", 12, Colors.SubtleText);
    StackPanel Labels;
    Labels.VerticalAlignment(VerticalAlignment::Center);
    Labels.Margin({ 0, 0, 16, 0 });
    Labels.Children().Append(CreateText(Row.Title, 14, Colors.Text));
    Labels.Children().Append(Entry.Description);
    Grid::SetColumn(Labels, 1);
    Layout.Children().Append(Labels);

    if (!Row.Header)
    {
        const FrameworkElement Control = CreateControl(Row, GetRowScope(Row), Row.Title, Entry.Main);
        Grid::SetColumn(Control, 2);
        Layout.Children().Append(Control);
    }
    Current->Rows.push_back(Entry);
    return Layout;
}

UIElement CreateOption(const RowModel& Row, size_t Index)
{
    if (!Row.Swatches) return CreateLine(Row, Index);
    RowView Entry;
    Entry.Index = Index;
    const StackPanel Content = CreateColors(Row, Entry.Main);
    Current->Rows.push_back(Entry);
    return Content;
}

Border CreateRow(const RowModel& Row, size_t Index)
{
    StackPanel Content;
    const Grid Main = CreateLine(Row, Index);
    Content.Children().Append(Main);
    StackPanel Panel;
    for (size_t Other = 0; Other < Model.Rows.size(); Other++) if (Model.Rows[Other].Parent == Row.Id) Panel.Children().Append(CreateOption(Model.Rows[Other], Other));
    if (Panel.Children().Size())
    {
        Media::Animation::TransitionCollection Transitions;
        Media::Animation::EntranceThemeTransition Entrance;
        Entrance.FromHorizontalOffset(0);
        Entrance.FromVerticalOffset(-12);
        Transitions.Append(Entrance);
        Panel.ChildrenTransitions(Transitions);
        const Button Expander = CreateExpander(Row, Panel, Main);
        Grid::SetColumn(Expander, 3);
        Main.Children().Append(Expander);
        Content.Children().Append(Panel);
    }
    Border Card = CreateCard(Content);
    Card.Padding({ 0, 0, 0, 0 });
    return Card;
}

void Place(const Canvas& Map, const FrameworkElement& Element, double Left, double Top, double Width, double Height)
{
    Element.Width(std::max(1.0, Width));
    Element.Height(std::max(1.0, Height));
    Canvas::SetLeft(Element, Left);
    Canvas::SetTop(Element, Top);
    Map.Children().Append(Element);
}

// Whether displays can have their own settings.
bool CanScope() { return Model.Displays.size() > 1 && std::any_of(Model.Rows.begin(), Model.Rows.end(), [](const RowModel& Row) { return !Row.Displays.empty(); }); }

// A few dots make the strip look like a taskbar.
StackPanel CreateStripIcons(bool Vertical, double Thick, const Color& Foreground)
{
    StackPanel Icons;
    Icons.Orientation(Vertical ? Orientation::Vertical : Orientation::Horizontal);
    const double Size = std::max(2.0, Thick * 0.3);
    for (int Index = 0; Index < 4; Index++)
    {
        Border Icon;
        Icon.Width(Size);
        Icon.Height(Size);
        Icon.Margin({ Size * 0.4, Size * 0.4, Size * 0.4, Size * 0.4 });
        Icon.CornerRadius({ Size / 4, Size / 4, Size / 4, Size / 4 });
        Icon.Background(Fill(Foreground));
        Icons.Children().Append(Icon);
    }
    return Icons;
}

void AddDisplay(const Canvas& Map, const DisplayModel& Display, double Left, double Top, double Width, double Height)
{
    const double Shortest = std::min(Width, Height);
    const bool Chosen = Scope == Display.DeviceId;
    TextBlock Number = CreateText(Display.Number, std::clamp(Shortest * 0.2, 9.0, 26.0), Colors.Text);
    Button Screen;
    Screen.Style(FindStyle(L"Flat"));
    Screen.Background(Fill(Colors.Screen));
    Screen.CornerRadius({ 4, 4, 4, 4 });
    Screen.HorizontalContentAlignment(HorizontalAlignment::Center);
    Screen.IsTabStop(CanScope());
    Screen.Content(Number);
    const double Frame = Chosen ? 2 : IsHighContrast() ? 1 : 0;
    Screen.BorderBrush(Fill(Colors.Text));
    Screen.BorderThickness({ Frame, Frame, Frame, Frame });
    SetControlName(Screen, L"Display " + Display.Number + (Chosen ? L", selected" : L""));
    if (CanScope()) Screen.Click([Id = Display.DeviceId](const auto&, const auto&) { Submit([Id] { Scope = Scope == Id ? L"" : Id; }); });
    Place(Map, Screen, Left, Top, Width, Height);

    const double Inset = std::min(6.0, Shortest * 0.05);
    const double Thick = std::min(20.0, Shortest * 0.18);
    const double InnerWidth = Width - 2 * Inset;
    const double InnerHeight = Height - 2 * Inset;
    Color Outline = Colors.Text;
    if (!IsHighContrast()) Outline.A = 0x50;
    Left += Inset;
    Top += Inset;
    for (DWORD Edge = 0; Edge < ARRAYSIZE(EdgeNames); Edge++)
    {
        const bool Used = Display.Edge == Edge;
        const bool Vertical = Edge % 2 == 0;
        const double Border = Used ? 0 : 1;
        Button Strip;
        Strip.Style(FindStyle(L"Flat"));
        Strip.Background(Fill(Used ? Colors.Accent : FromArgb(0)));
        Strip.BorderBrush(Fill(Outline));
        Strip.BorderThickness({ Border, Border, Border, Border });
        Strip.HorizontalContentAlignment(HorizontalAlignment::Center);
        if (Used) Strip.Content(CreateStripIcons(Vertical, Thick, Colors.OnAccent));
        SetControlName(Strip, L"Display " + Display.Number + L", " + EdgeNames[Edge] + (Used ? L", selected" : L""));
        Strip.Click([Id = Display.DeviceId, Edge](const auto&, const auto&) { Submit([Id, Edge] { Handler.SetEdge(Id, Edge); }); });
        switch (Edge)
        {
        case 0: Place(Map, Strip, Left, Top, Thick, InnerHeight); break;
        case 1: Place(Map, Strip, Left + Thick + 3, Top, InnerWidth - 2 * Thick - 6, Thick); break;
        case 2: Place(Map, Strip, Left + InnerWidth - Thick, Top, Thick, InnerHeight); break;
        default: Place(Map, Strip, Left + Thick + 3, Top + InnerHeight - Thick, InnerWidth - 2 * Thick - 6, Thick); break;
        }
    }
}

// Draws the displays in the same arrangement as in Windows.
Border CreateMap()
{
    RECT Desktop = Model.Displays[0].Bounds;
    for (const DisplayModel& Display : Model.Displays) UnionRect(&Desktop, &Desktop, &Display.Bounds);
    const double Width = Desktop.right - Desktop.left;
    const double Height = Desktop.bottom - Desktop.top;
    const double Ratio = std::min(MapWidth / Width, MapHeight / Height);
    const double OffsetX = (MapWidth - Width * Ratio) / 2;
    const double OffsetY = (MapHeight - Height * Ratio) / 2;
    constexpr double Space = 1;

    Canvas Map;
    Map.Width(MapWidth);
    Map.Height(MapHeight);
    for (const DisplayModel& Display : Model.Displays)
    {
        const RECT& Bounds = Display.Bounds;
        AddDisplay(Map, Display, OffsetX + (Bounds.left - Desktop.left) * Ratio + Space, OffsetY + (Bounds.top - Desktop.top) * Ratio + Space,
            (Bounds.right - Bounds.left) * Ratio - 2 * Space, (Bounds.bottom - Bounds.top) * Ratio - 2 * Space);
    }
    Viewbox Scaler;
    Scaler.StretchDirection(StretchDirection::DownOnly);
    Scaler.Child(Map);

    Border Card = CreateCard(Scaler);
    Card.Background(Fill(Colors.Workspace));
    Card.BorderBrush(Fill(Colors.ControlBorder));
    Card.Padding({ 16, 28, 16, 28 });
    return Card;
}

// Lets the user change all displays or only one.
void UpdateScopes()
{
    if (!CanScope() || std::none_of(Model.Displays.begin(), Model.Displays.end(), [](const DisplayModel& Display) { return Display.DeviceId == Scope; })) Scope.clear();
    Current->Scopes.Visibility(CanScope() ? Visibility::Visible : Visibility::Collapsed);
    Current->Scopes.Items().Clear();
    Current->Scopes.Items().Append(winrt::box_value(L"All displays"));
    int Chosen = 0;
    for (size_t Index = 0; Index < Model.Displays.size(); Index++)
    {
        Current->Scopes.Items().Append(winrt::box_value(L"Display " + Model.Displays[Index].Number));
        if (Model.Displays[Index].DeviceId == Scope) Chosen = static_cast<int>(Index) + 1;
    }
    Current->Scopes.SelectedIndex(Chosen);
}

void ShowMap()
{
    ShownDisplays = Model.Displays;
    ShownScope = Scope;
    UpdateScopes();
    Current->Map.Child(Model.Displays.empty() ? nullptr : CreateMap());
}

void UpdateValue(const ValueView& Entry, const RowModel& Row, int Value, bool Enabled)
{
    if (!Row.Button.empty()) return;
    if (Entry.Slide)
    {
        Entry.Slide.IsEnabled(Enabled);
        if (IsSliding(Row.Id)) return;
        Entry.Slide.Value(Value == RowModel::Mixed ? (Row.Lowest + Row.Highest) / 2 : Value);
        return;
    }
    if (Row.Swatches)
    {
        for (const auto& [Item, Sample] : Entry.Swatches) ShowSwatch(Item, Value != RowModel::Mixed && Sample == static_cast<COLORREF>(Value));
        return;
    }
    if (Entry.Switch)
    {
        Entry.Switch.IsOn(Value > 0);
        Entry.Switch.IsEnabled(Enabled);
        Entry.State.Text(Value == RowModel::Mixed ? L"Different" : Value ? L"On" : L"Off");
        return;
    }
    for (uint32_t Choice = 0; Choice < Row.Choices.size(); Choice++)
    {
        const std::wstring& Name = Row.Choices[Choice].Name;
        if (winrt::unbox_value<winrt::hstring>(Entry.List.Items().GetAt(Choice)) != Name) Entry.List.Items().SetAt(Choice, winrt::box_value(Name));
    }
    const auto Found = std::find_if(Row.Choices.begin(), Row.Choices.end(), [&](const ChoiceModel& Choice) { return Choice.Value == Value; });
    Entry.List.SelectedIndex(Found == Row.Choices.end() ? -1 : static_cast<int>(Found - Row.Choices.begin()));
    Entry.List.IsEnabled(Enabled);
}

void UpdateRow(const RowView& Entry, const RowModel& Row)
{
    // With one display chosen, make clear which settings still apply to all of them.
    const bool Shared = !Scope.empty() && Row.Displays.empty() && !Row.Parent && Row.Button.empty() && Row.Group != Model.ShortcutGroup;
    const std::wstring Description = Shared ? L"This always changes all displays" : Row.Description;
    const DisplayValue Shown = GetShownValue(Row);
    if (!Row.Header) UpdateValue(Entry.Main, Row, Shown.Value, Shown.Enabled);
    if (!Entry.Description) return;
    Entry.Description.Text(Description);
    Entry.Description.Visibility(Description.empty() ? Visibility::Collapsed : Visibility::Visible);
}

// Shows the values of the model in the existing controls.
void UpdateControls()
{
    // A pending rebuild leaves controls that no longer match the model.
    if (std::any_of(Current->Rows.begin(), Current->Rows.end(), [](const RowView& Entry) { return Entry.Index >= Model.Rows.size(); })) return;

    Updating = true;
    if (ShownDisplays != Model.Displays || ShownScope != Scope) ShowMap();
    for (const RowView& Entry : Current->Rows) UpdateRow(Entry, Model.Rows[Entry.Index]);
    Current->Status.Text(Model.Status);
    Current->Notice.Visibility(Model.Status.empty() ? Visibility::Collapsed : Visibility::Visible);
    Updating = false;
}

bool MatchesSearch(const RowModel& Row)
{
    if (std::any_of(Model.Rows.begin(), Model.Rows.end(), [&](const RowModel& Option) { return Option.Parent == Row.Id && MatchesSearch(Option); })) return true;
    return ContainsText(Row.Title, Query) || ContainsText(Row.Description, Query) || ContainsText(Row.Group, Query) ||
        std::any_of(Row.Choices.begin(), Row.Choices.end(), [](const ChoiceModel& Choice) { return ContainsText(Choice.Name, Query); });
}

TextBlock CreateHint(const std::wstring& Text, double Bottom)
{
    TextBlock Hint = CreateText(Text, 12, Colors.SubtleText);
    Hint.Margin({ 1, 0, 0, Bottom });
    return Hint;
}

void AddHeader(const StackPanel& Body, const std::wstring& Title, const std::wstring& Hint, double Top)
{
    TextBlock Header = CreateText(Title, 14, Colors.Text, true);
    Header.Margin({ 1, Top, 0, Hint.empty() ? 6.0 : 0.0 });
    Body.Children().Append(Header);
    if (!Hint.empty()) Body.Children().Append(CreateHint(Hint, 4));
}

void AddRow(const StackPanel& Body, size_t Index, bool Search)
{
    const RowModel& Row = Model.Rows[Index];
    if (!Search && !Row.Section.empty()) AddHeader(Body, Row.Section, Row.SectionHint, 20);
    Body.Children().Append(CreateRow(Row, Index));
}

void AddRows(const StackPanel& Body, const std::wstring& Group, bool Search)
{
    // A window that opens shows the rows that it has room for first.
    const bool Late = !Search && !IsWindowVisible(PageWindow);
    bool First = true;
    for (size_t Index = 0; Index < Model.Rows.size(); Index++)
    {
        const RowModel& Row = Model.Rows[Index];
        if (Row.Group != Group || Row.Parent || (Search && !MatchesSearch(Row))) continue;
        if (First && Search)
        {
            TextBlock Header = CreateText(Group, 14, Colors.Text, true);
            Header.Margin({ 1, 12, 0, 4 });
            Body.Children().Append(Header);
        }
        First = false;
        if (Late && Body.Children().Size() > FirstRows)
        {
            LateRows.push_back(Index);
            continue;
        }
        AddRow(Body, Index, Search);
    }
}

Button CreateButton(const std::wstring& Text, bool Main, std::function<void()> Click, const wchar_t* Glyph)
{
    const Color Foreground = Main ? Colors.OnAccent : Colors.Text;
    StackPanel Content;
    Content.Orientation(Orientation::Horizontal);
    Content.Margin({ 12, 0, 12, 1 });
    if (Glyph)
    {
        const FontIcon Icon = CreateIcon(Glyph, 14, Foreground);
        Icon.Margin({ 0, 1, 8, 0 });
        Content.Children().Append(Icon);
    }
    Content.Children().Append(CreateText(Text, 14, Foreground));
    Button Item;
    Item.Style(FindStyle(L"Flat"));
    Item.Height(32);
    Item.Background(Fill(Main ? Colors.Accent : Colors.Control));
    Item.BorderBrush(Fill(Colors.ControlBorder));
    Item.Margin({ 0, 0, 8, 0 });
    Item.Content(Content);
    SetControlName(Item, Text);
    Item.Click([Click = std::move(Click)](const auto&, const auto&) { Submit(Click); });
    return Item;
}

Button CreateIconButton(const wchar_t* Glyph, const std::wstring& Name, std::function<void()> Click)
{
    Button Item;
    Item.Style(FindStyle(L"Flat"));
    Item.Width(32);
    Item.Height(32);
    Item.Background(Fill(FromArgb(0)));
    Item.BorderThickness({ 0, 0, 0, 0 });
    Item.Content(CreateIcon(Glyph, 12, Colors.SubtleText));
    SetControlName(Item, Name);
    ToolTipService::SetToolTip(Item, winrt::box_value(Name));
    Item.Click([Click = std::move(Click)](const auto&, const auto&) { Submit(Click); });
    return Item;
}

TextBlock CreateLabel(const std::wstring& Text, double Top)
{
    TextBlock Label = CreateText(Text, 14, Colors.Text);
    Label.Margin({ 0, Top, 0, 6 });
    return Label;
}

void ShowInput(StepInput Next)
{
    Input = Next;
    InputText.clear();
    EditorProblem.clear();
    EditorChanged = true;
}

void OpenEditor(const Shortcut& Item, bool Folder = false)
{
    Draft = Item;
    EditorFolder = Folder;
    EditorOpen = true;
    ShowInput(StepInput::None);
}

void CloseEditor()
{
    Draft = {};
    EditorOpen = false;
    ShowInput(StepInput::None);
}

// The first step also gives a new shortcut its name.
void AddStep(const std::wstring& Step)
{
    if (Draft.Steps.size() >= ShortcutStore::MaxSteps)
    {
        ShowInput(StepInput::None);
        EditorProblem = EditorFolder ? L"There is room for 20 items." : L"There is room for 20 steps.";
        return;
    }
    if (EditorFolder)
    {
        if (std::find(Draft.Steps.begin(), Draft.Steps.end(), Step) == Draft.Steps.end()) Draft.Steps.push_back(Step);
        ShowInput(StepInput::None);
        return;
    }
    Draft.Steps.push_back(Step);
    if (Draft.Name.empty()) Draft.Name = DescribeStep(Step).Name;
    ShowInput(StepInput::None);
}

void PickStep(bool Folder)
{
    winrt::com_ptr<IFileOpenDialog> Dialog;
    winrt::com_ptr<IShellItem> Item;
    PWSTR Path = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(Dialog.put())))) return;
    Dialog->SetOptions(FOS_FORCEFILESYSTEM | (Folder ? FOS_PICKFOLDERS : FOS_FILEMUSTEXIST | FOS_NODEREFERENCELINKS));
    if (FAILED(Dialog->Show(PageWindow)) || FAILED(Dialog->GetResult(Item.put())) || FAILED(Item->GetDisplayName(SIGDN_FILESYSPATH, &Path))) return;
    const std::wstring File = Path;
    CoTaskMemFree(Path);
    AddStep(L"\"" + File + L"\"");
}

void AcceptInput()
{
    const std::wstring Step = Input == StepInput::Website ? CompleteWebAddress(InputText) : InputText;
    if (Step.find_first_not_of(L' ') != std::wstring::npos)
    {
        AddStep(Step);
        return;
    }
    EditorProblem = Input == StepInput::Website ? L"Type an address such as example.com." : L"Type a command first.";
    EditorChanged = true;
}

void SaveDraft()
{
    if (EditorFolder && Draft.Name.find_first_not_of(L' ') == std::wstring::npos) Draft.Name = L"Folder";
    if (!EditorFolder && !Draft.InMenu && !Draft.OnTaskbar) EditorProblem = L"Choose where it shows.";
    else if (Draft.Steps.empty()) EditorProblem = EditorFolder ? L"Choose at least one thing for the folder." : L"Choose at least one thing to open.";
    else if (Draft.Name.find_first_not_of(L' ') == std::wstring::npos) EditorProblem = L"Give it a name.";
    else if (!(EditorFolder ? Handler.SaveFolder : Handler.SaveShortcut)(Draft)) EditorProblem = L"You already have 12. Remove one first.";
    else
    {
        CloseEditor();
        return;
    }
    EditorChanged = true;
}

TextBox CreateBox(const std::wstring& Name, const std::wstring& Hint, const std::wstring& Text)
{
    TextBox Box;
    Box.PlaceholderText(Hint);
    Box.PlaceholderForeground(Fill(Colors.SubtleText));
    // No autocorrect for names and addresses.
    Box.IsSpellCheckEnabled(false);
    Box.IsTextPredictionEnabled(false);
    Box.CornerRadius({ 4, 4, 4, 4 });
    Box.BorderThickness({ 1, 1, 1, 1 });
    Box.Text(Text);
    SetControlName(Box, Name);
    return Box;
}

int GetIconPixels(int Size) { return MulDiv(Size, static_cast<int>(GetDpiForWindow(PageWindow)), 96); }

Image CreatePicture(const std::vector<DWORD>& Source, int Size)
{
    const int Pixels = GetIconPixels(Size);
    Media::Imaging::WriteableBitmap Bitmap(Pixels, Pixels);
    memcpy(Bitmap.PixelBuffer().data(), Source.data(), Source.size() * sizeof(DWORD));
    Bitmap.Invalidate();
    Image Picture;
    Picture.Source(Bitmap);
    Picture.Width(Size);
    Picture.Height(Size);
    return Picture;
}

constexpr int StepIconSize = 24;
constexpr int ShortcutIconSize = 32;

// Shows the icon of an app, file or website, or a symbol for everything else.
void FillStepIcon(const Border& Frame, const std::wstring& Step)
{
    const std::vector<DWORD> Source = LoadStepIcon(Step, GetIconPixels(StepIconSize));
    if (Source.empty()) Frame.Child(CreateIcon(DescribeStep(Step).Glyph, 16, Colors.Text));
    else Frame.Child(CreatePicture(Source, StepIconSize));
}

Border CreateStepIcon(const std::wstring& Step)
{
    Border Frame;
    Frame.Width(StepIconSize);
    Frame.Height(StepIconSize);
    FillStepIcon(Frame, Step);
    StepIcons.push_back({ Frame, Step });
    return Frame;
}

void FillShortcutIcon() { ShortcutIcon.Child(CreatePicture(LoadShortcutIcon(Draft, GetIconPixels(ShortcutIconSize)), ShortcutIconSize)); }

void PickIcon()
{
    winrt::com_ptr<IFileOpenDialog> Dialog;
    winrt::com_ptr<IShellItem> Item;
    PWSTR Path = nullptr;
    const COMDLG_FILTERSPEC Kinds[] = { { L"Pictures, icons and programs", L"*.ico;*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.exe;*.lnk" } };
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(Dialog.put())))) return;
    Dialog->SetFileTypes(ARRAYSIZE(Kinds), Kinds);
    Dialog->SetOptions(FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST | FOS_NODEREFERENCELINKS);
    if (FAILED(Dialog->Show(PageWindow)) || FAILED(Dialog->GetResult(Item.put())) || FAILED(Item->GetDisplayName(SIGDN_FILESYSPATH, &Path))) return;
    Draft.Icon = Path;
    CoTaskMemFree(Path);
    EditorChanged = true;
}

// Lists what happens in order, in plain words.
StackPanel CreateSteps()
{
    StackPanel List;
    List.Spacing(4);
    for (size_t Index = 0; Index < Draft.Steps.size(); Index++)
    {
        const StepInfo Info = DescribeStep(Draft.Steps[Index]);
        Grid Line;
        for (const GridUnitType Type : { GridUnitType::Auto, GridUnitType::Star, GridUnitType::Auto }) AddColumn(Line, Type);
        Line.Padding({ 12, 2, 4, 2 });
        Line.MinHeight(40);
        Line.CornerRadius({ 4, 4, 4, 4 });
        Line.Background(Fill(Colors.Control));
        const Border Icon = CreateStepIcon(Draft.Steps[Index]);
        if (!EditorFolder && Draft.Steps.size() > 1)
        {
            TextBlock Number = CreateText(std::to_wstring(Index + 1), 12, Colors.SubtleText);
            Number.VerticalAlignment(VerticalAlignment::Center);
            Number.Width(18);
            StackPanel Front;
            Front.Orientation(Orientation::Horizontal);
            Front.Children().Append(Number);
            Front.Children().Append(Icon);
            Line.Children().Append(Front);
        }
        else Line.Children().Append(Icon);
        Icon.Margin({ 0, 0, 12, 0 });
        TextBlock Text = CreateText(EditorFolder ? Info.Name : Info.Text, 14, Colors.Text);
        Text.VerticalAlignment(VerticalAlignment::Center);
        Text.TextWrapping(TextWrapping::NoWrap);
        Text.TextTrimming(TextTrimming::CharacterEllipsis);
        Grid::SetColumn(Text, 1);
        Line.Children().Append(Text);

        StackPanel Buttons;
        Buttons.Orientation(Orientation::Horizontal);
        if (Index > 0) Buttons.Children().Append(CreateIconButton(L"\uE70E", L"Move up: " + Info.Text, [Index]
        {
            std::swap(Draft.Steps[Index], Draft.Steps[Index - 1]);
            EditorChanged = true;
        }));
        Buttons.Children().Append(CreateIconButton(L"\uE711", L"Remove: " + Info.Text, [Index]
        {
            Draft.Steps.erase(Draft.Steps.begin() + static_cast<ptrdiff_t>(Index));
            EditorChanged = true;
        }));
        Grid::SetColumn(Buttons, 2);
        Line.Children().Append(Buttons);
        List.Children().Append(Line);
    }
    return List;
}

// Shows the steps again without touching the rest of the editor.
void ShowSteps()
{
    if (!StepList) return;
    StepIcons.clear();
    StepList.Child(Draft.Steps.empty() ? nullptr : CreateSteps());
    StepList.Margin({ 0, 0, 0, Draft.Steps.empty() ? 0.0 : 10.0 });
}

// Shows an app in the picker, with a check mark when the folder has it.
Button CreateAppLine(const InstalledApp& App)
{
    Border Icon;
    Icon.Width(StepIconSize);
    Icon.Height(StepIconSize);
    Icon.Margin({ 10, 0, 12, 0 });
    // Icons load when their line shows, so that the list opens at once.
    Icon.Loaded([Step = App.Step](const auto& Sender, const auto&) { if (!Sender.template as<Border>().Child()) FillStepIcon(Sender.template as<Border>(), Step); });
    TextBlock Name = CreateText(App.Name, 14, Colors.Text);
    Name.TextWrapping(TextWrapping::NoWrap);
    Name.TextTrimming(TextTrimming::CharacterEllipsis);
    Name.VerticalAlignment(VerticalAlignment::Center);
    Grid::SetColumn(Name, 1);
    const auto IsAdded = [Step = App.Step] { return EditorFolder && std::find(Draft.Steps.begin(), Draft.Steps.end(), Step) != Draft.Steps.end(); };
    const FontIcon Mark = CreateIcon(L"\uE73E", 14, Colors.Accent);
    Mark.Margin({ 0, 0, 14, 0 });
    Mark.Opacity(IsAdded() ? 1 : 0);
    Grid::SetColumn(Mark, 2);
    Grid Content;
    for (const GridUnitType Type : { GridUnitType::Auto, GridUnitType::Star, GridUnitType::Auto }) AddColumn(Content, Type);
    Content.Children().Append(Icon);
    Content.Children().Append(Name);
    Content.Children().Append(Mark);

    Button Line;
    Line.Style(FindStyle(L"Flat"));
    Line.Background(Fill(FromArgb(0)));
    Line.BorderThickness({ 0, 0, 0, 0 });
    Line.Height(38);
    Line.HorizontalAlignment(HorizontalAlignment::Stretch);
    Line.HorizontalContentAlignment(HorizontalAlignment::Stretch);
    Line.Content(Content);
    SetControlName(Line, App.Name + (IsAdded() ? L", added" : L""));
    Line.Click([App, IsAdded, Mark](const auto& Sender, const auto&)
    {
        if (!EditorFolder)
        {
            Submit([Step = App.Step] { AddStep(Step); });
            return;
        }
        // A folder often gets several apps in a row, so the list stays open.
        if (IsAdded()) std::erase(Draft.Steps, App.Step);
        else if (Draft.Steps.size() < ShortcutStore::MaxSteps) Draft.Steps.push_back(App.Step);
        Mark.Opacity(IsAdded() ? 1 : 0);
        SetControlName(Sender.template as<Button>(), App.Name + (IsAdded() ? L", added" : L""));
        ShowSteps();
    });
    return Line;
}

// Lists the installed apps with a search box.
FrameworkElement CreateAppPicker()
{
    ItemsControl List;
    List.ItemsPanel(Markup::XamlReader::Load(LR"(<ItemsPanelTemplate xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"><VirtualizingStackPanel/></ItemsPanelTemplate>)").as<ItemsPanelTemplate>());
    const auto Show = [List](const std::wstring& Text)
    {
        List.Items().Clear();
        for (const InstalledApp& App : Apps) if (Text.empty() || ContainsText(App.Name, Text)) List.Items().Append(CreateAppLine(App));
    };
    Show(L"");
    ScrollViewer Scroller;
    Scroller.VerticalScrollBarVisibility(ScrollBarVisibility::Auto);
    Scroller.Height(PickerHeight);
    Scroller.Padding({ 4, 4, 4, 4 });
    Scroller.Content(List);
    Border Frame;
    Frame.CornerRadius({ 4, 4, 4, 4 });
    Frame.BorderThickness({ 1, 1, 1, 1 });
    Frame.BorderBrush(Fill(Colors.ControlBorder));
    Frame.Margin({ 0, 6, 0, 0 });
    Frame.Child(Scroller);

    TextBox Box = CreateBox(L"Find an app", L"Find an app", L"");
    Box.TextChanged([Show](const auto& Sender, const auto&) { Show(std::wstring(Sender.template as<TextBox>().Text())); });
    Box.Loaded([](const auto& Sender, const auto&) { Sender.template as<TextBox>().Focus(FocusState::Programmatic); });
    StackPanel Picker;
    Picker.Children().Append(Box);
    Picker.Children().Append(Frame);
    return Picker;
}

// Asks for the details of the chosen kind of step.
FrameworkElement CreateInput()
{
    if (Input == StepInput::App) return CreateAppPicker();
    if (Input == StepInput::Wait)
    {
        ComboBox List = CreateList();
        List.HorizontalAlignment(HorizontalAlignment::Left);
        List.PlaceholderText(L"How long?");
        SetControlName(List, L"How long to wait");
        static constexpr const wchar_t* Waits[] = { L"wait 1", L"wait 2", L"wait 5", L"wait 10", L"wait 30", L"wait 60" };
        for (const wchar_t* Step : Waits) List.Items().Append(winrt::box_value(DescribeStep(Step).Text.substr(5)));
        List.SelectionChanged([](const auto& Sender, const auto&)
        {
            const int Index = Sender.template as<ComboBox>().SelectedIndex();
            if (Index >= 0) Submit([Step = Waits[Index]] { AddStep(Step); });
        });
        return List;
    }
    const bool Website = Input == StepInput::Website;
    Grid Line;
    AddColumn(Line, GridUnitType::Star);
    AddColumn(Line, GridUnitType::Auto);
    TextBox Box = CreateBox(Website ? L"Web address" : L"Command", Website ? L"example.com" : L"notepad.exe C:\\Notes\\Today.txt", InputText);
    Box.Margin({ 0, 0, 8, 0 });
    Box.TextChanged([](const auto& Sender, const auto&) { InputText = Sender.template as<TextBox>().Text(); });
    Box.KeyDown([](const auto&, const Input::KeyRoutedEventArgs& Event)
    {
        if (Event.Key() != winrt::Windows::System::VirtualKey::Enter) return;
        Event.Handled(true);
        Submit(AcceptInput);
    });
    Box.Loaded([](const auto& Sender, const auto&) { Sender.template as<TextBox>().Focus(FocusState::Programmatic); });
    const Button Accept = CreateButton(L"Add", true, AcceptInput);
    Accept.Margin({ 0, 0, 0, 0 });
    Grid::SetColumn(Accept, 1);
    Line.Children().Append(Box);
    Line.Children().Append(Accept);
    return Line;
}

void AddNameBox(const StackPanel& Content, const wchar_t* Label, const wchar_t* Hint, double Top)
{
    Content.Children().Append(CreateLabel(Label, Top));
    TextBox Name = CreateBox(Label, Hint, Draft.Name);
    Name.MaxLength(60);
    Name.TextChanged([](const auto& Sender, const auto&) { Draft.Name = Sender.template as<TextBox>().Text(); });
    Content.Children().Append(Name);
}

Border CreateCheckBox()
{
    Border Box;
    Box.Width(20);
    Box.Height(20);
    Box.CornerRadius({ 4, 4, 4, 4 });
    Box.BorderThickness({ 1, 1, 1, 1 });
    return Box;
}

void ShowCheck(const Border& Box, bool On)
{
    Box.Background(Fill(On ? Colors.Accent : Colors.Control));
    Box.BorderBrush(Fill(On ? Colors.Accent : Colors.SwitchBorder));
    if (On) Box.Child(CreateIcon(L"\uE73E", 12, Colors.OnAccent));
    else Box.Child(nullptr);
}

// Lets the user show a shortcut in the menu, on the taskbar or in both.
void AddPlaces(const StackPanel& Content)
{
    Content.Children().Append(CreateLabel(L"Where it shows", 16));
    const auto Add = [&](const std::wstring& Name, bool Shortcut::* Place)
    {
        const bool On = Draft.*Place;
        const Border Box = CreateCheckBox();
        ShowCheck(Box, On);
        TextBlock Label = CreateText(Name, 14, Colors.Text);
        Label.VerticalAlignment(VerticalAlignment::Center);
        Label.Margin({ 8, 0, 8, 1 });
        StackPanel Line;
        Line.Orientation(Orientation::Horizontal);
        Line.Children().Append(Box);
        Line.Children().Append(Label);
        Button Item;
        Item.Style(FindStyle(L"Flat"));
        Item.Background(Fill(FromArgb(0)));
        Item.BorderThickness({ 0, 0, 0, 0 });
        Item.Height(32);
        Item.HorizontalAlignment(HorizontalAlignment::Left);
        Item.Content(Line);
        SetControlName(Item, Name + (On ? L", on" : L", off"));
        Item.Click([Place](const auto&, const auto&)
        {
            Submit([Place]
            {
                Draft.*Place = !(Draft.*Place);
                EditorProblem.clear();
                EditorChanged = true;
            });
        });
        Content.Children().Append(Item);
    };
    Add(L"Right-click menu", &Shortcut::InMenu);
    Add(L"Taskbar", &Shortcut::OnTaskbar);
    if (!Draft.OnTaskbar) return;
    const TextBlock Hint = CreateHint(L"It shows after your icons. Drag it to put it anywhere between them.", 0);
    Hint.Margin({ 0, 6, 0, 0 });
    Content.Children().Append(Hint);
}

void AddIconChoice(const StackPanel& Content)
{
    Content.Children().Append(CreateLabel(L"Icon", 16));
    StackPanel Line;
    Line.Orientation(Orientation::Horizontal);
    ShortcutIcon = Border();
    ShortcutIcon.Width(ShortcutIconSize);
    ShortcutIcon.Height(ShortcutIconSize);
    ShortcutIcon.Margin({ 0, 0, 12, 0 });
    FillShortcutIcon();
    Line.Children().Append(ShortcutIcon);
    Line.Children().Append(CreateButton(L"Change icon", false, PickIcon));
    if (!Draft.Icon.empty()) Line.Children().Append(CreateButton(L"Use the usual icon", false, []
    {
        Draft.Icon.clear();
        EditorChanged = true;
    }));
    Content.Children().Append(Line);
}

// Offers one kind of thing to open, with a few words about it.
Button CreateKind(const wchar_t* Glyph, const std::wstring& Name, const std::wstring& Hint, bool Chosen, std::function<void()> Click)
{
    const FontIcon Icon = CreateIcon(Glyph, 18, Chosen ? Colors.Accent : Colors.Text);
    Icon.Margin({ 12, 0, 12, 0 });
    StackPanel Labels;
    Labels.VerticalAlignment(VerticalAlignment::Center);
    Labels.Children().Append(CreateText(Name, 13, Colors.Text, true));
    Labels.Children().Append(CreateText(Hint, 12, Colors.SubtleText));
    Grid::SetColumn(Labels, 1);
    Grid Content;
    AddColumn(Content, GridUnitType::Auto);
    AddColumn(Content, GridUnitType::Star);
    Content.Children().Append(Icon);
    Content.Children().Append(Labels);
    Button Item;
    Item.Style(FindStyle(L"Flat"));
    Item.Height(56);
    Item.CornerRadius({ 6, 6, 6, 6 });
    Item.Background(Fill(Colors.Control));
    Item.BorderBrush(Fill(Chosen ? Colors.Accent : Colors.ControlBorder));
    Item.HorizontalAlignment(HorizontalAlignment::Stretch);
    Item.HorizontalContentAlignment(HorizontalAlignment::Stretch);
    Item.Content(Content);
    SetControlName(Item, Name + L", " + Hint);
    Item.Click([Click = std::move(Click)](const auto&, const auto&) { Submit(Click); });
    return Item;
}

Grid CreateKinds()
{
    std::vector<Button> Kinds = {
        CreateKind(L"\uECAA", L"App", L"Something you installed", Input == StepInput::App, []
        {
            if (Apps.empty()) Apps = ReadInstalledApps();
            ShowInput(Input == StepInput::App ? StepInput::None : StepInput::App);
        }),
        CreateKind(L"\uE774", L"Website", L"Opens in your browser", Input == StepInput::Website, [] { ShowInput(StepInput::Website); }),
        CreateKind(L"\uE8A5", L"File", L"A document or picture", false, [] { PickStep(false); }),
        CreateKind(L"\uE8B7", L"Folder", L"Opens in File Explorer", false, [] { PickStep(true); }),
        CreateKind(L"\uE756", L"Command", L"A program with options", Input == StepInput::Command, [] { ShowInput(StepInput::Command); }),
    };
    if (!EditorFolder && !Draft.Steps.empty()) Kinds.push_back(CreateKind(L"\uE916", L"Wait", L"A pause before the next", Input == StepInput::Wait, [] { ShowInput(StepInput::Wait); }));
    Grid Layout;
    Layout.ColumnSpacing(6);
    Layout.RowSpacing(6);
    for (int Column = 0; Column < TileColumns; Column++) AddColumn(Layout, GridUnitType::Star);
    for (int Row = 0; Row < 2; Row++) Layout.RowDefinitions().Append(RowDefinition());
    for (int Index = 0; Index < static_cast<int>(Kinds.size()); Index++)
    {
        Grid::SetColumn(Kinds[static_cast<size_t>(Index)], Index % TileColumns);
        Grid::SetRow(Kinds[static_cast<size_t>(Index)], Index / TileColumns);
        Layout.Children().Append(Kinds[static_cast<size_t>(Index)]);
    }
    return Layout;
}

StackPanel CreateEditor()
{
    StackPanel Content;
    if (EditorFolder) AddNameBox(Content, L"Name", L"Folder", 0);
    Content.Children().Append(CreateLabel(EditorFolder ? L"What goes inside?" : Draft.Steps.empty() ? L"What should it open?" : L"What it opens, in order", EditorFolder ? 16 : 0));
    StepList = Border();
    ShowSteps();
    Content.Children().Append(StepList);
    if (!Draft.Steps.empty() && !EditorFolder) Content.Children().Append(CreateHint(L"Add something else that should open too, or go on below.", 6));
    Content.Children().Append(CreateKinds());
    if (Input != StepInput::None)
    {
        const FrameworkElement Details = CreateInput();
        Details.Margin({ 0, 8, 0, 0 });
        Content.Children().Append(Details);
    }

    if (!Draft.Steps.empty() && !EditorFolder)
    {
        AddNameBox(Content, L"Name", L"Name", 16);
        AddPlaces(Content);
        AddIconChoice(Content);
    }
    return Content;
}

void UpdateEditor()
{
    DialogView& Dialog = Current->Editor;
    EditorChanged = false;
    StepIcons.clear();
    ShortcutIcon = nullptr;
    StepList = nullptr;
    if (!EditorOpen)
    {
        if (Dialog.Layer)
        {
            RemoveDialog(Dialog.Layer);
            for (const TabView& Tab : Current->Tabs) if (Tab.Mark.Opacity() > 0) Tab.Item.Focus(FocusState::Pointer);
        }
        Dialog = {};
        return;
    }
    if (!Dialog.Layer) Dialog = CreateDialogView(EditorWidth, [] { Submit(CloseEditor); });
    Dialog.Title.Text((Draft.Id ? L"Edit " : L"New ") + std::wstring(EditorFolder ? L"folder" : L"shortcut"));
    Dialog.Body.Child(CreateEditor());
    Dialog.Problem.Text(EditorProblem);
    Dialog.Problem.Visibility(EditorProblem.empty() ? Visibility::Collapsed : Visibility::Visible);
    Dialog.Buttons.Children().Clear();
    Dialog.Buttons.ColumnDefinitions().Clear();
    if (EditorFolder || !Draft.Steps.empty()) AddDialogButton(Dialog, L"Save", true, [] { Submit(SaveDraft); });
    if (!EditorFolder && !Draft.Steps.empty()) AddDialogButton(Dialog, L"Try it", false, [] { RunSteps(Draft.Steps); });
    AddDialogButton(Dialog, L"Cancel", false, [] { Submit(CloseEditor); });

    // The keyboard must not reach the page behind the dialog.
    Current->Root.UpdateLayout();
    if (const auto First = Input::FocusManager::FindFirstFocusableElement(Dialog.Body).try_as<Control>()) First.Focus(FocusState::Pointer);
}

std::wstring DescribeShortcut(const Shortcut& Item)
{
    std::wstring Text;
    for (const std::wstring& Step : Item.Steps)
    {
        std::wstring Part = DescribeStep(Step).Text;
        if (!Text.empty()) Part[0] = static_cast<wchar_t>(towlower(Part[0]));
        Text += (Text.empty() ? L"" : L", then ") + Part;
    }
    return Text;
}

std::wstring DescribeFolder(const Shortcut& Item)
{
    if (Item.Steps.empty()) return L"Empty. Choose Edit to fill it.";
    std::wstring Text;
    for (const std::wstring& Step : Item.Steps) Text += (Text.empty() ? L"" : L", ") + DescribeStep(Step).Name;
    return Text;
}

// Shows a folder the way it looks on the taskbar.
Image CreateFolderPicture(const Shortcut& Folder)
{
    ItemIcons Icons;
    for (size_t Index = 0; Index < Folder.Steps.size() && Index < MaxFolderIcons; Index++) Icons.push_back(LoadStepIcon(Folder.Steps[Index], ItemIconSize));
    return CreatePicture(DrawPinnedFolder(Icons, GetIconPixels(ShortcutIconSize), GetAccentColor(IsLightTheme())), ShortcutIconSize);
}

Border CreateItemRow(const FrameworkElement& Icon, const std::wstring& Name, const std::wstring& Description, const std::wstring& Action, std::function<void()> Click, std::function<void()> Remove)
{
    Grid Layout;
    for (const GridUnitType Type : { GridUnitType::Auto, GridUnitType::Star, GridUnitType::Auto }) AddColumn(Layout, Type);
    Icon.Margin({ 0, 0, 16, 0 });
    Layout.Children().Append(Icon);

    StackPanel Labels;
    Labels.VerticalAlignment(VerticalAlignment::Center);
    Labels.Margin({ 0, 0, 16, 0 });
    Labels.Children().Append(CreateText(Name, 14, Colors.Text));
    Labels.Children().Append(CreateText(Description, 12, Colors.SubtleText));
    Grid::SetColumn(Labels, 1);
    Layout.Children().Append(Labels);

    const Button Main = CreateButton(Action, false, std::move(Click));
    const Button Other = CreateButton(L"Remove", false, std::move(Remove));
    Other.Margin({ 0, 0, 0, 0 });
    SetControlName(Main, Action + L" " + Name);
    SetControlName(Other, L"Remove " + Name);
    StackPanel Buttons;
    Buttons.Orientation(Orientation::Horizontal);
    Buttons.VerticalAlignment(VerticalAlignment::Center);
    Buttons.Children().Append(Main);
    Buttons.Children().Append(Other);
    Grid::SetColumn(Buttons, 2);
    Layout.Children().Append(Buttons);
    Border Card = CreateCard(Layout);
    Card.MinHeight(69);
    return Card;
}

// Shows a card that starts something new, like the ones in Windows.
void AddNewCard(const StackPanel& Body, const wchar_t* Glyph, const std::wstring& Title, const std::wstring& Text, std::function<void()> Click)
{
    Grid Layout;
    for (const GridUnitType Type : { GridUnitType::Auto, GridUnitType::Star, GridUnitType::Auto }) AddColumn(Layout, Type);
    const FontIcon Icon = CreateIcon(Glyph, 20, Colors.Text);
    Icon.Margin({ 2, 0, 20, 0 });
    TextBlock Label = CreateText(Title, 14, Colors.Text);
    Label.VerticalAlignment(VerticalAlignment::Center);
    Grid::SetColumn(Label, 1);
    const Button New = CreateButton(Text, true, std::move(Click));
    New.MinWidth(130);
    New.HorizontalContentAlignment(HorizontalAlignment::Center);
    New.Margin({ 0, 0, 0, 0 });
    Grid::SetColumn(New, 2);
    Layout.Children().Append(Icon);
    Layout.Children().Append(Label);
    Layout.Children().Append(New);
    const Border Card = CreateCard(Layout);
    Card.MinHeight(69);
    Body.Children().Append(Card);
}

// Lists the shortcuts with the editor in place of the one that is open.
void AddShortcuts(const StackPanel& Body)
{
    AddHeader(Body, L"Your shortcuts", L"Put them in the right-click menu, on the taskbar or in both. One shortcut can open several things in a row.", 4);
    AddNewCard(Body, L"\uE710", L"Add a shortcut", L"New shortcut", [] { OpenEditor({}); });
    for (const Shortcut& Item : Model.Shortcuts)
    {
        Body.Children().Append(CreateItemRow(CreatePicture(LoadShortcutIcon(Item, GetIconPixels(ShortcutIconSize)), ShortcutIconSize), Item.Name, DescribeShortcut(Item), L"Edit", [Item] { OpenEditor(Item); }, [Id = Item.Id] { Handler.RemoveShortcut(Id); }));
    }
}

void AddFolders(const StackPanel& Body)
{
    AddHeader(Body, L"Your folders", L"A folder keeps several apps behind one button. Drag it on the taskbar to put it anywhere between your icons.", 4);
    AddNewCard(Body, L"\uE8F4", L"Add a folder", L"New folder", [] { OpenEditor({}, true); });
    for (const Shortcut& Item : Model.Folders)
    {
        Body.Children().Append(CreateItemRow(CreateFolderPicture(Item), Item.Name, DescribeFolder(Item), L"Edit", [Item] { OpenEditor(Item, true); }, [Id = Item.Id] { Handler.RemoveFolder(Id); }));
    }
}

void UpdateTabs()
{
    for (size_t Index = 0; Index < Current->Tabs.size() && Index < Model.Groups.size(); Index++)
    {
        const TabView& Entry = Current->Tabs[Index];
        const bool Chosen = Query.empty() && Model.Groups[Index] == PageName;
        Entry.Label.Foreground(Fill(Chosen ? Colors.Text : Colors.SubtleText));
        Entry.Mark.Opacity(Chosen ? 1 : 0);
        SetControlName(Entry.Item, Model.Groups[Index] + (Chosen ? L", selected" : L""));
    }
}

// Tells about a problem above the settings. It takes no room when there is none.
Border CreateNotice()
{
    Current->Status = CreateText(L"", 14, Colors.Text);
    Current->Status.TextWrapping(TextWrapping::Wrap);
    Current->Status.Margin({ 40, 0, 0, 0 });
    Current->Status.VerticalAlignment(VerticalAlignment::Center);
    Automation::AutomationProperties::SetLiveSetting(Current->Status, Automation::Peers::AutomationLiveSetting::Polite);
    const FontIcon Icon = CreateIcon(L"\uE946", 20, Colors.Text);
    Icon.HorizontalAlignment(HorizontalAlignment::Left);
    Icon.VerticalAlignment(VerticalAlignment::Center);
    Grid Line;
    Line.Children().Append(Icon);
    Line.Children().Append(Current->Status);
    Current->Notice = CreateCard(Line);
    return Current->Notice;
}

// Shows the map and the cards of one tab, or all matching settings during a search.
void BuildBody()
{
    Updating = true;
    ShownPage = PageName;
    ShownQuery = Query;
    Current->Rows.clear();
    LateRows.clear();
    ShowMap();

    StackPanel Body;
    Body.Spacing(3);
    Body.Children().Append(CreateNotice());
    if (Query.empty())
    {
        if (PageName == Model.ShortcutGroup) AddShortcuts(Body);
        else if (PageName == Model.FolderGroup) AddFolders(Body);
        AddRows(Body, PageName, false);
    }
    else
    {
        for (const std::wstring& Group : Model.Groups) AddRows(Body, Group, true);
        if (Current->Rows.empty())
        {
            TextBlock Empty = CreateText(L"No settings found.", 14, Colors.SubtleText);
            Empty.Margin({ 1, 12, 0, 0 });
            Body.Children().Append(Empty);
        }
    }
    Current->Body.Child(Body);
    UpdateTabs();
    UpdateControls();
    UpdateEditor();
}

StackPanel CreateTabs()
{
    StackPanel List;
    List.Orientation(Orientation::Horizontal);
    for (const std::wstring& Group : Model.Groups)
    {
        TabView Entry;
        Entry.Label = CreateText(Group, 14, Colors.Text, true);
        Entry.Mark = Border();
        Entry.Mark.Width(16);
        Entry.Mark.Height(3);
        Entry.Mark.CornerRadius({ 1.5, 1.5, 1.5, 1.5 });
        Entry.Mark.Margin({ 0, 5, 0, 0 });
        Entry.Mark.Background(Fill(Colors.Accent));
        StackPanel Content;
        Content.Margin({ 12, 8, 12, 2 });
        Content.Children().Append(Entry.Label);
        Content.Children().Append(Entry.Mark);

        Entry.Item = Button();
        Entry.Item.Style(FindStyle(L"Flat"));
        Entry.Item.BorderThickness({ 0, 0, 0, 0 });
        Entry.Item.Background(Fill(FromArgb(0)));
        Entry.Item.Content(Content);
        Entry.Item.Click([Group](const auto&, const auto&)
        {
            Submit([Group]
            {
                PageName = Group;
                Query.clear();
                Current->Search.Text(L"");
            });
        });
        List.Children().Append(Entry.Item);
        Current->Tabs.push_back(Entry);
    }
    return List;
}

Grid CreateSearch()
{
    Current->Search = TextBox();
    Current->Search.PlaceholderText(L"Find a setting");
    Current->Search.Text(Query);
    Current->Search.CornerRadius({ 16, 16, 16, 16 });
    Current->Search.BorderThickness({ 1, 1, 1, 1 });
    Current->Search.Padding({ 34, 5, 6, 6 });
    SetControlName(Current->Search, L"Find a setting");
    Current->Search.TextChanged([](const auto& Sender, const auto&)
    {
        Submit([Text = std::wstring(Sender.template as<TextBox>().Text())] { Query = Text; });
    });
    FontIcon Icon = CreateIcon(L"\uE721", 14, Colors.SubtleText);
    Icon.HorizontalAlignment(HorizontalAlignment::Left);
    Icon.Margin({ 11, 0, 0, 0 });
    Icon.IsHitTestVisible(false);

    Grid Box;
    Box.Width(172);
    Box.HorizontalAlignment(HorizontalAlignment::Right);
    Box.VerticalAlignment(VerticalAlignment::Center);
    Box.Margin({ 12, 0, 0, 0 });
    Box.Children().Append(Current->Search);
    Box.Children().Append(Icon);
    return Box;
}

// Adds the rows below the visible part of a window that just opened.
void AddLateRows()
{
    if (!PageWindow || LateRows.empty()) return;
    const StackPanel Body = Current->Body.Child().as<StackPanel>();
    Updating = true;
    for (const size_t Index : LateRows) AddRow(Body, Index, false);
    LateRows.clear();
    UpdateControls();
}

// The window material shows through a transparent page.
Color GetPageColor()
{
    if (IsHighContrast()) return Colors.Card;
    if (Transparent) return FromArgb(0);
    return FromArgb(IsLightTheme() ? 0xFFF3F3F3 : 0xFF202020);
}

void BuildPage()
{
    Updating = true;
    Current->Tabs.clear();
    Colors = ReadPalette();
    Current->Styles = CreateStyles();
    if (std::find(Model.Groups.begin(), Model.Groups.end(), PageName) == Model.Groups.end()) PageName = Model.Groups[0];

    Grid Bar;
    Bar.Margin({ 0, 12, 0, 8 });
    AddColumn(Bar, GridUnitType::Auto);
    AddColumn(Bar, GridUnitType::Star);
    Bar.Children().Append(CreateTabs());
    const Grid Search = CreateSearch();
    Grid::SetColumn(Search, 1);
    Bar.Children().Append(Search);

    // The tabs stay in place while the map and the cards change.
    Current->Map = Border();
    Current->Body = Border();
    Current->Scopes = CreateList();
    SetControlName(Current->Scopes, L"Change the settings of");
    Current->Scopes.SelectionChanged([](const auto& Sender, const auto&)
    {
        const int Index = Sender.template as<ComboBox>().SelectedIndex();
        Submit([Index] { Scope = Index > 0 && Index <= static_cast<int>(Model.Displays.size()) ? Model.Displays[static_cast<size_t>(Index) - 1].DeviceId : L""; });
    });
    TextBlock Hint = CreateText(L"Select an edge on a display to move its taskbar.", 14, Colors.SubtleText);
    Hint.Margin({ 0, 2, 0, 0 });
    StackPanel Titles;
    Titles.Children().Append(CreateText(L"Taskbar", 28, Colors.Text, true));
    Titles.Children().Append(Hint);

    // The title stays in view, like in Windows. It also tells which display changes.
    Grid Top;
    Top.MaxWidth(1000);
    Top.Padding({ 24, 8, 24, 12 });
    Top.Children().Append(Titles);
    Top.Children().Append(Current->Scopes);
    StackPanel Content;
    Content.MaxWidth(1000);
    Content.Padding({ 24, 0, 24, 24 });
    Content.Children().Append(Current->Map);
    Content.Children().Append(Bar);
    Content.Children().Append(Current->Body);

    ScrollViewer Scroller;
    Scroller.VerticalScrollBarVisibility(ScrollBarVisibility::Auto);
    Scroller.Content(Content);
    Grid Root;
    Root.Resources(Current->Styles);
    Root.RequestedTheme(IsLightTheme() ? ElementTheme::Light : ElementTheme::Dark);
    Root.Background(Fill(GetPageColor()));
    RowDefinition First;
    First.Height({ 1, GridUnitType::Auto });
    Root.RowDefinitions().Append(First);
    Root.RowDefinitions().Append(RowDefinition());
    Grid::SetRow(Scroller, 1);
    Root.Children().Append(Top);
    Root.Children().Append(Scroller);
    Current->Root = Root;
    Current->Editor = {};
    Current->Source.Content(Root);
    BuildBody();
}

// Returns true when a list was open.
bool CloseLists()
{
    bool Open = false;
    const auto Popups = Media::VisualTreeHelper::GetOpenPopupsForXamlRoot(Current->Root.XamlRoot());
    for (const Primitives::Popup& Popup : Popups)
    {
        Popup.IsOpen(false);
        Open = true;
    }
    return Open;
}

// Whether the new model needs other controls than the current ones.
bool NeedsRebuild(const SettingsModel& Next)
{
    const auto SameDisplay = [](const DisplayModel& New, const DisplayModel& Old)
    {
        return New.DeviceId == Old.DeviceId && New.Number == Old.Number && New.Primary == Old.Primary && EqualRect(&New.Bounds, &Old.Bounds);
    };
    const auto SameChoice = [](const ChoiceModel& New, const ChoiceModel& Old) { return New.Value == Old.Value; };
    const auto SameRow = [&](const RowModel& New, const RowModel& Old)
    {
        return New.Id == Old.Id && New.Displays.size() == Old.Displays.size() && std::equal(New.Choices.begin(), New.Choices.end(), Old.Choices.begin(), Old.Choices.end(), SameChoice);
    };
    return PageName != ShownPage || Query != ShownQuery || Scope != ShownScope || Next.RecentColors != Model.RecentColors || Next.Shortcuts != Model.Shortcuts || Next.Folders != Model.Folders ||
        !std::equal(Next.Displays.begin(), Next.Displays.end(), Model.Displays.begin(), Model.Displays.end(), SameDisplay) ||
        !std::equal(Next.Rows.begin(), Next.Rows.end(), Model.Rows.begin(), Model.Rows.end(), SameRow);
}

void LoadModel()
{
    SettingsModel Next = Handler.Read();
    const bool Rebuild = Current->Root && NeedsRebuild(Next);
    Model = std::move(Next);
    if (!Current->Root) BuildPage();
    else if (!Rebuild)
    {
        UpdateControls();
        if (EditorChanged) UpdateEditor();
    }
    else if (CloseLists()) SetTimer(PageWindow, BodyTimer, 300, nullptr);
    else BuildBody();
}

void ApplyFrameTheme()
{
    const BOOL Dark = !IsLightTheme();
    DwmSetWindowAttribute(PageWindow, DWMWA_USE_IMMERSIVE_DARK_MODE, &Dark, sizeof(Dark));
    const DWM_SYSTEMBACKDROP_TYPE Backdrop = IsHighContrast() ? DWMSBT_NONE : DWMSBT_MAINWINDOW;
    DwmSetWindowAttribute(PageWindow, DWMWA_SYSTEMBACKDROP_TYPE, &Backdrop, sizeof(Backdrop));
    const MARGINS Frame = { -1, -1, -1, -1 };
    DwmExtendFrameIntoClientArea(PageWindow, &Frame);
}

// Rebuilds the page only when a color really changed.
void UpdateTheme()
{
    if (!Current->Root) return;
    const Palette Next = ReadPalette();
    if (Next.Text == Colors.Text && Next.Accent == Colors.Accent && Next.Card == Colors.Card) return;
    ApplyFrameTheme();
    if (CloseLists()) SetTimer(PageWindow, RebuildTimer, 300, nullptr);
    else BuildPage();
}

// The size is fixed, but a small screen gets a smaller window.
SIZE GetWindowSize(HMONITOR Monitor, int Dpi)
{
    MONITORINFO Info = { sizeof(Info) };
    GetMonitorInfoW(Monitor, &Info);
    const long Width = Info.rcWork.right - Info.rcWork.left;
    const long Height = Info.rcWork.bottom - Info.rcWork.top;
    return { std::min<long>(MulDiv(820, Dpi, 96), Width), std::min<long>(MulDiv(860, Dpi, 96), Height) };
}

LRESULT CALLBACK WindowProcedure(HWND Handle, UINT Message, WPARAM WParam, LPARAM LParam)
{
    switch (Message)
    {
    case ChangeMessage:
    {
        const std::unique_ptr<std::function<void()>> Change(reinterpret_cast<std::function<void()>*>(LParam));
        (*Change)();
        if (PageWindow) LoadModel();
        return 0;
    }

    case WM_ERASEBKGND:
        return 1;

    case WM_SIZE:
        if (Island) SetWindowPos(Island, nullptr, 0, 0, LOWORD(LParam), HIWORD(LParam), SWP_NOZORDER | SWP_SHOWWINDOW);
        return 0;

    case WM_SETFOCUS:
        if (Island) SetFocus(Island);
        return 0;

    case WM_DPICHANGED:
    {
        const RECT& Area = *reinterpret_cast<const RECT*>(LParam);
        SetWindowPos(Handle, nullptr, Area.left, Area.top, Area.right - Area.left, Area.bottom - Area.top, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }

    case WM_SETTINGCHANGE:
    case WM_DWMCOLORIZATIONCOLORCHANGED:
    case WM_SYSCOLORCHANGE:
        SetTimer(Handle, ThemeTimer, 200, nullptr);
        return 0;

    case WM_TIMER:
        KillTimer(Handle, WParam);
        if (WParam == SlideTimer)
        {
            ApplySlides();
            LoadModel();
            return 0;
        }
        if (WParam == ThemeTimer) UpdateTheme();
        else if (Current->Root && WParam == BodyTimer) BuildBody();
        else if (Current->Root) BuildPage();
        return 0;

    case WM_DESTROY:
        ApplySlides();
        PageWindow = nullptr;
        Island = nullptr;
        if (Current->Source) Current->Source.Close();
        *Current = View();
        return 0;
    }
    return DefWindowProcW(Handle, Message, WParam, LParam);
}

bool CreateIsland()
{
    try
    {
        PrepareXaml();
        Current->Source = Hosting::DesktopWindowXamlSource();
        const auto Native = Current->Source.as<IDesktopWindowXamlSourceNative>();
        winrt::check_hresult(Native->AttachToWindow(PageWindow));
        winrt::check_hresult(Native->get_WindowHandle(&Island));
        Transparent = RemoveBlackLayer();
        LoadModel();
        return true;
    }
    catch (const winrt::hresult_error&)
    {
        return false;
    }
}
}

void ShowSettingsWindow(HINSTANCE Instance, HICON Icon, const SettingsHandler& NewHandler, const std::wstring& Page, bool NewShortcut)
{
    if (PageWindow)
    {
        if (NewShortcut) OpenEditor({});
        if (!Page.empty())
        {
            PageName = Page;
            Query.clear();
            Current->Search.Text(L"");
            RefreshSettingsWindow();
        }
        if (IsIconic(PageWindow)) ShowWindow(PageWindow, SW_RESTORE);
        SetForegroundWindow(PageWindow);
        return;
    }
    WNDCLASSW Class = {};
    Class.lpfnWndProc = WindowProcedure;
    Class.hInstance = Instance;
    Class.hIcon = Icon;
    Class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    Class.lpszClassName = WindowClassName;
    RegisterClassW(&Class);

    POINT Cursor;
    GetCursorPos(&Cursor);
    MONITORINFO Info = { sizeof(Info) };
    GetMonitorInfoW(MonitorFromPoint(Cursor, MONITOR_DEFAULTTONEAREST), &Info);
    const RECT& Work = Info.rcWork;

    Handler = NewHandler;
    Model = {};
    PageName = Page;
    Expanded.clear();
    Scope.clear();
    Query.clear();
    CloseEditor();
    if (NewShortcut) OpenEditor({});
    Apps.clear();
    if (!Current) Current = new View();
    HWND Created = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP, WindowClassName, L"Taskbar Studio", WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, Work.left, Work.top, 100, 100, nullptr, nullptr, Instance, nullptr);
    if (!Created) return;
    PageWindow = Created;
    ApplyFrameTheme();
    if (!CreateIsland())
    {
        DestroyWindow(Created);
        MessageBoxW(nullptr, L"The settings window could not open.", L"Taskbar Studio", MB_ICONERROR);
        return;
    }
    const SIZE Size = GetWindowSize(MonitorFromWindow(PageWindow, MONITOR_DEFAULTTONEAREST), static_cast<int>(GetDpiForWindow(PageWindow)));
    SetWindowPos(PageWindow, nullptr, (Work.left + Work.right - Size.cx) / 2, (Work.top + Work.bottom - Size.cy) / 2, Size.cx, Size.cy, SWP_NOZORDER | SWP_FRAMECHANGED);
    // The first frame must be complete before it shows.
    Current->Root.UpdateLayout();
    ShowWindow(PageWindow, SW_SHOW);
    SetForegroundWindow(PageWindow);
    Current->Root.Dispatcher().RunAsync(winrt::Windows::UI::Core::CoreDispatcherPriority::Low, [] { AddLateRows(); });
}

void ShowChoices(const std::wstring& Title, const std::wstring& Text, const std::vector<DialogChoice>& Choices, const std::wstring& AcceptName, std::function<void(const std::vector<bool>&)> Accept)
{
    if (!PageWindow || !Current->Root) return;
    const auto Layer = std::make_shared<winrt::weak_ref<Grid>>();
    const auto States = std::make_shared<std::vector<bool>>();
    const auto Close = [Layer] { Submit([Layer] { RemoveDialog(Layer->get()); }); };
    StackPanel Content;
    if (!Text.empty()) Content.Children().Append(CreateText(Text, 14, Colors.SubtleText));
    for (const DialogChoice& Choice : Choices)
    {
        const size_t Index = States->size();
        States->push_back(Choice.On);
        const Border Box = CreateCheckBox();
        Box.VerticalAlignment(VerticalAlignment::Top);
        ShowCheck(Box, Choice.On);
        StackPanel Labels;
        Labels.Margin({ 12, 0, 0, 0 });
        Labels.Children().Append(CreateText(Choice.Name, 14, Colors.Text));
        if (!Choice.Description.empty()) Labels.Children().Append(CreateText(Choice.Description, 12, Colors.SubtleText));
        Grid Line;
        AddColumn(Line, GridUnitType::Auto);
        AddColumn(Line, GridUnitType::Star);
        Line.Margin({ 8, 8, 8, 8 });
        Grid::SetColumn(Labels, 1);
        Line.Children().Append(Box);
        Line.Children().Append(Labels);
        Button Item;
        Item.Style(FindStyle(L"Flat"));
        Item.Background(Fill(FromArgb(0)));
        Item.BorderThickness({ 0, 0, 0, 0 });
        Item.Margin({ -8, Index ? 0.0 : 10.0, -8, 0 });
        Item.HorizontalAlignment(HorizontalAlignment::Stretch);
        Item.HorizontalContentAlignment(HorizontalAlignment::Stretch);
        Item.Content(Line);
        SetControlName(Item, Choice.Name + (Choice.On ? L", on" : L", off"));
        Item.Click([States, Index, Box, Name = Choice.Name](const auto& Sender, const auto&)
        {
            const bool On = !(*States)[Index];
            (*States)[Index] = On;
            ShowCheck(Box, On);
            SetControlName(Sender.template as<Button>(), Name + (On ? L", on" : L", off"));
        });
        Content.Children().Append(Item);
    }
    const DialogView Dialog = CreateDialogView(440, Close);
    *Layer = winrt::make_weak(Dialog.Layer);
    Dialog.Title.Text(Title);
    Dialog.Body.Child(Content);
    AddDialogButton(Dialog, AcceptName, true, [Layer, States, Accept = std::move(Accept)]
    {
        Submit([Layer, States, Accept]
        {
            RemoveDialog(Layer->get());
            Accept(*States);
        });
    });
    AddDialogButton(Dialog, L"Cancel", false, Close);
    const auto First = Dialog.Buttons.Children().GetAt(0).as<Button>();
    First.Loaded([](const auto& Sender, const auto&) { Sender.template as<Button>().Focus(FocusState::Programmatic); });
}

void RefreshSettingsIcons()
{
    if (!PageWindow) return;
    for (const auto& [Frame, Step] : StepIcons) FillStepIcon(Frame, Step);
    if (ShortcutIcon) FillShortcutIcon();
}

void RefreshSettingsWindow()
{
    if (PageWindow && Current->Root) LoadModel();
}

bool TranslateSettingsMessage(MSG& Message)
{
    return PageWindow && TranslateXamlMessage(Current->Source, Message);
}
