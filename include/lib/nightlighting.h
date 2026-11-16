#pragma once
#include <lib/winapp.h>

namespace win32 {
// Called after the HRZ file's ambient percentages have been read, before
// the game bakes them into track vertex colours.
void applyNightVisibility(WinApplication* app, float visibility);
void applyNightVisibility(WinApplication* app);
}
