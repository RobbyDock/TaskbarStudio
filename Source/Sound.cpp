#include "Sound.h"
#include <windows.h>
#include <endpointvolume.h>
#include <mmdeviceapi.h>
#include <propsys.h>
#include <functiondiscoverykeys_devpkey.h>
#include <propvarutil.h>
#include <wrl/client.h>
#include <algorithm>

using Microsoft::WRL::ComPtr;

namespace
{
constexpr int VolumeStep = 2;

ComPtr<IMMDeviceEnumerator> OpenDevices()
{
    ComPtr<IMMDeviceEnumerator> Devices;
    CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&Devices));
    return Devices;
}

std::wstring ReadName(IMMDevice* Device)
{
    ComPtr<IPropertyStore> Store;
    PROPVARIANT Value;
    PropVariantInit(&Value);
    std::wstring Name;
    if (SUCCEEDED(Device->OpenPropertyStore(STGM_READ, &Store)) && SUCCEEDED(Store->GetValue(PKEY_Device_FriendlyName, &Value)) && Value.vt == VT_LPWSTR) Name = Value.pwszVal;
    PropVariantClear(&Value);
    return Name.empty() ? L"Speakers" : Name;
}

ComPtr<IMMDevice> FindDevice(const std::wstring& Id)
{
    const auto Devices = OpenDevices();
    ComPtr<IMMDevice> Device;
    DWORD State = 0;
    if (!Devices) return nullptr;
    if (!Id.empty() && SUCCEEDED(Devices->GetDevice(Id.c_str(), &Device)) && SUCCEEDED(Device->GetState(&State)) && State == DEVICE_STATE_ACTIVE) return Device;
    Device.Reset();
    Devices->GetDefaultAudioEndpoint(eRender, eConsole, &Device);
    return Device;
}
}

std::vector<SoundDevice> ReadSoundDevices()
{
    std::vector<SoundDevice> Result;
    const auto Devices = OpenDevices();
    ComPtr<IMMDeviceCollection> List;
    UINT Count = 0;
    if (!Devices || FAILED(Devices->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &List)) || FAILED(List->GetCount(&Count))) return Result;
    for (UINT Index = 0; Index < Count; Index++)
    {
        ComPtr<IMMDevice> Device;
        PWSTR Id = nullptr;
        if (FAILED(List->Item(Index, &Device)) || FAILED(Device->GetId(&Id))) continue;
        Result.push_back({ Id, ReadName(Device.Get()) });
        CoTaskMemFree(Id);
    }
    return Result;
}

int GetNextVolume(int Percent, int Steps) { return std::clamp(Percent + Steps * VolumeStep, 0, 100); }

const wchar_t* GetVolumeGlyph(int Percent, bool Muted)
{
    return Muted ? L"\uE74F" : Percent == 0 ? L"\uE992" : Percent < 34 ? L"\uE993" : Percent < 67 ? L"\uE994" : L"\uE995";
}

bool ChangeDeviceVolume(const std::wstring& DeviceId, int Steps, SoundLevel& Level)
{
    const auto Device = FindDevice(DeviceId);
    ComPtr<IAudioEndpointVolume> Volume;
    float Current = 0;
    BOOL Muted = FALSE;
    if (!Device || FAILED(Device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(Volume.GetAddressOf()))) || FAILED(Volume->GetMasterVolumeLevelScalar(&Current))) return false;
    Level.Percent = GetNextVolume(static_cast<int>(Current * 100 + 0.5f), Steps);
    if (FAILED(Volume->SetMasterVolumeLevelScalar(Level.Percent / 100.0f, nullptr))) return false;
    // Turning the volume up also ends a mute, like the volume keys.
    if (Steps > 0) Volume->SetMute(FALSE, nullptr);
    Level.Muted = SUCCEEDED(Volume->GetMute(&Muted)) && Muted;
    Level.Name = ReadName(Device.Get());
    return true;
}
