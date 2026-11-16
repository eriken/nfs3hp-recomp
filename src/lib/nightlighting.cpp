#include <lib/nightlighting.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace win32 {
namespace {
constexpr unsigned nightOption = 0x6fd4c8;
constexpr unsigned ambient = 0x55d148;

float configuredVisibility()
{
    const char* value = std::getenv("NFS3HP_NIGHT_VISIBILITY");
    if (!value) return 0.f;
    char* end = nullptr;
    const float parsed = std::strtof(value, &end);
    return end != value && *end == '\0' && std::isfinite(parsed)
        ? std::clamp(parsed, 0.f, 100.f) : 0.f;
}
}

void applyNightVisibility(WinApplication* app, float visibility)
{
    if (!app->getMemory<x86::reg32>(nightOption)) return;
    // Retain the HRZ's colour balance and differences between tracks. Even
    // at maximum visibility, ambient stays well below daylight intensity.
    const float lift = std::isfinite(visibility) ? std::clamp(visibility, 0.f, 100.f) * .0035f : 0.f;
    for (unsigned i = 0; i < 3; ++i) {
        const unsigned value = app->getMemory<x86::reg32>(ambient + 4 * i);
        const float original = float(std::min(value, 100u));
        app->getMemory<x86::reg32>(ambient + 4 * i) = unsigned(std::lround(original + (100.f - original) * lift));
    }
}

void applyNightVisibility(WinApplication* app)
{
    static const float visibility = configuredVisibility();
    applyNightVisibility(app, visibility);
}

}
