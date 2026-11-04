#include <lib/widescreen.h>
#include <atomic>
#include <algorithm>
namespace win32 {
static std::atomic<unsigned> s_margin{0};
static std::atomic<bool> s_raceFrame{false};
static bool s_primaryView=false;
static thread_local bool s_cockpitDraw=false;
static thread_local bool s_hudDraw=false;
bool isWidescreenHudDraw() { return s_hudDraw && s_raceFrame.load(); }
RaceHudDrawHook::RaceHudDrawHook():m_previous(s_hudDraw) { s_hudDraw=true; }
RaceHudDrawHook::~RaceHudDrawHook() { s_hudDraw=m_previous; }
bool isWidescreenCockpitDraw() { return s_cockpitDraw && s_raceFrame.load(); }
CockpitDrawHook::CockpitDrawHook():m_previous(s_cockpitDraw) { s_cockpitDraw=true; }
CockpitDrawHook::~CockpitDrawHook() { s_cockpitDraw=m_previous; }
void configureRaceWidescreen(unsigned m) { s_margin=m;s_raceFrame=false;s_primaryView=false; }
unsigned raceWidescreenMargin() { return s_margin.load(); }
bool isWidescreenRaceFrame() { return s_raceFrame.load(); }
void endWidescreenRaceFrame() { s_raceFrame=false; }
float widescreenDrawX(float x,float centerX,float centerY,float maxY) {
 const float margin=float(s_margin.load());
 if(isWidescreenHudDraw() && maxY<=50.f) {
  if(centerX<219.f) return x+margin*.5f;
  if(centerX>419.f) return x+margin*1.5f;
 }
 if(isWidescreenHudDraw() && centerY>=280.f) {
  const float padding=std::min(4.f,margin);
  if(centerX<=134.f) return x+padding;
  if(centerX>=542.f) return x+2*margin-padding;
 }
 return x+margin;
}
RaceViewportHook::RaceViewportHook(WinApplication* app,x86::CPU& cpu):m_app(app),m_address(cpu.eax) {
 const unsigned margin=s_margin.load();
 if(!margin) return;
 for(unsigned i=0;i<8;++i) m_original[i]=app->getMemory<x86::reg32>(m_address+4*i);
 m_primary=m_original[0]==0 && m_original[2]==640 && m_original[3]>=300;
 s_primaryView=m_primary;
 if(m_primary) {
  app->getMemory<x86::reg32>(m_address+8)=m_original[2]+2*margin;
  if(m_original[6]==640) app->getMemory<x86::reg32>(m_address+24)=m_original[6]+2*margin;
  s_raceFrame=true;
 } else if(s_raceFrame.load()) {
  const unsigned offset=m_original[0]>=500 ? 2*margin-std::min(4u,margin) : margin;
  app->getMemory<x86::reg32>(m_address)=m_original[0]+offset;
  app->getMemory<x86::reg32>(m_address+16)=m_original[4]+offset;
 } else return;
 m_screenWidth=app->getMemory<x86::reg32>(0x7cda68);
 app->getMemory<x86::reg32>(0x7cda68)=m_screenWidth+2*margin;
 m_changed=true;
}
RaceViewportHook::~RaceViewportHook() {
 if(!m_changed) return;
 m_app->getMemory<x86::reg32>(0x7cda68)=m_screenWidth;
 if(m_primary) {
  const float ratio=640.f/(640.f+2*s_margin.load());
  // Preserve camera scale while widening the projection center and frustum.
  for(unsigned a:{0x56009cu,0x5600a0u})
   m_app->getMemory<float>(a)=float(m_app->getMemory<float>(a))*ratio;
 }
 for(unsigned i=0;i<8;++i) m_app->getMemory<x86::reg32>(m_address+4*i)=m_original[i];
}
void correctRaceFocalScale(WinApplication* app) {
 if(!s_primaryView || !s_margin.load()) return;
 app->getMemory<float>(0x56009c)=float(app->getMemory<float>(0x56009c))*640.f/(640.f+2*s_margin.load());
}
}
