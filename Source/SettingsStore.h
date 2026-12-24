#pragma once
#include <windows.h>
#include <map>
#include <mutex>
#include <string>
#include <vector>

// Compares names like the INI functions of Windows.
struct NameOrder
{
    bool operator()(const std::wstring& First, const std::wstring& Second) const { return _wcsicmp(First.c_str(), Second.c_str()) < 0; }
};
using IniSection = std::map<std::wstring, std::wstring, NameOrder>;

// Reads all values of a section at once, because Windows opens the file for every call.
IniSection ReadIniSection(const std::wstring& Path, const wchar_t* Section);

// Keeps the choices of the user in an INI file. The values stay in memory until the file changes.
class SettingsStore
{
public:
    void Open(const std::wstring& FilePath)
    {
        Path = FilePath;
        Loaded = false;
    }

    bool ReadFlag(const wchar_t* Name, bool Default = true) const;
    void WriteFlag(const wchar_t* Name, bool Value) const;

    // Returns false when the display has no valid value of its own.
    bool ReadValue(const wchar_t* Section, const std::wstring& DeviceId, int Highest, int& Value) const;
    void WriteValue(const wchar_t* Section, const std::wstring& DeviceId, int Value) const;
    std::wstring ReadText(const wchar_t* Section, const std::wstring& Key) const;

    // An empty text removes the value.
    void WriteText(const wchar_t* Section, const std::wstring& Key, const std::wstring& Text) const;
    void ClearValue(const wchar_t* Section, const std::wstring& DeviceId) const;

    // Lists the displays that have values, also when they are disconnected.
    std::vector<std::wstring> ReadDevices(const std::vector<const wchar_t*>& Sections) const;

private:
    // Returns nullptr when there is no such value.
    const std::wstring* Find(const wchar_t* Section, const std::wstring& Key) const;
    void Refresh() const;
    void Write(const wchar_t* Section, const std::wstring& Key, const wchar_t* Text) const;

    std::wstring Path;
    mutable std::mutex Lock;
    mutable std::map<std::wstring, IniSection, NameOrder> Kept;
    mutable ULONGLONG FileTime = 0;
    mutable ULONGLONG CheckTime = 0;
    mutable bool Loaded = false;
};
