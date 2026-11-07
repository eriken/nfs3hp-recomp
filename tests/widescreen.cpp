#include <lib/widescreen.h>
#include <lib/renderquality.h>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iostream>

// This fixture contains blank guest memory, never game data or translated code.
class TestApplication : public win32::WinApplication {
public:
    TestApplication() : WinApplication("synthetic", 0x400000, {{nullptr, 0x500000, 0x300000}}) {}
};

static void check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

int main() {
    TestApplication app;
    x86::CPU cpu{};
    constexpr unsigned descriptor = 0x700000;
    const std::array<unsigned, 8> original{{0, 0, 640, 480, 0, 0, 640, 480}};
    auto read = [&](unsigned index) { return unsigned(app.getMemory<x86::reg32>(descriptor+index*4)); };
    for (unsigned i=0; i<8; ++i) app.getMemory<x86::reg32>(descriptor+i*4)=original[i];
    app.getMemory<x86::reg32>(0x7cda68)=640;
    cpu.eax=descriptor;

    win32::configureRaceWidescreen(0);
    { win32::RaceViewportHook hook(&app,cpu); check(read(2)==640,"4:3 viewport changed"); }
    check(!win32::isWidescreenRaceFrame(),"4:3 frame marked wide");

    for (unsigned margin : {1u, 51u, 107u, 240u}) {
        win32::configureRaceWidescreen(margin);
        { win32::RaceViewportHook hook(&app,cpu);
          check(read(2)==640+2*margin && read(6)==640+2*margin,"Projection and clipping disagree");
          check(unsigned(app.getMemory<x86::reg32>(0x7cda68))==640+2*margin,"CPU clip limit stayed 4:3");
          app.getMemory<float>(0x56009c)=320.f*(640+2*margin)/640.f;
          app.getMemory<float>(0x5600a0)=-320.f*(640+2*margin)/640.f;
        }
        for (unsigned i=0; i<8; ++i) check(read(i)==original[i],"Guest viewport leaked into next camera");
        check(unsigned(app.getMemory<x86::reg32>(0x7cda68))==640,"Guest screen width not restored");
        check(std::abs(float(app.getMemory<float>(0x56009c))-320.f)<.001f,"Horizontal focal scale changed");
        check(std::abs(float(app.getMemory<float>(0x5600a0))+320.f)<.001f,"Vertical focal scale changed");
        check(win32::widescreenDrawX(320,320,36,72)==320+margin,"Mirror moved off center");
        check(win32::widescreenDrawX(8,30,20,25)==8+margin,"Pause title picked up HUD padding");
        check(win32::widescreenDrawX(0,60,460,480)==margin,"Pause button picked up HUD anchoring");
        {
        win32::RaceHudDrawHook hud;
        const float left=win32::widescreenDrawX(8,30,20,25);
        const float right=win32::widescreenDrawX(632,610,20,25);
        check(std::abs(left-(640+2*margin-right))<.001f,"Telemetry padding is asymmetric");
        const float list=win32::widescreenDrawX(0,60,400,450);
        const float map=win32::widescreenDrawX(640,600,400,420);
        check(std::abs(list-(640+2*margin-map))<.001f,"Bottom HUD padding is asymmetric");
        check(win32::widescreenDrawX(320,320,240,300)==320+margin,"Countdown moved off center");
        }
        check(!win32::isWidescreenHudDraw(),"HUD layer leaked into pause menu");
        check(!win32::isWidescreenCockpitDraw(),"Cockpit layer leaked");
        { win32::CockpitDrawHook cockpit;
          check(win32::isWidescreenCockpitDraw(),"Cockpit layer not active");
          { win32::CockpitDrawHook nested; }
          check(win32::isWidescreenCockpitDraw(),"Nested cockpit hook lost layer");
        }
        check(!win32::isWidescreenCockpitDraw(),"Cockpit layer not restored");
        win32::endWidescreenRaceFrame();
        check(!win32::isWidescreenRaceFrame(),"Race state leaked into menu");
        check(win32::widescreenDrawX(0,0,0,0)==margin,"Menu is not centered at 4:3");
    }

    constexpr unsigned savedWidth = 0x6fbc18;
    constexpr unsigned selectedPreset = 0x6fbc14;
    for (const auto& preset : std::array<std::array<unsigned, 3>, 4>{{
        {512, 1, 640}, {640, 1, 640}, {800, 2, 800}, {1024, 3, 1024}
    }}) {
        app.getMemory<x86::reg32>(savedWidth) = preset[0];
        win32::loadRenderQuality(&app);
        check(win32::gameRenderScale(&app) == preset[1], "Saved width picked the wrong render quality");
        check(app.getMemory<x86::reg32>(selectedPreset) == preset[1] - 1, "Menu did not restore the preset");
        check(app.getMemory<x86::reg32>(savedWidth) == preset[2], "Legacy width was not normalized");
    }

    constexpr unsigned mode = 0x661220;
    constexpr unsigned modeSize = 0x114;
    app.getMemory<x86::reg32>(0x559218) = 2;
    app.getMemory<x86::reg32>(mode + 4) = 800;
    app.getMemory<x86::reg32>(mode + modeSize) = 7;
    app.getMemory<x86::reg32>(mode + modeSize + 4) = 640;
    app.getMemory<x86::reg32>(mode + modeSize + 8) = 480;
    win32::buildRenderQualityMenu(&app);
    check(app.getMemory<x86::reg32>(0x559218) == 3, "Quality menu should expose three presets");
    const std::array<const char*, 3> labels{{"Original", "Enhanced 2x", "Enhanced 3x"}};
    for (unsigned index = 0; index < labels.size(); ++index) {
        const unsigned entry = mode + index * modeSize;
        check(app.getMemory<x86::reg32>(entry) == 7, "Preset changed the 640x480 game mode");
        check(std::strcmp(&app.getMemory<char>(entry + 0x14), labels[index]) == 0, "Incorrect preset label");
    }
    check(app.getMemory<x86::reg16>(0x5591ec + 6) == 0, "Quality menu exposed an extra choice");
    std::cout << "Widescreen viewport and layout regressions passed.\n";
}
