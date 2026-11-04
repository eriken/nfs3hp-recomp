#include <lib/widescreen.h>
#include <atomic>
#include <cmath>
namespace win32 {
static std::atomic<unsigned> s_margin{0};
static std::atomic<bool> s_raceFrame{false};
static unsigned s_drawView=99,s_drawCommand=99;
float widescreenDrawX(float x,float centerX,float centerY,float maxY) {
    const float margin=float(s_margin.load());
    if (!s_raceFrame.load()) return x+margin;
    if (s_drawView==0) return x+(s_drawCommand==27 ? margin : 0.f);
    if (s_drawView==1 || s_drawView==3) return x+2*margin;
    if (s_drawView==2) {
        // The status backgrounds are flat polygons/lines. Extend their spans
        // continuously; keep textured artwork and glyphs at their original size.
        if ((s_drawCommand==29 || s_drawCommand==18) && maxY<=75.f) {
            float shift=0;
            if (x>135.f && x<205.f) shift=margin*(x-135.f)/70.f;
            else if (x>=205.f && x<=329.f) shift=margin;
            else if (x>329.f && x<361.f) shift=margin+margin*(x-329.f)/32.f;
            else if (x>=361.f) shift=2*margin;
            return x+shift;
        }
        if (centerY<75.f) return x+(centerX<180.f ? 0.f : (centerX<361.f ? margin : 2*margin));
        if (centerX>450.f) return x+2*margin;
        if (centerY>400.f && centerX<200.f) return x;
    }
    return x+margin;
}
void selectRaceDrawCommand(WinApplication* app,unsigned command) {
    if (s_margin.load()) s_drawCommand=app->getMemory<x86::reg32>(command+4);
}
RaceDrawListHook::RaceDrawListHook(WinApplication* app,x86::CPU& cpu) : m_previousView(s_drawView) {
    if (!s_margin.load()) return;
    s_drawView=app->getMemory<x86::reg32>(cpu.eax);
}
RaceDrawListHook::~RaceDrawListHook() { s_drawView=m_previousView; }

void configureRaceWidescreen(unsigned margin) { s_margin=margin; s_raceFrame=false; }
unsigned raceWidescreenMargin() { return s_margin.load(); }
bool isWidescreenRaceFrame() { return s_raceFrame.load(); }
void endWidescreenRaceFrame() { s_raceFrame=false; }
RaceProjectionHook::RaceProjectionHook(WinApplication* app,x86::CPU& cpu) : m_app(app),m_primary(false) {
    if (!s_margin.load()) return;
    const float left=app->getMemory<float>(cpu.esp+4);
    const float top=app->getMemory<float>(cpu.esp+8);
    const float width=app->getMemory<float>(cpu.esp+20);
    const float height=app->getMemory<float>(cpu.esp+24);
    m_primary=left==0.f && top==0.f && width==640.f && height==480.f;
    if (m_primary) app->getMemory<float>(cpu.esp+20)=width+2*s_margin.load();
}
RaceProjectionHook::~RaceProjectionHook() {
    if (!m_primary) return;
    const int margin=int(s_margin.load());
    if (!margin) return;
    // The engine compares nonnegative float bit patterns as integers when
    // clipping. Keep the viewport origin at zero and move its center instead
    // of exposing negative X coordinates to those original routines.
    const float width=640.f+2*margin;
    for (unsigned address : {0x4efbc0u,0x4efbd8u}) m_app->getMemory<float>(address)=0.f;
    for (unsigned address : {0x4efbccu,0x4efbe8u}) m_app->getMemory<float>(address)=width;
    // Original projection derived its horizontal focal length from the wider
    // viewport. Restore the old focal scale while retaining the new center.
    m_app->getMemory<float>(0x4d30b0)=float(m_app->getMemory<float>(0x4d30b0))*640.f/width;
    const int half=320+margin;
    const int focal=int(m_app->getMemory<x86::reg32>(0x4d8a40));
    m_app->getMemory<x86::reg32>(0x4d8a28)=half;
    m_app->getMemory<x86::reg32>(0x4d8a30)=0;
    m_app->getMemory<x86::reg32>(0x4d8a38)=half;
    if (focal>0) m_app->getMemory<x86::reg32>(0x4d8a4c)=unsigned(std::atan2(double(half),double(focal))*1024.0/(2*3.141592653589793));
    s_raceFrame=true;
}
}
