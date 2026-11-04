#pragma once
#include <lib/winapp.h>
#include <array>
namespace win32 {
void configureRaceWidescreen(unsigned margin);
unsigned raceWidescreenMargin();
bool isWidescreenRaceFrame();
void endWidescreenRaceFrame();
float widescreenDrawX(float x,float centerX,float centerY,float maxY);
bool isWidescreenCockpitDraw();
bool isWidescreenHudDraw();
class RaceHudDrawHook {
public:
 RaceHudDrawHook();
 ~RaceHudDrawHook();
private:
 bool m_previous;
};
class CockpitDrawHook {
public:
 CockpitDrawHook();
 ~CockpitDrawHook();
private:
 bool m_previous;
};
void correctRaceFocalScale(WinApplication* app);
class RaceViewportHook {
public:
 RaceViewportHook(WinApplication* app,x86::CPU& cpu);
 ~RaceViewportHook();
private:
 WinApplication* m_app;
 unsigned m_address, m_screenWidth=0;
 std::array<unsigned,8> m_original{};
 bool m_changed=false,m_primary=false;
};
}
