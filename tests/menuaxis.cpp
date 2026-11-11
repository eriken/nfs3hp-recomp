#include <lib/menuaxis.h>
#include <cstdlib>
#include <iostream>

static void expect(int actual, int expected, const char* message)
{
    if (actual != expected)
    {
        std::cerr << message << ": expected " << expected << ", got " << actual << '\n';
        std::exit(1);
    }
}

int main()
{
    win32::MenuAxis axis;
    expect(axis.update(0, 0), 0, "Neutral");
    expect(axis.update(16383, 1), 0, "Below activation");
    expect(axis.update(16384, 2), 32767, "Exact activation threshold");
    expect(axis.update(12000, 3), 32767, "Hold through threshold jitter");
    expect(axis.update(8192, 4), 0, "Release at inner threshold");
    expect(axis.update(-25000, 20), 0, "Suppress opposite rebound");
    expect(axis.update(0, 40), 0, "Rebound returns to center");
    expect(axis.update(20000, 45), 32767, "Quick repeated push in same direction");
    expect(axis.update(-25000, 50), 0, "Release before direct reversal");
    expect(axis.update(-25000, 129), 0, "Reversal guard remains active");
    expect(axis.update(-25000, 130), -32767, "Held deliberate reversal registers");
    expect(axis.update(-10000, 131), -32767, "Negative hysteresis");
    expect(axis.update(-8192, 132), 0, "Negative release");
    expect(axis.update(25000, 140), 0, "Suppress positive rebound");
    expect(axis.update(0, 160), 0, "Positive rebound returns to center");
    expect(axis.update(25000, 212), 32767, "Later opposite push registers");

    win32::MenuAxis up;
    expect(up.update(-16384, 0), -32767, "Initial Up has no delay");
    expect(up.update(0, 1), 0, "Up releases");
    expect(up.update(-20000, 2), -32767, "Quick repeated Up");
}
