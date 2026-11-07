#pragma once

#include <lib/winapp.h>

namespace win32 {

unsigned gameRenderScale(WinApplication* app);
void loadRenderQuality(WinApplication* app);
void buildRenderQualityMenu(WinApplication* app);
x86::reg32 renderQualityMenuText(WinApplication* app, x86::reg32 textId);

}
