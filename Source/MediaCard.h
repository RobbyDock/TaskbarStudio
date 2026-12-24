#pragma once
#include "FolderWindow.h"

// Opens the card of what plays now beside its button on the taskbar, or closes it when it is already open.
void ToggleMediaCard(HINSTANCE Instance, const FolderPlace& Place);

// Shows a change of what plays.
void RefreshMediaCard();

// Handles keyboard input for the card. Returns true when the message was used.
bool TranslateMediaMessage(MSG& Message);
