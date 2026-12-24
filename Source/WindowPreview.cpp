#include "WindowPreview.h"
#include "FolderApps.h"
#include "FolderPlacement.h"
#include "Flyout.h"
#include "StepIcon.h"
#include <dwmapi.h>
#include <robuffer.h>
#include <algorithm>
#include <map>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.UI.Input.h>
#include <winrt/Windows.UI.Xaml.Input.h>
#include <winrt/Windows.UI.Xaml.Media.h>
#include <winrt/Windows.UI.Xaml.Media.Imaging.h>

using namespace winrt::Windows::UI::Xaml;
using namespace winrt::Windows::UI::Xaml::Controls;
using winrt::Windows::UI::Color;

namespace
{
constexpr int TitleHeight = 40;
constexpr int Margin = 8;
constexpr int SmallIcon = 16;
constexpr int LargeIcon = 32;
constexpr int CloseSize = 32;
constexpr int CloseGap = 4;
constexpr Color CloseColor = { 255, 0xC4, 0x2B, 0x1C };
constexpr int Distance = 12;
constexpr UINT CheckInterval = 50;
// Time for the mouse to cross the gap to the preview.
constexpr ULONGLONG LeaveTime = 400;
// Asks a window to show its own menu. Explorer uses it too, but it is not in the SDK.
constexpr UINT WindowMenuMessage = 0x313;

struct Hover
{
    FolderPlace Place = {};
    RECT Area = {};
    std::vector<PreviewItem> Items;
    ULONGLONG Time = 0;
    // The preview was here before one of its windows closed.
    RECT Before = {};
};

// Never deleted, because XAML can't shut down early.
TaskbarFlyout* Viewer;
HINSTANCE Instance;
std::vector<HTHUMBNAIL> Pictures;
HWND Pointed;
HWND Peeked;
bool MainButton = true;
ULONGLONG EnterTime;
Hover Waiting;
Hover Shown;
ULONGLONG LastInside;
UINT_PTR Timer;

void RemovePictures()
{
    for (HTHUMBNAIL Picture : Pictures) if (Picture) DwmUnregisterThumbnail(Picture);
    Pictures.clear();
}

bool IsVertical() { return Shown.Place.Edge % 2 == 0; }

// Shows only this window at its full size, like the taskbar does. Use nullptr to show all windows again.
void Peek(HWND Window)
{
    // Part of Windows, but not in the SDK.
    using ActivatePeek = HRESULT(WINAPI*)(BOOL Active, HWND Window, HWND Caller, int Kind, void* Unused);
    constexpr int WindowKind = 3;
    static const auto Activate = reinterpret_cast<ActivatePeek>(GetProcAddress(GetModuleHandleW(L"dwmapi.dll"), MAKEINTRESOURCEA(113)));
    if (Window == Peeked || !Activate) return;
    Peeked = Window;
    Activate(Window != nullptr, Window, Viewer->GetWindow(), WindowKind, nullptr);
}

UINT GetHoverTime()
{
    UINT Time = 400;
    SystemParametersInfoW(SPI_GETMOUSEHOVERTIME, 0, &Time, 0);
    return Time;
}

void UpdatePeek()
{
    if (!Pointed) Peek(nullptr);
    else if (Peeked || GetTickCount64() - EnterTime >= GetHoverTime()) Peek(Pointed);
}

Media::ImageSource LoadIcon(const std::wstring& Step, int Size)
{
    const int Pixels = MulDiv(Size, Shown.Place.Dpi, 96);
    const std::vector<DWORD> Colors = LoadStepIcon(Step, Pixels);
    if (Colors.empty()) return nullptr;
    Media::Imaging::WriteableBitmap Bitmap(Pixels, Pixels);
    memcpy(Bitmap.PixelBuffer().data(), Colors.data(), Colors.size() * sizeof(DWORD));
    Bitmap.Invalidate();
    return Bitmap;
}

Image CreateIcon(const std::wstring& Step, int Size)
{
    Image Icon;
    Icon.Source(LoadIcon(Step, Size));
    Icon.Width(Size);
    Icon.Height(Size);
    return Icon;
}

Button CreateClose(HWND Window)
{
    const Button Close = FlyoutParts::CreateButton(L"\uE8BB", L"Close window", CloseSize, false, [Window] { PostMessageW(Window, WM_CLOSE, 0, 0); });
    Close.HorizontalAlignment(HorizontalAlignment::Right);
    Close.VerticalAlignment(VerticalAlignment::Top);
    Close.Margin({ 0, CloseGap, CloseGap, 0 });
    const FontIcon Glyph = Close.Content().as<FontIcon>();
    Glyph.FontSize(10);
    Close.PointerEntered([Close, Glyph](const auto&, const auto&)
    {
        Close.Background(FlyoutParts::Fill(CloseColor));
        Glyph.Foreground(FlyoutParts::Fill(Color{ 255, 255, 255, 255 }));
    });
    Close.PointerExited([Close, Glyph](const auto&, const auto&)
    {
        Close.Background(FlyoutParts::Fill(Color{ 0, 0, 0, 0 }));
        Glyph.Foreground(FlyoutParts::Fill(FlyoutParts::GetTextColor(0xE4)));
    });
    Close.Opacity(0);
    // The folder closes when it loses the focus.
    Close.AllowFocusOnInteraction(false);
    Close.Tapped([](const auto&, const Input::TappedRoutedEventArgs& Event) { Event.Handled(true); });
    return Close;
}

void ShowWindowMenu(HWND Window)
{
    POINT Cursor;
    DWORD Process = 0;
    GetCursorPos(&Cursor);
    Pointed = nullptr;
    Peek(nullptr);
    GetWindowThreadProcessId(Window, &Process);
    AllowSetForegroundWindow(Process);
    PostMessageW(Window, WindowMenuMessage, 0, MAKELPARAM(Cursor.x, Cursor.y));
}

UIElement CreateCard(const PreviewItem& Item, const RECT& Area, bool HasPicture)
{
    using namespace FlyoutParts;
    TextBlock Title = CreateText(Item.Title, 14, 0xC5);
    Title.VerticalAlignment(VerticalAlignment::Top);
    Title.LineHeight(20);
    Title.TextTrimming(TextTrimming::CharacterEllipsis);
    Title.Margin({ Margin + SmallIcon + 8, (TitleHeight - 20) / 2.0, Margin, 0 });
    const Image Icon = CreateIcon(Item.Step, SmallIcon);
    Icon.HorizontalAlignment(HorizontalAlignment::Left);
    Icon.VerticalAlignment(VerticalAlignment::Top);
    Icon.Margin({ Margin, (TitleHeight - SmallIcon) / 2.0, 0, 0 });
    const Button Close = CreateClose(Item.Window);
    Grid Content;
    Content.Children().Append(Icon);
    Content.Children().Append(Title);
    Content.Children().Append(Close);
    if (!HasPicture && Area.bottom - Area.top > TitleHeight)
    {
        const Image Large = CreateIcon(Item.Step, LargeIcon);
        Large.Margin({ 0, TitleHeight - Margin, 0, 0 });
        Content.Children().Append(Large);
    }
    Border Card;
    Card.Width(Area.right - Area.left);
    Card.Height(Area.bottom - Area.top);
    Card.CornerRadius({ 4, 4, 4, 4 });
    Card.Background(Fill(Color{ 0, 0, 0, 0 }));
    Card.Child(Content);
    SetName(Card, Item.Title);
    Card.PointerEntered([Card, Close, Title, Window = Item.Window](const auto&, const auto&)
    {
        Card.Background(Fill(GetTextColor(0x12)));
        Title.Margin({ Title.Margin().Left, Title.Margin().Top, CloseSize + CloseGap, 0 });
        Close.Opacity(1);
        if (!EnterTime) EnterTime = GetTickCount64();
        Pointed = Window;
        UpdatePeek();
    });
    Card.PointerExited([Card, Close, Title, Window = Item.Window](const auto&, const auto&)
    {
        Card.Background(Fill(Color{ 0, 0, 0, 0 }));
        Title.Margin({ Title.Margin().Left, Title.Margin().Top, Margin, 0 });
        Close.Opacity(0);
        if (Pointed == Window) Pointed = nullptr;
    });
    Card.PointerReleased([Window = Item.Window](const auto& Sender, const Input::PointerRoutedEventArgs& Event)
    {
        const auto Change = Event.GetCurrentPoint(Sender.template as<UIElement>()).Properties().PointerUpdateKind();
        MainButton = Change != winrt::Windows::UI::Input::PointerUpdateKind::MiddleButtonReleased && Change != winrt::Windows::UI::Input::PointerUpdateKind::RightButtonReleased;
        if (Change == winrt::Windows::UI::Input::PointerUpdateKind::MiddleButtonReleased) PostMessageW(Window, WM_CLOSE, 0, 0);
        else if (Change == winrt::Windows::UI::Input::PointerUpdateKind::RightButtonReleased) ShowWindowMenu(Window);
    });
    Card.Tapped([Window = Item.Window](const auto&, const auto&)
    {
        // The other buttons send this event too.
        if (!MainButton) return;
        Peek(nullptr);
        SwitchToApp(Window);
        ClosePreview();
    });
    return Card;
}

// Otherwise the area is an app in an open folder.
bool IsOnTaskbar(const Hover& Entry) { return EqualRect(&Entry.Area, &Entry.Place.Tile) != FALSE; }

void Show(const Hover& Next)
{
    RemovePictures();
    Peek(nullptr);
    Pointed = nullptr;
    EnterTime = 0;
    Shown = Next;
    if (!Viewer) Viewer = new TaskbarFlyout();
    Viewer->Clear = true;
    if (Shown.Items.empty() || !Viewer->Create(Instance))
    {
        Viewer->Close();
        return;
    }
    // The previews and the folder stay visible while the other windows are hidden.
    const BOOL Stays = TRUE;
    DwmSetWindowAttribute(Viewer->GetWindow(), DWMWA_EXCLUDED_FROM_PEEK, &Stays, sizeof(Stays));
    const FolderPlace& Place = Shown.Place;
    std::vector<SIZE> Sizes;
    for (const PreviewItem& Item : Shown.Items)
    {
        HTHUMBNAIL Picture = nullptr;
        SIZE Size = {};
        if (FAILED(DwmRegisterThumbnail(Viewer->GetWindow(), Item.Window, &Picture)) || FAILED(DwmQueryThumbnailSourceSize(Picture, &Size)) || Size.cx <= 0 || Size.cy <= 0) Size = { 200, 110 };
        else Size = { MulDiv(Size.cx, 96, Place.Dpi), MulDiv(Size.cy, 96, Place.Dpi) };
        Pictures.push_back(Picture);
        Sizes.push_back(Size);
    }
    const int Room = MulDiv(IsVertical() ? Place.Monitor.bottom - Place.Monitor.top : Place.Monitor.right - Place.Monitor.left, 96, Place.Dpi) - 2 * Distance;
    const PreviewLayout Layout = LayoutPreview(Sizes, IsVertical(), Room);
    const bool Opened = Viewer->Open(Instance, Place, Layout.Panel, false, [&]
    {
        Canvas Cards;
        for (size_t Index = 0; Index < Layout.Cards.size(); Index++)
        {
            const UIElement Card = CreateCard(Shown.Items[Index], Layout.Cards[Index], Pictures[Index] != nullptr);
            Canvas::SetLeft(Card, Layout.Cards[Index].left);
            Canvas::SetTop(Card, Layout.Cards[Index].top);
            Cards.Children().Append(Card);
        }
        return Cards;
    }, IsOnTaskbar(Shown));
    for (size_t Index = 0; Opened && Index < Layout.Pictures.size(); Index++)
    {
        const RECT& Area = Layout.Pictures[Index];
        const auto Scale = [&](long Value) { return static_cast<long>(MulDiv(Value, Place.Dpi, 96)); };
        DWM_THUMBNAIL_PROPERTIES Properties = {};
        Properties.dwFlags = DWM_TNP_RECTDESTINATION | DWM_TNP_VISIBLE | DWM_TNP_OPACITY;
        Properties.rcDestination = { Scale(Area.left), Scale(Area.top), Scale(Area.right), Scale(Area.bottom) };
        Properties.fVisible = TRUE;
        Properties.opacity = 255;
        if (Pictures[Index]) DwmUpdateThumbnailProperties(Pictures[Index], &Properties);
    }
    LastInside = GetTickCount64();
}

// Whether a window shows its menu now.
bool HasMenu(const PreviewItem& Item)
{
    GUITHREADINFO Info = { sizeof(Info) };
    return GetGUIThreadInfo(GetWindowThreadProcessId(Item.Window, nullptr), &Info) && (Info.flags & (GUI_INMENUMODE | GUI_SYSTEMMENUMODE | GUI_POPUPMENUMODE));
}

bool IsInside(POINT Cursor, const RECT& Window)
{
    if (PtInRect(&Window, Cursor) || PtInRect(&Shown.Area, Cursor) || PtInRect(&Shown.Before, Cursor)) return true;
    // The way to the preview can go over other apps of the folder.
    RECT Way;
    UnionRect(&Way, &Window, &Shown.Area);
    return !IsOnTaskbar(Shown) && PtInRect(&Way, Cursor);
}

void CALLBACK Check(HWND, UINT, UINT_PTR, DWORD)
{
    POINT Cursor;
    UINT HoverTime = GetHoverTime();
    GetCursorPos(&Cursor);
    const ULONGLONG Now = GetTickCount64();
    if (Waiting.Time && !PtInRect(&Waiting.Area, Cursor)) Waiting = {};
    // An open preview changes at once to the next button on the taskbar.
    if (Waiting.Time && IsOnTaskbar(Waiting) && Viewer && Viewer->IsOpen()) HoverTime = 0;
    if (Waiting.Time && Now - Waiting.Time >= HoverTime)
    {
        const Hover Next = std::move(Waiting);
        Waiting = {};
        Show(Next);
    }
    if (Viewer && Viewer->IsOpen())
    {
        RECT Window;
        GetWindowRect(Viewer->GetWindow(), &Window);
        if (IsInside(Cursor, Window) || std::any_of(Shown.Items.begin(), Shown.Items.end(), HasMenu)) LastInside = Now;
        UpdatePeek();
        // Leaves out windows that closed in the meantime.
        Hover Left = Shown;
        std::erase_if(Left.Items, [](const PreviewItem& Item) { return !IsWindow(Item.Window) || !IsWindowVisible(Item.Window); });
        if (Now - LastInside > LeaveTime) ClosePreview();
        else if (Left.Items.size() != Shown.Items.size())
        {
            UnionRect(&Left.Before, &Left.Before, &Window);
            Show(Left);
        }
    }
    if (Waiting.Time || (Viewer && (Viewer->IsOpen() || IsWindowVisible(Viewer->GetWindow())))) return;
    RemovePictures();
    KillTimer(nullptr, Timer);
    Timer = 0;
}
}

std::vector<PreviewItem> FindPreviewItems(const std::wstring& Step)
{
    std::vector<AppWindow> Windows = FindStepWindows(Step);
    SortByAge(Windows);
    std::vector<PreviewItem> Items;
    for (const AppWindow& Item : Windows) Items.push_back({ Item.Window, Item.Title, Step });
    return Items;
}

bool HasPreview(const RECT& Hovered) { return (Waiting.Time && EqualRect(&Waiting.Area, &Hovered)) || (Viewer && Viewer->IsOpen() && EqualRect(&Shown.Area, &Hovered)); }

void HoverPreview(HINSTANCE Module, const FolderPlace& Place, const RECT& Hovered, const std::vector<PreviewItem>& Items)
{
    if (HasPreview(Hovered) || (Items.empty() && !(Viewer && Viewer->IsOpen()))) return;
    Instance = Module;
    Waiting = { Place, Hovered, Items, GetTickCount64() };
    if (!Timer) Timer = SetTimer(nullptr, 0, CheckInterval, Check);
}

void ShowPreview(HINSTANCE Module, const FolderPlace& Place, const RECT& Hovered, const std::vector<PreviewItem>& Items)
{
    Waiting = {};
    if (Viewer && Viewer->IsOpen() && EqualRect(&Shown.Area, &Hovered)) return;
    Instance = Module;
    Show({ Place, Hovered, Items });
    if (!Timer) Timer = SetTimer(nullptr, 0, CheckInterval, Check);
}

void ClosePreview()
{
    Waiting = {};
    Pointed = nullptr;
    if (!Viewer) return;
    Peek(nullptr);
    Viewer->Close();
}
