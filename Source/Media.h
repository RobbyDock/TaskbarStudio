#pragma once
#include <windows.h>
#include <memory>
#include <string>
#include <vector>

constexpr int CoverSize = 168;

// What plays now. Times are in seconds.
struct MediaState
{
    bool Active = false;
    bool Playing = false;
    bool CanPause = false;
    bool CanGoNext = false;
    bool CanGoBack = false;
    bool CanSeek = false;
    std::wstring Title;
    std::wstring Artist;
    // Premultiplied BGRA pixels of a square, or empty without a cover.
    std::shared_ptr<const std::vector<DWORD>> Cover;
    double Position = 0;
    double Length = 0;
    // The tick count for which the position is right.
    ULONGLONG Time = 0;
};

enum class MediaCommand { Toggle, Next, Back, Seek };

// Follows the app that Windows shows in its own media controls. Owner gets Message after each change.
void WatchMedia(HWND Owner, UINT Message);
void StopMedia();

MediaState GetMedia();

// Position is only for Seek.
void SendMediaCommand(MediaCommand Command, double Position = 0);

// Gets the position at a time, which goes on while something plays.
double GetMediaPosition(const MediaState& State, ULONGLONG Now);

// Writes a time such as 3:07 or 1:02:45.
std::wstring FormatMediaTime(double Seconds);
