#include "Media.h"
#include <algorithm>

double GetMediaPosition(const MediaState& State, ULONGLONG Now)
{
    const double Passed = State.Playing && Now > State.Time ? static_cast<double>(Now - State.Time) / 1000 : 0;
    const double Position = std::max(0.0, State.Position + Passed);
    return State.Length > 0 ? std::min(Position, State.Length) : Position;
}

std::wstring FormatMediaTime(double Seconds)
{
    const long long Total = static_cast<long long>(std::clamp(Seconds, 0.0, 359999.0));
    wchar_t Text[16];
    if (Total >= 3600) swprintf_s(Text, L"%lld:%02lld:%02lld", Total / 3600, Total / 60 % 60, Total % 60);
    else swprintf_s(Text, L"%lld:%02lld", Total / 60, Total % 60);
    return Text;
}
