// Reads and controls the media session of Windows on a thread of its own, because an app can answer slowly.
#include "Media.h"
#include <shlwapi.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <deque>
#include <mutex>
#include <thread>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Storage.Streams.h>

using namespace winrt::Windows::Media::Control;
using namespace winrt::Windows::Storage::Streams;
using Microsoft::WRL::ComPtr;
using Session = GlobalSystemMediaTransportControlsSession;
using Manager = GlobalSystemMediaTransportControlsSessionManager;

namespace
{
constexpr auto Patience = std::chrono::seconds(2);
constexpr DWORD CheckInterval = 5000;
// An app can report several changes at once.
constexpr DWORD CollectTime = 100;
constexpr uint32_t LargestCover = 8 * 1024 * 1024;

std::mutex Lock;
MediaState Current;
std::deque<std::pair<MediaCommand, double>> Commands;
HWND OwnerWindow;
UINT OwnerMessage;
std::thread Worker;
HANDLE StopEvent;
// Never closed, because an app can still report a change while the thread stops.
HANDLE ChangeEvent;
std::atomic<bool> DetailsChanged;
HANDLE CommandEvent;

// Waits briefly, so an app that hangs can't block the thread. Returns the default if there is no answer.
template <typename Operation> auto WaitFor(const Operation& Task)
{
    using Result = decltype(Task.GetResults());
    if (Task.wait_for(Patience) == winrt::Windows::Foundation::AsyncStatus::Completed) return Task.GetResults();
    Task.Cancel();
    if constexpr (std::is_same_v<Result, bool> || std::is_arithmetic_v<Result>) return Result{};
    else return Result{ nullptr };
}

// Cuts the middle square out of a picture.
std::vector<DWORD> DecodeCover(const uint8_t* Data, uint32_t Size)
{
    ComPtr<IStream> Stream;
    ComPtr<IWICImagingFactory> Factory;
    ComPtr<IWICBitmapDecoder> Decoder;
    ComPtr<IWICBitmapFrameDecode> Frame;
    ComPtr<IWICFormatConverter> Converter;
    ComPtr<IWICBitmapClipper> Clipper;
    ComPtr<IWICBitmapScaler> Scaler;
    UINT Width = 0;
    UINT Height = 0;
    Stream.Attach(SHCreateMemStream(Data, Size));
    if (!Stream || FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&Factory))) ||
        FAILED(Factory->CreateDecoderFromStream(Stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &Decoder)) || FAILED(Decoder->GetFrame(0, &Frame)) || FAILED(Frame->GetSize(&Width, &Height)) || !Width || !Height) return {};
    const INT Side = static_cast<INT>(std::min(Width, Height));
    const WICRect Middle = { (static_cast<INT>(Width) - Side) / 2, (static_cast<INT>(Height) - Side) / 2, Side, Side };
    std::vector<DWORD> Pixels(static_cast<size_t>(CoverSize) * CoverSize);
    if (FAILED(Factory->CreateBitmapClipper(&Clipper)) || FAILED(Clipper->Initialize(Frame.Get(), &Middle)) ||
        FAILED(Factory->CreateBitmapScaler(&Scaler)) || FAILED(Scaler->Initialize(Clipper.Get(), CoverSize, CoverSize, WICBitmapInterpolationModeFant)) ||
        FAILED(Factory->CreateFormatConverter(&Converter)) || FAILED(Converter->Initialize(Scaler.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) ||
        FAILED(Converter->CopyPixels(nullptr, CoverSize * 4, static_cast<UINT>(Pixels.size() * 4), reinterpret_cast<BYTE*>(Pixels.data())))) return {};
    return Pixels;
}

std::shared_ptr<const std::vector<DWORD>> ReadCover(const IRandomAccessStreamReference& Reference)
{
    if (!Reference) return nullptr;
    const auto Stream = WaitFor(Reference.OpenReadAsync());
    if (!Stream || !Stream.Size() || Stream.Size() > LargestCover) return nullptr;
    const uint32_t Size = static_cast<uint32_t>(Stream.Size());
    const Buffer Target(Size);
    const auto Data = WaitFor(Stream.ReadAsync(Target, Size, InputStreamOptions::None));
    if (!Data) return nullptr;
    auto Pixels = std::make_shared<std::vector<DWORD>>(DecodeCover(Data.data(), Data.Length()));
    return Pixels->empty() ? nullptr : Pixels;
}

double ToSeconds(winrt::Windows::Foundation::TimeSpan Time) { return std::chrono::duration<double>(Time).count(); }

// Keeps the texts and cover of the last state when only the playback has changed.
MediaState ReadState(const Session& Source, bool Details, const MediaState& Last)
{
    MediaState State;
    if (!Source) return State;
    const auto Info = Source.GetPlaybackInfo();
    const auto Line = Source.GetTimelineProperties();
    if (!Info || Info.PlaybackStatus() == GlobalSystemMediaTransportControlsSessionPlaybackStatus::Closed) return State;
    if (Details)
    {
        const auto Properties = WaitFor(Source.TryGetMediaPropertiesAsync());
        if (!Properties) return State;
        State.Title = Properties.Title();
        State.Artist = Properties.Artist();
        // A broken picture must not hide the controls.
        try { State.Cover = ReadCover(Properties.Thumbnail()); } catch (const winrt::hresult_error&) {}
    }
    else
    {
        State.Title = Last.Title;
        State.Artist = Last.Artist;
        State.Cover = Last.Cover;
    }
    const auto Controls = Info.Controls();
    State.Active = !State.Title.empty();
    State.Playing = Info.PlaybackStatus() == GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing;
    State.CanPause = Controls.IsPlayPauseToggleEnabled() || Controls.IsPauseEnabled() || Controls.IsPlayEnabled();
    State.CanGoNext = Controls.IsNextEnabled();
    State.CanGoBack = Controls.IsPreviousEnabled();
    State.CanSeek = Controls.IsPlaybackPositionEnabled();
    State.Time = GetTickCount64();
    if (Line)
    {
        State.Length = std::max(0.0, ToSeconds(Line.EndTime() - Line.StartTime()));
        State.Position = std::max(0.0, ToSeconds(Line.Position() - Line.StartTime()));
        // Apps report their position only now and then.
        const double Age = ToSeconds(winrt::clock::now() - Line.LastUpdatedTime());
        if (State.Playing && Age > 0 && Age < 24 * 3600) State.Position += Age;
    }
    return State;
}

void RunCommand(const Session& Target, MediaCommand Command, double Position)
{
    if (!Target) return;
    switch (Command)
    {
    case MediaCommand::Toggle: WaitFor(Target.TryTogglePlayPauseAsync()); break;
    case MediaCommand::Next: WaitFor(Target.TrySkipNextAsync()); break;
    case MediaCommand::Back: WaitFor(Target.TrySkipPreviousAsync()); break;
    case MediaCommand::Seek:
    {
        const auto Start = Target.GetTimelineProperties().StartTime();
        WaitFor(Target.TryChangePlaybackPositionAsync(Start.count() + static_cast<int64_t>(Position * 10000000)));
        break;
    }
    }
}

bool IsSameState(const MediaState& First, const MediaState& Second)
{
    return First.Active == Second.Active && First.Playing == Second.Playing && First.CanPause == Second.CanPause && First.CanGoNext == Second.CanGoNext && First.CanGoBack == Second.CanGoBack && First.CanSeek == Second.CanSeek &&
        First.Title == Second.Title && First.Artist == Second.Artist && First.Cover == Second.Cover && First.Length == Second.Length && std::abs(GetMediaPosition(First, Second.Time) - Second.Position) < 1;
}

void Publish(const MediaState& Next)
{
    const std::lock_guard Guard(Lock);
    const bool Same = IsSameState(Current, Next);
    Current = Next;
    if (!Same) PostMessageW(OwnerWindow, OwnerMessage, 0, 0);
}

void Watch(HANDLE Stop, HANDLE Changed, HANDLE Command)
{
    const Manager Source = WaitFor(Manager::RequestAsync());
    if (!Source) return;
    DetailsChanged = true;
    const auto Signal = [Changed](const auto&, const auto&) { SetEvent(Changed); };
    const auto SignalDetails = [Changed](const auto&, const auto&)
    {
        DetailsChanged = true;
        SetEvent(Changed);
    };
    const auto Switched = Source.CurrentSessionChanged(winrt::auto_revoke, SignalDetails);
    Session Playing{ nullptr };
    Session::MediaPropertiesChanged_revoker PropertiesChanged;
    Session::PlaybackInfoChanged_revoker PlaybackChanged;
    Session::TimelinePropertiesChanged_revoker TimelineChanged;
    MediaState Last;
    const HANDLE Events[] = { Stop, Command, Changed };
    // Returns false when the thread must end. Commands do not wait.
    const auto WaitForChange = [&]
    {
        const DWORD Reason = WaitForMultipleObjects(ARRAYSIZE(Events), Events, FALSE, CheckInterval);
        if (Reason == WAIT_OBJECT_0 + 2) return WaitForMultipleObjects(2, Events, FALSE, CollectTime) != WAIT_OBJECT_0;
        return Reason != WAIT_OBJECT_0;
    };
    do
    {
        try
        {
            const Session Next = Source.GetCurrentSession();
            if (Next != Playing)
            {
                PropertiesChanged.revoke();
                PlaybackChanged.revoke();
                TimelineChanged.revoke();
                Playing = Next;
                DetailsChanged = true;
                if (Playing)
                {
                    PropertiesChanged = Playing.MediaPropertiesChanged(winrt::auto_revoke, SignalDetails);
                    PlaybackChanged = Playing.PlaybackInfoChanged(winrt::auto_revoke, Signal);
                    TimelineChanged = Playing.TimelinePropertiesChanged(winrt::auto_revoke, Signal);
                }
            }
            std::deque<std::pair<MediaCommand, double>> Pending;
            {
                const std::lock_guard Guard(Lock);
                Pending.swap(Commands);
            }
            for (const auto& [Kind, Position] : Pending) RunCommand(Playing, Kind, Position);
            Last = ReadState(Playing, DetailsChanged.exchange(false), Last);
            if (Playing && !Last.Active) DetailsChanged = true;
        }
        catch (const winrt::hresult_error&)
        {
            // The app closed while it was read. The next check starts again.
            Last = {};
            DetailsChanged = true;
        }
        Publish(Last);
    } while (WaitForChange());
}
}

void WatchMedia(HWND Owner, UINT Message)
{
    if (Worker.joinable()) return;
    OwnerWindow = Owner;
    OwnerMessage = Message;
    StopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!ChangeEvent) ChangeEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!CommandEvent) CommandEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    Worker = std::thread([Stop = StopEvent, Changed = ChangeEvent, Command = CommandEvent]
    {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        try { Watch(Stop, Changed, Command); } catch (const winrt::hresult_error&) {}
        winrt::uninit_apartment();
    });
}

void StopMedia()
{
    if (!Worker.joinable()) return;
    SetEvent(StopEvent);
    Worker.join();
    CloseHandle(StopEvent);
    StopEvent = nullptr;
    const std::lock_guard Guard(Lock);
    Current = {};
    Commands.clear();
}

MediaState GetMedia()
{
    const std::lock_guard Guard(Lock);
    return Current;
}

void SendMediaCommand(MediaCommand Command, double Position)
{
    if (!Worker.joinable()) return;
    {
        const std::lock_guard Guard(Lock);
        Commands.push_back({ Command, Position });
    }
    SetEvent(CommandEvent);
}
