#pragma once
#include <lib/winapp.h>
namespace win32 {
void configureRaceWidescreen(unsigned margin);
unsigned raceWidescreenMargin();
bool isWidescreenRaceFrame();
void endWidescreenRaceFrame();
float widescreenDrawX(float x, float centerX, float centerY, float maxY);
void selectRaceDrawCommand(WinApplication* app, unsigned command);
class RaceDrawListHook {
public:
    RaceDrawListHook(WinApplication* app, x86::CPU& cpu);
    ~RaceDrawListHook();
private:
    unsigned m_previousView;
};
// The supported executable establishes projection/clipping in sub_431e20.
// Apply horizontal expansion after it returns, preserving both focal scales.
class RaceProjectionHook {
public:
    RaceProjectionHook(WinApplication* app, x86::CPU& cpu);
    ~RaceProjectionHook();
private:
    WinApplication* m_app;
    bool m_primary;
};
}
