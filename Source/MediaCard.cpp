#include "Flyout.h"
#include "Media.h"
#include "MediaCard.h"
#include "Theme.h"
#include <robuffer.h>
#include <cmath>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.UI.Xaml.Controls.Primitives.h>
#include <winrt/Windows.UI.Xaml.Media.h>
#include <winrt/Windows.UI.Xaml.Media.Imaging.h>

using namespace winrt::Windows::UI::Xaml;
using namespace winrt::Windows::UI::Xaml::Controls;

namespace
{
constexpr int CardWidth = 336;
constexpr int CardHeight = 156;
constexpr int ShortCardHeight = 116;
constexpr double CoverLength = 84;
constexpr UINT ClockInterval = 500;
// The slider waits until the user stops for a moment.
constexpr ULONGLONG SeekDelay = 300;
constexpr ULONGLONG SeekSettleTime = 1500;

// Never deleted, because XAML can't shut down early.
struct CardView
{
    TaskbarFlyout Panel;
    Border Cover{ nullptr };
    TextBlock Title{ nullptr };
    TextBlock Artist{ nullptr };
    Button Back{ nullptr };
    Button Toggle{ nullptr };
    Button Next{ nullptr };
    Slider Line{ nullptr };
    TextBlock Position{ nullptr };
    TextBlock Length{ nullptr };
};
CardView* View;
UINT_PTR Timer;
FolderPlace CardPlace;
bool HasLine;
bool Updating;
ULONGLONG SeekTime;
double SeekPosition;
bool SeekPending;
std::shared_ptr<const std::vector<DWORD>> ShownCover;
bool CoverKnown;

void ShowCover(const MediaState& State)
{
    if (CoverKnown && State.Cover == ShownCover) return;
    CoverKnown = true;
    ShownCover = State.Cover;
    if (!State.Cover)
    {
        View->Cover.Background(FlyoutParts::Fill(FlyoutParts::GetTextColor(0x14)));
        View->Cover.Child(FlyoutParts::CreateGlyph(L"\uE8D6", 32, FlyoutParts::GetTextColor(0x9E)));
        return;
    }
    const Media::Imaging::WriteableBitmap Bitmap(CoverSize, CoverSize);
    uint8_t* Target = nullptr;
    winrt::check_hresult(Bitmap.PixelBuffer().as<::Windows::Storage::Streams::IBufferByteAccess>()->Buffer(&Target));
    memcpy(Target, State.Cover->data(), State.Cover->size() * sizeof(DWORD));
    Bitmap.Invalidate();
    Media::ImageBrush Picture;
    Picture.ImageSource(Bitmap);
    View->Cover.Child(nullptr);
    View->Cover.Background(Picture);
}

void Update()
{
    const MediaState State = GetMedia();
    if (!State.Active)
    {
        View->Panel.Close();
        return;
    }
    const ULONGLONG Now = GetTickCount64();
    if (SeekPending && Now - SeekTime > SeekDelay)
    {
        SeekPending = false;
        SeekTime = Now;
        SendMediaCommand(MediaCommand::Seek, SeekPosition);
    }
    ShowCover(State);
    View->Title.Text(State.Title);
    View->Artist.Text(State.Artist);
    View->Back.IsEnabled(State.CanGoBack);
    View->Next.IsEnabled(State.CanGoNext);
    View->Toggle.IsEnabled(State.CanPause);
    View->Toggle.Content().as<FontIcon>().Glyph(State.Playing ? L"\uE769" : L"\uE768");
    FlyoutParts::SetName(View->Toggle, State.Playing ? L"Pause" : L"Play");
    if (!HasLine) return;
    // The app needs a moment before it reports the new position.
    const bool Moved = SeekPending || (SeekTime && Now - SeekTime < SeekSettleTime);
    const double Position = Moved ? SeekPosition : GetMediaPosition(State, Now);
    Updating = true;
    View->Line.Maximum(std::max(1.0, State.Length));
    View->Line.Value(Position);
    View->Line.IsEnabled(State.CanSeek);
    Updating = false;
    View->Position.Text(FormatMediaTime(Position));
    View->Length.Text(FormatMediaTime(State.Length));
}

void CALLBACK OnClock(HWND, UINT, UINT_PTR, DWORD)
{
    try { if (View->Panel.IsOpen()) Update(); } catch (const winrt::hresult_error&) { View->Panel.Close(); }
    if (View->Panel.IsOpen()) return;
    KillTimer(nullptr, Timer);
    Timer = 0;
}

UIElement CreateContent()
{
    using namespace FlyoutParts;
    View->Cover = Border();
    View->Cover.Width(CoverLength);
    View->Cover.Height(CoverLength);
    View->Cover.CornerRadius({ 6, 6, 6, 6 });
    View->Cover.HorizontalAlignment(HorizontalAlignment::Left);
    View->Cover.VerticalAlignment(VerticalAlignment::Top);
    CoverKnown = false;
    View->Title = CreateText(L"", 14, 0xFF, true);
    View->Artist = CreateText(L"", 12, 0xC5);
    View->Artist.Margin({ 0, 1, 0, 6 });
    View->Back = CreateButton(L"\uE892", L"Previous", 36, false, [] { SendMediaCommand(MediaCommand::Back); });
    View->Toggle = CreateButton(L"\uE768", L"Play", 36, true, [] { SendMediaCommand(MediaCommand::Toggle); });
    View->Next = CreateButton(L"\uE893", L"Next", 36, false, [] { SendMediaCommand(MediaCommand::Next); });
    View->Toggle.Margin({ 6, 0, 6, 0 });
    View->Toggle.Loaded([](const auto& Sender, const auto&) { Sender.template as<Button>().Focus(FocusState::Programmatic); });
    StackPanel Buttons;
    Buttons.Orientation(Orientation::Horizontal);
    // The symbol lines up with the texts above it.
    Buttons.Margin({ -10, 0, 0, 0 });
    for (const Button& Item : { View->Back, View->Toggle, View->Next }) Buttons.Children().Append(Item);
    StackPanel Texts;
    Texts.Margin({ CoverLength + 16, 0, 0, 0 });
    Texts.Children().Append(View->Title);
    Texts.Children().Append(View->Artist);
    Texts.Children().Append(Buttons);
    Grid Top;
    Top.Height(CoverLength);
    Top.Children().Append(View->Cover);
    Top.Children().Append(Texts);
    StackPanel Content;
    Content.Padding({ 16, 16, 16, 8 });
    Content.Children().Append(Top);
    if (!HasLine) return Content;

    View->Position = CreateText(L"", 12, 0xC5);
    View->Length = CreateText(L"", 12, 0xC5);
    for (const TextBlock& Time : { View->Position, View->Length }) Time.VerticalAlignment(VerticalAlignment::Center);
    View->Length.HorizontalAlignment(HorizontalAlignment::Right);
    View->Line = Slider();
    View->Line.Margin({ 48, 0, 48, 0 });
    View->Line.StepFrequency(1);
    View->Line.LargeChange(10);
    View->Line.IsThumbToolTipEnabled(false);
    View->Line.VerticalAlignment(VerticalAlignment::Center);
    View->Line.Style(CreateSliderStyle());
    SetName(View->Line, L"Position");
    View->Line.ValueChanged([](const auto&, const Primitives::RangeBaseValueChangedEventArgs& Event)
    {
        if (Updating) return;
        SeekPosition = Event.NewValue();
        SeekTime = GetTickCount64();
        SeekPending = true;
        View->Position.Text(FormatMediaTime(SeekPosition));
    });
    Grid Bottom;
    Bottom.Height(40);
    Bottom.Margin({ 0, 6, 0, 0 });
    Bottom.Children().Append(View->Position);
    Bottom.Children().Append(View->Line);
    Bottom.Children().Append(View->Length);
    Content.Children().Append(Bottom);
    return Content;
}

bool OpenCard(HINSTANCE Instance)
{
    HasLine = GetMedia().Length > 0;
    SeekPending = false;
    SeekTime = 0;
    return View->Panel.Open(Instance, CardPlace, { CardWidth, HasLine ? CardHeight : ShortCardHeight }, true, []
    {
        const UIElement Content = CreateContent();
        Update();
        return Content;
    });
}
}

void ToggleMediaCard(HINSTANCE Instance, const FolderPlace& Place)
{
    if (!View) View = new CardView();
    const bool Closed = View->Panel.WasClosedByClick();
    if (View->Panel.IsOpen()) View->Panel.Close();
    else if (!Closed && GetMedia().Active)
    {
        CardPlace = Place;
        if (OpenCard(Instance)) Timer = SetTimer(nullptr, Timer, ClockInterval, OnClock);
    }
}

void RefreshMediaCard()
{
    if (!View || !View->Panel.IsOpen()) return;
    try { Update(); } catch (const winrt::hresult_error&) { View->Panel.Close(); }
}

bool TranslateMediaMessage(MSG& Message) { return View && View->Panel.Translate(Message); }
