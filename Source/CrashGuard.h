#pragma once
#include <algorithm>

// Notices when Explorer keeps closing soon after a start or a change. Times are in milliseconds.
class CrashGuard
{
public:
    void OnConnect(unsigned long long Now) { LastEvent = Now; }

    // Returns true when the app must stop changing the taskbars.
    bool OnExit(unsigned long long Now)
    {
        Count = LastEvent && Now - LastEvent < Window ? Count + 1 : 0;
        LastEvent = Now;
        return Count >= Limit;
    }

    void Reset() { Count = 0; }

private:
    static constexpr unsigned long long Window = 30000;
    static constexpr int Limit = 3;
    unsigned long long LastEvent = 0;
    int Count = 0;
};
