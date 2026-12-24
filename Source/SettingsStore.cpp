#include "SettingsStore.h"
#include <algorithm>

namespace
{
constexpr wchar_t General[] = L"General";
// Changes from outside show up after this time.
constexpr ULONGLONG CheckInterval = 100;

std::wstring Trim(const std::wstring& Text)
{
    const size_t First = Text.find_first_not_of(L" \t\r\n");
    if (First == std::wstring::npos) return L"";
    return Text.substr(First, Text.find_last_not_of(L" \t\r\n") - First + 1);
}
}

IniSection ReadIniSection(const std::wstring& Path, const wchar_t* Section)
{
    IniSection Values;
    std::vector<wchar_t> Lines(32767);
    GetPrivateProfileSectionW(Section, Lines.data(), static_cast<DWORD>(Lines.size()), Path.c_str());
    for (const wchar_t* Line = Lines.data(); *Line; Line += wcslen(Line) + 1)
    {
        const std::wstring Text = Line;
        const size_t Split = Text.find(L'=');
        if (Split == std::wstring::npos) continue;
        std::wstring Value = Trim(Text.substr(Split + 1));
        if (Value.size() >= 2 && Value.front() == Value.back() && (Value.front() == L'"' || Value.front() == L'\'')) Value = Value.substr(1, Value.size() - 2);
        Values.emplace(Trim(Text.substr(0, Split)), Value);
    }
    return Values;
}

void SettingsStore::Refresh() const
{
    const ULONGLONG Now = GetTickCount64();
    if (Loaded && Now - CheckTime < CheckInterval) return;
    CheckTime = Now;
    WIN32_FILE_ATTRIBUTE_DATA Info = {};
    GetFileAttributesExW(Path.c_str(), GetFileExInfoStandard, &Info);
    const ULONGLONG Time = static_cast<ULONGLONG>(Info.ftLastWriteTime.dwHighDateTime) << 32 | Info.ftLastWriteTime.dwLowDateTime;
    if (Loaded && Time == FileTime) return;
    Loaded = true;
    FileTime = Time;
    Kept.clear();
    std::vector<wchar_t> Names(32767);
    GetPrivateProfileSectionNamesW(Names.data(), static_cast<DWORD>(Names.size()), Path.c_str());
    for (const wchar_t* Name = Names.data(); *Name; Name += wcslen(Name) + 1) Kept.emplace(Name, ReadIniSection(Path, Name));
}

const std::wstring* SettingsStore::Find(const wchar_t* Section, const std::wstring& Key) const
{
    Refresh();
    const auto Values = Kept.find(Section);
    if (Values == Kept.end()) return nullptr;
    const auto Value = Values->second.find(Key);
    return Value == Values->second.end() ? nullptr : &Value->second;
}

void SettingsStore::Write(const wchar_t* Section, const std::wstring& Key, const wchar_t* Text) const
{
    const std::lock_guard Guard(Lock);
    WritePrivateProfileStringW(Section, Key.c_str(), Text, Path.c_str());
    Loaded = false;
}

bool SettingsStore::ReadFlag(const wchar_t* Name, bool Default) const
{
    const std::lock_guard Guard(Lock);
    const std::wstring* Text = Find(General, Name);
    return Text ? _wtoi(Text->c_str()) != 0 : Default;
}

bool SettingsStore::ReadValue(const wchar_t* Section, const std::wstring& DeviceId, int Highest, int& Value) const
{
    const std::lock_guard Guard(Lock);
    const std::wstring* Text = Find(Section, DeviceId);
    const int Stored = Text ? _wtoi(Text->c_str()) : -1;
    if (Stored < 0 || Stored > Highest) return false;
    Value = Stored;
    return true;
}

std::wstring SettingsStore::ReadText(const wchar_t* Section, const std::wstring& Key) const
{
    const std::lock_guard Guard(Lock);
    const std::wstring* Text = Find(Section, Key);
    return Text ? *Text : L"";
}

void SettingsStore::WriteFlag(const wchar_t* Name, bool Value) const { Write(General, Name, Value ? L"1" : L"0"); }

void SettingsStore::WriteValue(const wchar_t* Section, const std::wstring& DeviceId, int Value) const { Write(Section, DeviceId, std::to_wstring(Value).c_str()); }

void SettingsStore::WriteText(const wchar_t* Section, const std::wstring& Key, const std::wstring& Text) const { Write(Section, Key, Text.empty() ? nullptr : Text.c_str()); }

void SettingsStore::ClearValue(const wchar_t* Section, const std::wstring& DeviceId) const { Write(Section, DeviceId, nullptr); }

std::vector<std::wstring> SettingsStore::ReadDevices(const std::vector<const wchar_t*>& Sections) const
{
    std::vector<std::wstring> Devices;
    std::vector<wchar_t> Text(32767);
    for (const wchar_t* Section : Sections)
    {
        GetPrivateProfileSectionW(Section, Text.data(), static_cast<DWORD>(Text.size()), Path.c_str());
        for (const wchar_t* Line = Text.data(); *Line; Line += wcslen(Line) + 1)
        {
            const std::wstring Entry = Line;
            const std::wstring Device = Entry.substr(0, Entry.find(L'='));
            const bool Known = std::any_of(Devices.begin(), Devices.end(), [&](const std::wstring& Other) { return _wcsicmp(Other.c_str(), Device.c_str()) == 0; });
            if (!Device.empty() && !Known) Devices.push_back(Device);
        }
    }
    return Devices;
}
