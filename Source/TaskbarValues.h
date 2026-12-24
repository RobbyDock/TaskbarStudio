#pragma once
#include "Shared.h"
#include <unordered_map>

// Remembers which taskbar each settings object belongs to and the values it returned.
// Explorer can crash when a value changes while a taskbar closes, so a taskbar that
// is about to be replaced keeps the values it had.
class TaskbarValues
{
public:
    void Add(void* Settings, HWND Taskbar)
    {
        AcquireSRWLockExclusive(&Lock);
        Entries[Settings] = { Taskbar, Generation };
        ReleaseSRWLockExclusive(&Lock);
    }

    void Remove(void* Settings)
    {
        AcquireSRWLockExclusive(&Lock);
        Entries.erase(Settings);
        ReleaseSRWLockExclusive(&Lock);
    }

    HWND FindTaskbar(void* Settings)
    {
        AcquireSRWLockShared(&Lock);
        const auto Entry = Entries.find(Settings);
        HWND Taskbar = Entry == Entries.end() ? nullptr : Entry->second.Taskbar;
        ReleaseSRWLockShared(&Lock);
        return Taskbar;
    }

    // Call it before all taskbars are replaced.
    void KeepCurrent()
    {
        AcquireSRWLockExclusive(&Lock);
        Generation++;
        ReleaseSRWLockExclusive(&Lock);
    }

    template <typename Reader>
    int Read(void* Settings, DisplaySetting Setting, Reader ReadNew)
    {
        AcquireSRWLockShared(&Lock);
        auto Entry = Entries.find(Settings);
        const bool Closing = Entry != Entries.end() && Entry->second.Generation != Generation && Entry->second.Known[Setting];
        const int Kept = Closing ? Entry->second.Values[Setting] : 0;
        ReleaseSRWLockShared(&Lock);
        if (Closing) return Kept;

        const int Value = ReadNew();
        AcquireSRWLockExclusive(&Lock);
        Entry = Entries.find(Settings);
        if (Entry != Entries.end() && Entry->second.Generation == Generation)
        {
            Entry->second.Values[Setting] = Value;
            Entry->second.Known[Setting] = true;
        }
        ReleaseSRWLockExclusive(&Lock);
        return Value;
    }

private:
    struct Entry
    {
        HWND Taskbar;
        LONG Generation;
        int Values[DisplaySettingCount];
        bool Known[DisplaySettingCount];
    };

    SRWLOCK Lock = SRWLOCK_INIT;
    LONG Generation = 0;
    std::unordered_map<void*, Entry> Entries;
};
