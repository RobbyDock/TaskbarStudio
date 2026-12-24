#pragma once
#include <algorithm>
#include <iterator>

// Gets the minutes to wait before another download. Every failure makes the wait longer.
inline unsigned GetRetryMinutes(int Failures)
{
    constexpr unsigned Minutes[] = { 1, 5, 15, 60, 360 };
    return Minutes[std::clamp(Failures - 1, 0, static_cast<int>(std::size(Minutes)) - 1)];
}
