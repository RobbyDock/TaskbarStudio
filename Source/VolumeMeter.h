#pragma once
#include "FolderWindow.h"
#include "Sound.h"

// Shows the volume of a device beside a taskbar for a moment. It takes no focus.
void ShowVolumeMeter(HINSTANCE Instance, const FolderPlace& Place, const SoundLevel& Level);
