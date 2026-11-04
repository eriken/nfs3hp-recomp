#pragma once
#include <lib/winapp.h>

namespace win32 {
// Handles only the supported SE revision's Exit to System confirmation.
bool handleSystemExitDialog(WinApplication* app, x86::CPU& cpu);
}
