#pragma once
#include <windows.h>
#include <endpointvolume.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>
#include <string>
#include <vector>

// How the PC is connected. Bars goes from 0 to 5 and counts only for Wi-Fi.
struct NetworkState
{
    bool Online = false;
    bool Wireless = false;
    int Bars = 0;
};

// The signs that Windows shows beside the clock.
const wchar_t* GetNetworkGlyph(const NetworkState& State);
std::wstring GetBatteryGlyph(int Percent, bool Charging);

// Reads what the tray shows. One thread uses it and must release it before COM ends there.
class TrayReader
{
public:
    // Gets the signs for the network, the sound and the battery, in this order.
    std::wstring Read();

private:
    Microsoft::WRL::ComPtr<IMMDeviceEnumerator> Devices;
    NetworkState Network;
    ULONGLONG NetworkTime = 0;
};
