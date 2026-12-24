// Fetches and reads the icons of websites.
#include "SiteIcons.h"
#include "FolderIcon.h"
#include <shlwapi.h>
#include <wincodec.h>
#include <winhttp.h>
#include <wrl/client.h>
#include <algorithm>
#include <mutex>
#include <set>
#include <thread>

using Microsoft::WRL::ComPtr;

namespace
{
constexpr size_t LargestPage = 2 * 1024 * 1024;
constexpr size_t LargestIcon = 1024 * 1024;
constexpr int Patience = 8000;
constexpr int TouchIconSize = 180;
constexpr int PlainIconSize = 32;
constexpr int LargestIconSize = 512;

std::mutex Lock;
std::mutex FetchLock;
std::set<std::wstring> Requested;
std::wstring IconFolder;
HWND OwnerWindow;
UINT OwnerMessage;

struct WebHandle
{
    HINTERNET Value;
    ~WebHandle() { if (Value) WinHttpCloseHandle(Value); }
};

struct WebPlace
{
    std::wstring Host;
    std::wstring Path;
    INTERNET_PORT Port;
    bool Secure;
};

bool ReadPlace(const std::wstring& Address, WebPlace& Place)
{
    URL_COMPONENTS Parts = { sizeof(Parts) };
    Parts.dwHostNameLength = Parts.dwUrlPathLength = Parts.dwExtraInfoLength = static_cast<DWORD>(-1);
    if (!WinHttpCrackUrl(Address.c_str(), 0, 0, &Parts) || !Parts.dwHostNameLength) return false;
    Place.Host.assign(Parts.lpszHostName, Parts.dwHostNameLength);
    Place.Path = std::wstring(Parts.lpszUrlPath, Parts.dwUrlPathLength) + std::wstring(Parts.lpszExtraInfo, Parts.dwExtraInfoLength);
    Place.Path = Place.Path.substr(0, Place.Path.find(L'#'));
    if (Place.Path.empty()) Place.Path = L"/";
    Place.Port = Parts.nPort;
    Place.Secure = Parts.nScheme == INTERNET_SCHEME_HTTPS;
    return true;
}

// Address becomes the place where the site finally answered.
bool Download(HINTERNET Session, std::wstring& Address, size_t Limit, std::string& Body)
{
    WebPlace Place;
    if (!ReadPlace(Address, Place)) return false;
    const WebHandle Connection = { WinHttpConnect(Session, Place.Host.c_str(), Place.Port, 0) };
    const WebHandle Request = { Connection.Value ? WinHttpOpenRequest(Connection.Value, L"GET", Place.Path.c_str(), nullptr, nullptr, nullptr, Place.Secure ? WINHTTP_FLAG_SECURE : 0) : nullptr };
    if (!Request.Value) return false;
    // The request must not tell the site anything about the user.
    DWORD Disabled = WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
    WinHttpSetOption(Request.Value, WINHTTP_OPTION_DISABLE_FEATURE, &Disabled, sizeof(Disabled));
    if (!WinHttpSendRequest(Request.Value, nullptr, 0, nullptr, 0, 0, 0) || !WinHttpReceiveResponse(Request.Value, nullptr)) return false;
    DWORD Status = 0;
    DWORD Size = sizeof(Status);
    WinHttpQueryHeaders(Request.Value, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &Status, &Size, nullptr);
    if (Status != HTTP_STATUS_OK) return false;
    wchar_t Final[2048] = L"";
    Size = sizeof(Final);
    if (WinHttpQueryOption(Request.Value, WINHTTP_OPTION_URL, Final, &Size)) Address = Final;

    Body.clear();
    const ULONGLONG End = GetTickCount64() + Patience;
    char Buffer[16384];
    for (DWORD Read = 0; Body.size() < Limit && GetTickCount64() < End; Body.append(Buffer, Read))
    {
        if (!WinHttpReadData(Request.Value, Buffer, sizeof(Buffer), &Read)) return false;
        if (!Read) return true;
    }
    return Limit == LargestPage;
}

std::string ToLower(std::string Text)
{
    for (char& Letter : Text) if (Letter >= 'A' && Letter <= 'Z') Letter += 'a' - 'A';
    return Text;
}

// Reads one value from a tag. Lower is the same tag in lowercase.
std::string ReadAttribute(const std::string& Tag, const std::string& Lower, const std::string& Name)
{
    for (size_t At = Lower.find(Name); At != std::string::npos; At = Lower.find(Name, At + 1))
    {
        if (!At || !strchr(" \t\r\n\"'", Lower[At - 1])) continue;
        size_t Start = Lower.find_first_not_of(" \t\r\n", At + Name.size());
        if (Start == std::string::npos || Lower[Start] != '=') continue;
        Start = Lower.find_first_not_of(" \t\r\n", Start + 1);
        if (Start == std::string::npos) return "";
        const char Quote = Tag[Start];
        if (Quote == '"' || Quote == '\'') return Tag.substr(Start + 1, Tag.find(Quote, Start + 1) - Start - 1);
        return Tag.substr(Start, Tag.find_first_of(" \t\r\n>", Start) - Start);
    }
    return "";
}

std::wstring ToWide(const std::string& Text)
{
    std::wstring Result(Text.size(), 0);
    Result.resize(static_cast<size_t>(MultiByteToWideChar(CP_UTF8, 0, Text.data(), static_cast<int>(Text.size()), Result.data(), static_cast<int>(Result.size()))));
    return Result;
}

std::wstring GetIconPath(const std::wstring& Address)
{
    WebPlace Place;
    if (IconFolder.empty() || !ReadPlace(Address, Place)) return L"";
    std::wstring Name;
    for (const wchar_t Letter : Place.Host) Name += iswalnum(Letter) || Letter == L'.' || Letter == L'-' ? static_cast<wchar_t>(towlower(Letter)) : L'_';
    return IconFolder + L"\\" + Name + L".icon";
}

bool KeepIcon(const std::string& Data, const std::wstring& Path)
{
    const std::wstring Draft = Path + L".new";
    HANDLE File = CreateFileW(Draft.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (File == INVALID_HANDLE_VALUE) return false;
    DWORD Written = 0;
    const bool Complete = WriteFile(File, Data.data(), static_cast<DWORD>(Data.size()), &Written, nullptr) && Written == Data.size();
    CloseHandle(File);
    // Some sites answer with a web page instead of an icon.
    if (Complete && !LoadPicture(Draft, PlainIconSize).empty() && MoveFileExW(Draft.c_str(), Path.c_str(), MOVEFILE_REPLACE_EXISTING)) return true;
    DeleteFileW(Draft.c_str());
    return false;
}

bool FetchIcon(const std::wstring& Address, const std::wstring& Path)
{
    const WebHandle Session = { WinHttpOpen(L"Mozilla/5.0 (Windows NT 10.0; Win64; x64)", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0) };
    if (!Session.Value) return false;
    WinHttpSetTimeouts(Session.Value, Patience, Patience, Patience, Patience);
    std::wstring Place = Address;
    std::string Page;
    std::string Icon;
    std::vector<std::wstring> Names;
    if (Download(Session.Value, Place, LargestPage, Page))
    {
        if (const std::string Named = FindIconAddress(Page); !Named.empty()) Names.push_back(ToWide(Named));
    }
    Names.push_back(L"/apple-touch-icon.png");
    Names.push_back(L"/favicon.ico");
    for (const std::wstring& Name : Names)
    {
        wchar_t Full[2048];
        DWORD Length = ARRAYSIZE(Full);
        if (FAILED(UrlCombineW(Place.c_str(), Name.c_str(), Full, &Length, 0))) continue;
        std::wstring Source = Full;
        if (Source.rfind(L"http", 0) == 0 && Download(Session.Value, Source, LargestIcon, Icon) && KeepIcon(Icon, Path)) return true;
    }
    return false;
}
}

std::string FindIconAddress(const std::string& Page)
{
    const std::string Lower = ToLower(Page);
    std::string Best;
    int BestSize = 0;
    for (size_t At = Lower.find("<link"); At != std::string::npos; At = Lower.find("<link", At + 1))
    {
        const size_t Length = Lower.find('>', At) - At;
        const std::string Tag = Page.substr(At, Length);
        const std::string LowerTag = Lower.substr(At, Length);
        const std::string Kind = ToLower(ReadAttribute(Tag, LowerTag, "rel"));
        std::string Place = ReadAttribute(Tag, LowerTag, "href");
        // Windows cannot read SVG pictures, and mask icons have no colors.
        if (Kind.find("icon") == std::string::npos || Kind.find("mask") != std::string::npos || Place.empty() || Place.rfind("data:", 0) == 0 || ToLower(Place).find(".svg") != std::string::npos || LowerTag.find("svg+xml") != std::string::npos) continue;
        int Size = atoi(ReadAttribute(Tag, LowerTag, "sizes").c_str());
        if (!Size) Size = Kind.find("apple") != std::string::npos ? TouchIconSize : PlainIconSize;
        if (Size > LargestIconSize || Size <= BestSize) continue;
        for (size_t Sign = Place.find("&amp;"); Sign != std::string::npos; Sign = Place.find("&amp;", Sign + 1)) Place.erase(Sign + 1, 4);
        Best = Place;
        BestSize = Size;
    }
    return Best;
}

std::vector<DWORD> LoadPicture(const std::wstring& Path, int Size)
{
    ComPtr<IWICImagingFactory> Factory;
    ComPtr<IWICBitmapDecoder> Decoder;
    ComPtr<IWICBitmapFrameDecode> Frame;
    UINT Count = 0;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&Factory))) ||
        FAILED(Factory->CreateDecoderFromFilename(Path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &Decoder)) || FAILED(Decoder->GetFrameCount(&Count))) return {};

    // Icon files have several sizes. The smallest one that is large enough looks best.
    UINT Width = 0;
    UINT Height = 0;
    const UINT Wanted = static_cast<UINT>(Size);
    for (UINT Index = 0; Index < Count; Index++)
    {
        ComPtr<IWICBitmapFrameDecode> Other;
        UINT OtherWidth = 0;
        UINT OtherHeight = 0;
        if (FAILED(Decoder->GetFrame(Index, &Other)) || FAILED(Other->GetSize(&OtherWidth, &OtherHeight)) || !OtherWidth || !OtherHeight) continue;
        if (Frame && !(Width < Wanted ? OtherWidth > Width : OtherWidth >= Wanted && OtherWidth < Width)) continue;
        Frame = Other;
        Width = OtherWidth;
        Height = OtherHeight;
    }
    if (!Frame) return {};

    ComPtr<IWICFormatConverter> Converter;
    ComPtr<IWICBitmapScaler> Scaler;
    const UINT Largest = std::max(Width, Height);
    const UINT ShownWidth = std::max(1u, Width * Wanted / Largest);
    const UINT ShownHeight = std::max(1u, Height * Wanted / Largest);
    std::vector<DWORD> Part(static_cast<size_t>(ShownWidth) * ShownHeight);
    if (FAILED(Factory->CreateFormatConverter(&Converter)) || FAILED(Converter->Initialize(Frame.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) ||
        FAILED(Factory->CreateBitmapScaler(&Scaler)) || FAILED(Scaler->Initialize(Converter.Get(), ShownWidth, ShownHeight, WICBitmapInterpolationModeHighQualityCubic)) ||
        FAILED(Scaler->CopyPixels(nullptr, ShownWidth * sizeof(DWORD), static_cast<UINT>(Part.size() * sizeof(DWORD)), reinterpret_cast<BYTE*>(Part.data())))) return {};

    // A picture that is not square goes in the middle.
    std::vector<DWORD> Pixels(static_cast<size_t>(Wanted) * Wanted);
    const size_t Left = (Wanted - ShownWidth) / 2;
    const size_t Top = (Wanted - ShownHeight) / 2;
    for (size_t Row = 0; Row < ShownHeight; Row++) std::copy_n(Part.begin() + static_cast<ptrdiff_t>(Row * ShownWidth), ShownWidth, Pixels.begin() + static_cast<ptrdiff_t>((Top + Row) * Wanted + Left));
    return Pixels;
}

void OpenSiteIcons(const std::wstring& Folder, HWND Owner, UINT Message)
{
    const std::lock_guard Guard(Lock);
    IconFolder = Folder;
    OwnerWindow = Owner;
    OwnerMessage = Message;
    CreateDirectoryW(Folder.c_str(), nullptr);
}

std::vector<DWORD> LoadSiteIcon(const std::wstring& Address, int Size)
{
    std::wstring Path;
    {
        const std::lock_guard Guard(Lock);
        Path = GetIconPath(Address);
        if (Path.empty()) return {};
        if (GetFileAttributesW(Path.c_str()) == INVALID_FILE_ATTRIBUTES)
        {
            // One attempt for each start of the app is enough.
            if (!Requested.insert(Path).second) return {};
            std::thread([Address, Path, Owner = OwnerWindow, Message = OwnerMessage]
            {
                const std::lock_guard Single(FetchLock);
                if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return;
                if (FetchIcon(Address, Path)) PostMessageW(Owner, Message, 0, 0);
                CoUninitialize();
            }).detach();
            return {};
        }
    }
    std::vector<DWORD> Pixels = LoadPicture(Path, Size);
    RoundCorners(Pixels, Size);
    return Pixels;
}
