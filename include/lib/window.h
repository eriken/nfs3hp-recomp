#ifndef LIB_WINDOW_H_
#define LIB_WINDOW_H_

#include <lib/winapp.h>
#include <winapi/types.h>
#include <SDL3/SDL.h>

namespace win32
{

extern Uint32 g_userEvent;
extern Uint32 g_userEvent1;
extern Uint32 g_userEvent2;
extern Uint32 g_wmCharEvent;

class WindowClass : public GenericResource
{
    friend class Window;
public:
    WindowClass(x86::reg32 windowProc);
    ~WindowClass();

private:
    x86::reg32 m_wndProc;
};

class Window : public GenericResource
{
    friend class Renderer;
public:
    static void reuseForGameWindows(Window* window);
    static Window* getGameWindow();
    Window(const char* title, int x, int y, int w, int h);
    ~Window();

    static x86::reg32 getMessage(const x86::CPU& cpu, MSG* result, Window* window, x86::reg32 filterMin, x86::reg32 msgMax);
    static x86::reg32 postMessage(x86::reg32 hWnd, x86::reg32 message, x86::reg32 wParam, x86::reg32 lParam);
    static x86::reg32 getMessageHandler();

private:
    unsigned setRaceDisplay(bool widescreen, unsigned renderScale);
    void resizeForRaceDisplay();

    SDL_Window*     m_window;
    bool m_widescreen = false;
    unsigned m_raceAspectWidth = 640;
    unsigned m_windowedAspectWidth = 640;
    unsigned m_renderScale = 1;
    unsigned m_windowedRenderScale = 1;
};

}

#endif
