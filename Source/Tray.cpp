#include "Tray.h"
#include "Sound.h"
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Networking.Connectivity.h>
#include <algorithm>

namespace
{
constexpr ULONGLONG NetworkInterval = 4000;

NetworkState ReadNetworkState()
{
    using namespace winrt::Windows::Networking::Connectivity;
    NetworkState State;
    try
    {
        const auto Profile = NetworkInformation::GetInternetConnectionProfile();
        if (!Profile) return State;
        State.Online = Profile.GetNetworkConnectivityLevel() != NetworkConnectivityLevel::None;
        State.Wireless = Profile.IsWlanConnectionProfile();
        if (State.Wireless) if (const auto Bars = Profile.GetSignalBars()) State.Bars = Bars.Value();
    }
    catch (const winrt::hresult_error&)
    {
    }
    return State;
}
}

const wchar_t* GetNetworkGlyph(const NetworkState& State)
{
    if (!State.Online) return L"\uF384";
    if (!State.Wireless) return L"\uE839";
    return State.Bars <= 1 ? L"\uE872" : State.Bars == 2 ? L"\uE873" : State.Bars == 3 ? L"\uE874" : L"\uE701";
}

std::wstring GetBatteryGlyph(int Percent, bool Charging)
{
    const int Step = std::clamp((Percent + 5) / 10, 0, 10);
    if (Step == 10) return Charging ? L"\uEA93" : L"\uE83F";
    return std::wstring(1, static_cast<wchar_t>((Charging ? 0xE85A : 0xE850) + Step));
}

std::wstring TrayReader::Read()
{
    const ULONGLONG Now = GetTickCount64();
    if (!NetworkTime || Now - NetworkTime > NetworkInterval)
    {
        Network = ReadNetworkState();
        NetworkTime = Now;
    }
    std::wstring Glyphs = GetNetworkGlyph(Network);

    Microsoft::WRL::ComPtr<IMMDevice> Device;
    Microsoft::WRL::ComPtr<IAudioEndpointVolume> Volume;
    float Level = 0;
    BOOL Muted = TRUE;
    if (!Devices) CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&Devices));
    const bool Found = Devices && SUCCEEDED(Devices->GetDefaultAudioEndpoint(eRender, eConsole, &Device)) &&
        SUCCEEDED(Device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(Volume.GetAddressOf()))) &&
        SUCCEEDED(Volume->GetMasterVolumeLevelScalar(&Level)) && SUCCEEDED(Volume->GetMute(&Muted));
    Glyphs += GetVolumeGlyph(static_cast<int>(Level * 100 + 0.5f), !Found || Muted);

    SYSTEM_POWER_STATUS Power;
    if (GetSystemPowerStatus(&Power) && !(Power.BatteryFlag & 128) && Power.BatteryLifePercent <= 100) Glyphs += GetBatteryGlyph(Power.BatteryLifePercent, Power.ACLineStatus == 1);
    return Glyphs;
}
