#include <lib/renderquality.h>
#include <array>
#include <cstring>

namespace win32 {

namespace {
// The original Graphics menu saves a mode's width. Keep its 640, 800 and
// 1024 values as preset IDs so existing config files can still be loaded.
constexpr x86::reg32 savedWidth = 0x6fbc18;
constexpr x86::reg32 selection = 0x6fbc14;
constexpr x86::reg32 modeCount = 0x559218;
constexpr x86::reg32 textList = 0x5591ec;
constexpr x86::reg32 firstMode = 0x661220;
constexpr unsigned modeSize = 0x114;
constexpr unsigned modeLabel = 0x14;
constexpr unsigned maxModes = 20;

struct Preset {
    unsigned savedWidth;
    const char* label;
};
constexpr std::array<Preset, 3> presets{{
    {640, "Original"}, {800, "Enhanced 2x"}, {1024, "Enhanced 3x"},
}};
}

unsigned gameRenderScale(WinApplication* app)
{
    const x86::reg32 width = app->getMemory<x86::reg32>(savedWidth);
    for (unsigned i = 0; i < presets.size(); ++i)
        if (width == presets[i].savedWidth) return i + 1;
    return 1;
}

void loadRenderQuality(WinApplication* app)
{
    const unsigned index = gameRenderScale(app) - 1;
    app->getMemory<x86::reg32>(selection) = index;
    app->getMemory<x86::reg32>(savedWidth) = presets[index].savedWidth;
}

void buildRenderQualityMenu(WinApplication* app)
{
    const x86::reg32 count = app->getMemory<x86::reg32>(modeCount);
    for (unsigned i = 0; i < count && i < maxModes; ++i) {
        const auto address = firstMode + i * modeSize;
        if (app->getMemory<x86::reg32>(address + 4) != 640 ||
            app->getMemory<x86::reg32>(address + 8) != 480) continue;
        std::array<char, modeSize> base;
        std::memcpy(base.data(), &app->getMemory<const void>(address), base.size());
        for (unsigned index = 0; index < presets.size(); ++index) {
            const auto entry = firstMode + index * modeSize;
            // Every preset returns the same 640×480 driver mode ID.
            std::memcpy(&app->getMemory<void>(entry), base.data(), base.size());
            app->getMemory<x86::reg32>(entry + 4) = presets[index].savedWidth;
            std::strcpy(&app->getMemory<char>(entry + modeLabel), presets[index].label);
            app->getMemory<x86::reg16>(textList + 2 * index) = 0x7a8 + index;
        }
        app->getMemory<x86::reg16>(textList + 2 * presets.size()) = 0;
        app->getMemory<x86::reg32>(modeCount) = presets.size();
        return;
    }
}

x86::reg32 renderQualityMenuText(WinApplication* app, x86::reg32 textId)
{
    if (textId != 0x5de && textId != 0x5df) return 0;
    // The mode table holds twenty entries. The last entry is unused by
    // the supported 3dfx driver and holds these guest-visible labels.
    const auto address = firstMode + (maxModes - 1) * modeSize + 32 * (textId - 0x5de);
    std::strcpy(&app->getMemory<char>(address), textId == 0x5de ? "Render Quality" : "Render quality...");
    return address;
}

}
