#ifndef LIB_RENDERER_H_
#define LIB_RENDERER_H_

#include <lib/winapp.h>
#include <winapi/types.h>
#include <lib/memmap.h>

struct SDL_Renderer;
struct SDL_Texture;

namespace win32
{

class Window;
class GlideRenderer;

class Renderer: public GenericResource
{
    friend class GlideRenderer;
    friend struct RendererTestAccess;
public:
    Renderer(WinApplication* application, Window* window);
    ~Renderer();

    x86::reg32 lock(x86::reg32 index);
    void unlock(x86::reg32 index);

    void swap();
    void setVideoMode(x86::reg32 w, x86::reg32 h, x86::reg32 bpp, bool widescreen = false, unsigned renderScale = 1);
    void updatePalette(x86::reg32 colorCount, const x86::reg32* colors);
    x86::reg32 getVideoMemorySize() const { return m_videoMemory->getBlockSize(); }

    unsigned getRenderScale() const { return m_renderScale; }
    x86::reg32 getWidth() const     { return m_width; }
    x86::reg32 getHeight() const    { return m_height; }

private: // friend class GlideRenderer
    void present();
    void setCurrent();
    void clearCurrent();
    bool configureRaceDisplay(bool widescreen, unsigned renderScale);

private:
    void update();
    void uploadBuffer(x86::reg32 address);
    x86::reg32 getFrontBuffer() const;
    x86::reg32 getBackBuffer() const;

private:
    WinApplication* m_application;
    Window*         m_window;
    void*           m_renderer;
    unsigned int    m_texture;
    MemMap*         m_videoMemory;
    x86::reg32      m_currentBuffer;
    x86::reg32      m_pendingLfbBuffer;
    x86::reg32      m_width;
    x86::reg32      m_height;
    x86::reg32      m_depth;
    x86::reg32      m_colorPalette[256];
    unsigned       m_renderScale = 1;
    unsigned       m_canvasWidth = 0;
    std::vector<x86::reg32> m_scaledPixels;
};

}

#endif
