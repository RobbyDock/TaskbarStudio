#include "Symbols.h"
#include <dbghelp.h>
#include <winhttp.h>
#include <cstdio>
#include <algorithm>
#include <iterator>
#include <vector>

namespace
{
constexpr wchar_t UnsupportedText[] = L"This Windows version is not supported yet.";
constexpr ULONGLONG MaxSymbolFileSize = 256ull * 1024 * 1024;

struct ModuleImage
{
    std::wstring Path;
    std::wstring SymbolFile;
    std::wstring SymbolId;
    DWORD TimeDateStamp = 0;
    DWORD SizeOfImage = 0;
};

struct CodeViewRecord
{
    DWORD Signature;
    GUID Id;
    DWORD Age;
    char FileName[1];
};

bool ReadModuleImage(const std::wstring& Path, ModuleImage& Image)
{
    Image.Path = Path;
    HMODULE Module = LoadLibraryExW(Image.Path.c_str(), nullptr, LOAD_LIBRARY_AS_IMAGE_RESOURCE | LOAD_LIBRARY_AS_DATAFILE);
    if (!Module) return false;

    // The low bits of a resource module handle are flags.
    BYTE* Base = reinterpret_cast<BYTE*>(reinterpret_cast<ULONG_PTR>(Module) & ~static_cast<ULONG_PTR>(0xFFFF));
    auto Headers = reinterpret_cast<IMAGE_NT_HEADERS64*>(Base + reinterpret_cast<IMAGE_DOS_HEADER*>(Base)->e_lfanew);
    Image.TimeDateStamp = Headers->FileHeader.TimeDateStamp;
    Image.SizeOfImage = Headers->OptionalHeader.SizeOfImage;

    const auto& Directory = Headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_DEBUG];
    auto Entries = reinterpret_cast<IMAGE_DEBUG_DIRECTORY*>(Base + Directory.VirtualAddress);
    for (DWORD Index = 0; Index < Directory.Size / sizeof(IMAGE_DEBUG_DIRECTORY); Index++)
    {
        if (Entries[Index].Type != IMAGE_DEBUG_TYPE_CODEVIEW) continue;
        auto Record = reinterpret_cast<CodeViewRecord*>(Base + Entries[Index].AddressOfRawData);
        if (Record->Signature != 0x53445352) continue;

        const GUID& Id = Record->Id;
        wchar_t Text[64];
        swprintf_s(Text, L"%08X%04X%04X%02X%02X%02X%02X%02X%02X%02X%02X%X", Id.Data1, Id.Data2, Id.Data3,
            Id.Data4[0], Id.Data4[1], Id.Data4[2], Id.Data4[3], Id.Data4[4], Id.Data4[5], Id.Data4[6], Id.Data4[7], Record->Age);
        Image.SymbolId = Text;

        // The file name becomes part of a path and a web address.
        const std::string Name = Record->FileName;
        const std::string File = Name.substr(Name.find_last_of("\\/") + 1);
        if (File.empty() || File.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._-") != std::string::npos) Image.SymbolId.clear();
        else Image.SymbolFile.assign(File.begin(), File.end());
        break;
    }
    FreeLibrary(Module);
    return !Image.SymbolId.empty();
}

struct InternetHandle
{
    HINTERNET Value;
    ~InternetHandle() { if (Value) WinHttpCloseHandle(Value); }
};

bool DownloadSymbols(const ModuleImage& Image, const std::wstring& Target)
{
    InternetHandle Session = { WinHttpOpen(L"SymbolClient/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0) };
    if (!Session.Value) return false;
    InternetHandle Connection = { WinHttpConnect(Session.Value, L"msdl.microsoft.com", INTERNET_DEFAULT_HTTPS_PORT, 0) };
    if (!Connection.Value) return false;

    std::wstring Path = L"/download/symbols/" + Image.SymbolFile + L"/" + Image.SymbolId + L"/" + Image.SymbolFile;
    InternetHandle Request = { WinHttpOpenRequest(Connection.Value, L"GET", Path.c_str(), nullptr, nullptr, nullptr, WINHTTP_FLAG_SECURE) };
    if (!Request.Value ||
        !WinHttpSendRequest(Request.Value, nullptr, 0, nullptr, 0, 0, 0) ||
        !WinHttpReceiveResponse(Request.Value, nullptr))
    {
        return false;
    }

    DWORD StatusCode = 0;
    DWORD StatusSize = sizeof(StatusCode);
    WinHttpQueryHeaders(Request.Value, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &StatusCode, &StatusSize, nullptr);
    if (StatusCode != HTTP_STATUS_OK) return false;

    HANDLE File = CreateFileW(Target.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (File == INVALID_HANDLE_VALUE) return false;

    std::vector<BYTE> Buffer(64 * 1024);
    ULONGLONG Total = 0;
    bool Complete = false;
    for (;;)
    {
        DWORD Read = 0;
        DWORD Written = 0;
        if (!WinHttpReadData(Request.Value, Buffer.data(), static_cast<DWORD>(Buffer.size()), &Read)) break;
        if (Read == 0) { Complete = Total > 0; break; }
        Total += Read;
        if (Total > MaxSymbolFileSize || !WriteFile(File, Buffer.data(), Read, &Written, nullptr) || Written != Read) break;
    }
    CloseHandle(File);
    if (!Complete) DeleteFileW(Target.c_str());
    return Complete;
}

struct SymbolSearch
{
    DWORD64 Base;
    const std::vector<const wchar_t*>& Names;
    ModuleOffsets& Offsets;
};

BOOL CALLBACK MatchSymbol(PSYMBOL_INFOW Symbol, ULONG, PVOID Context)
{
    auto Search = static_cast<SymbolSearch*>(Context);
    for (size_t Index = 0; Index < Search->Names.size(); Index++)
    {
        if (wcscmp(Symbol->Name, Search->Names[Index]) == 0) Search->Offsets.Functions[Index] = static_cast<DWORD>(Symbol->Address - Search->Base);
    }
    return TRUE;
}

bool HasAll(const ModuleOffsets& Offsets, size_t Count)
{
    for (size_t Index = 0; Index < Count; Index++)
    {
        if (!Offsets.Functions[Index]) return false;
    }
    return true;
}

void ReadSymbols(const ModuleImage& Image, const std::wstring& Folder, const std::vector<const wchar_t*>& Names, ModuleOffsets& Offsets)
{
    HANDLE Process = GetCurrentProcess();
    SymSetOptions(SYMOPT_EXACT_SYMBOLS | SYMOPT_FAIL_CRITICAL_ERRORS);
    if (!SymInitializeW(Process, Folder.c_str(), FALSE)) return;
    if (DWORD64 Base = SymLoadModuleExW(Process, nullptr, Image.Path.c_str(), nullptr, 0x180000000, 0, nullptr, 0))
    {
        SymbolSearch Search = { Base, Names, Offsets };
        SymEnumSymbolsW(Process, Base, L"*", MatchSymbol, &Search);
    }
    SymCleanup(Process);
}

std::wstring GetCachePath(const std::wstring& DataFolder) { return DataFolder + L"\\Offsets.ini"; }

std::wstring KeyName(size_t Index) { return L"Function" + std::to_wstring(Index); }

// Changes when the app needs other functions.
std::wstring GetNamesId(const std::vector<const wchar_t*>& Names)
{
    DWORD Hash = 2166136261u;
    for (const wchar_t* Name : Names) do Hash = (Hash ^ *Name) * 16777619u; while (*Name++);
    return std::to_wstring(Hash);
}

// Remembers a build that misses a function, so that its symbols are not downloaded again.
constexpr wchar_t MissingKey[] = L"Missing";

bool IsKnownToMiss(const std::wstring& DataFolder, const ModuleImage& Image, const std::vector<const wchar_t*>& Names)
{
    wchar_t Text[16] = L"";
    GetPrivateProfileStringW(Image.SymbolId.c_str(), MissingKey, L"", Text, ARRAYSIZE(Text), GetCachePath(DataFolder).c_str());
    return GetNamesId(Names) == Text;
}

// Each Windows build has its own section.
bool ReadCache(const std::wstring& DataFolder, const ModuleImage& Image, const std::vector<const wchar_t*>& Names, size_t Required, ModuleOffsets& Offsets)
{
    const std::wstring Cache = GetCachePath(DataFolder);
    if (GetPrivateProfileIntW(Image.SymbolId.c_str(), L"Count", 0, Cache.c_str()) != Names.size()) return false;
    Offsets.TimeDateStamp = Image.TimeDateStamp;
    Offsets.SizeOfImage = Image.SizeOfImage;
    for (size_t Index = 0; Index < Names.size(); Index++)
    {
        Offsets.Functions[Index] = GetPrivateProfileIntW(Image.SymbolId.c_str(), KeyName(Index).c_str(), 0, Cache.c_str());
    }
    return HasAll(Offsets, Required);
}
}

bool ReadCachedOffsets(const std::wstring& DataFolder, const std::wstring& ModulePath, const std::vector<const wchar_t*>& Names, size_t Required, ModuleOffsets& Offsets)
{
    Offsets = {};
    ModuleImage Image;
    return Names.size() <= MaxFunctions && ReadModuleImage(ModulePath, Image) && ReadCache(DataFolder, Image, Names, Required, Offsets);
}

ResolveStatus ResolveOffsets(const std::wstring& DataFolder, const std::wstring& ModulePath, const std::vector<const wchar_t*>& Names, size_t Required, ModuleOffsets& Offsets, std::wstring& Error)
{
    Offsets = {};
    ModuleImage Image;
    if (Names.size() > MaxFunctions || !ReadModuleImage(ModulePath, Image))
    {
        Error = L"Could not read the Windows taskbar files.";
        return ResolveStatus::NotReachable;
    }
    Offsets.TimeDateStamp = Image.TimeDateStamp;
    Offsets.SizeOfImage = Image.SizeOfImage;

    if (ReadCache(DataFolder, Image, Names, Required, Offsets)) return ResolveStatus::Found;
    if (IsKnownToMiss(DataFolder, Image, Names))
    {
        Error = UnsupportedText;
        return ResolveStatus::NotSupported;
    }

    const std::wstring SymbolFile = DataFolder + L"\\" + Image.SymbolFile;
    if (!DownloadSymbols(Image, SymbolFile))
    {
        Error = L"Could not download data for this Windows version. Trying again later.";
        return ResolveStatus::NotReachable;
    }
    ReadSymbols(Image, DataFolder, Names, Offsets);
    DeleteFileW(SymbolFile.c_str());
    const std::wstring Cache = GetCachePath(DataFolder);
    if (!HasAll(Offsets, Required))
    {
        // A damaged file has no functions at all, so another download can help.
        const bool Read = std::any_of(std::begin(Offsets.Functions), std::end(Offsets.Functions), [](DWORD Offset) { return Offset != 0; });
        if (Read) WritePrivateProfileStringW(Image.SymbolId.c_str(), MissingKey, GetNamesId(Names).c_str(), Cache.c_str());
        Error = UnsupportedText;
        return Read ? ResolveStatus::NotSupported : ResolveStatus::NotReachable;
    }
    for (size_t Index = 0; Index < Names.size(); Index++)
    {
        WritePrivateProfileStringW(Image.SymbolId.c_str(), KeyName(Index).c_str(), std::to_wstring(Offsets.Functions[Index]).c_str(), Cache.c_str());
    }
    WritePrivateProfileStringW(Image.SymbolId.c_str(), L"Count", std::to_wstring(Names.size()).c_str(), Cache.c_str());
    return ResolveStatus::Found;
}
