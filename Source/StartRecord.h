#pragma once
#include <windows.h>

constexpr wchar_t StartRecordKey[] = L"Software\\Taskbar Studio";

// How much the hook DLL does in Explorer. Reduced only changes the sides of the taskbars.
enum StartLevel : DWORD { StartFull, StartReduced, StartOff };

// Counts the starts of Explorer that did not last. It belongs to one version of the taskbar.
struct StartRecord
{
    DWORD Build;
    DWORD Starts;
    DWORD Level;
};

constexpr DWORD AllowedStarts = 2;

inline DWORD GetStartLevel(const StartRecord& Record, DWORD Build) { return Record.Build == Build ? Record.Level : StartFull; }

// Goes to a lower level when Explorer closed too often on this one.
inline StartRecord BeginStart(StartRecord Record, DWORD Build)
{
    if (Record.Build != Build) Record = { Build, 0, StartFull };
    if (Record.Level >= StartOff) return Record;
    if (++Record.Starts > AllowedStarts)
    {
        Record.Level++;
        Record.Starts = Record.Level >= StartOff ? 0 : 1;
    }
    return Record;
}

inline StartRecord ReadStartRecord()
{
    StartRecord Record = {};
    DWORD Size = sizeof(Record);
    if (RegGetValueW(HKEY_CURRENT_USER, StartRecordKey, L"Starts", RRF_RT_REG_BINARY, nullptr, &Record, &Size) != ERROR_SUCCESS || Size != sizeof(Record)) return {};
    return Record;
}

inline void WriteStartRecord(const StartRecord& Record) { RegSetKeyValueW(HKEY_CURRENT_USER, StartRecordKey, L"Starts", REG_BINARY, &Record, sizeof(Record)); }
