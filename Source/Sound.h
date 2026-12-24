#pragma once
#include <string>
#include <vector>

struct SoundDevice
{
    std::wstring Id;
    std::wstring Name;
};

struct SoundLevel
{
    std::wstring Name;
    int Percent = 0;
    bool Muted = false;
};

// Lists the speakers and headphones that are connected.
std::vector<SoundDevice> ReadSoundDevices();

// Gets the next volume in percent. One step is as large as a press of a volume key.
int GetNextVolume(int Percent, int Steps);

// Gets the speaker sign that Windows shows for a volume.
const wchar_t* GetVolumeGlyph(int Percent, bool Muted);

// Changes the volume of a device, or of the default one when the ID is empty or not connected. Returns false without any device.
bool ChangeDeviceVolume(const std::wstring& DeviceId, int Steps, SoundLevel& Level);
