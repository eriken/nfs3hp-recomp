#include <lib/renderer.h>
#include <lib/widescreen.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <lib/mainthread.h>
#include <lib/window.h>
#include <lib/gamepad.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>
#ifndef __APPLE__
#include <GL/gl.h>
#endif

namespace win32
{

void GLAPIENTRY errorCallback(GLenum /*source*/, GLenum type, GLuint /*id*/, GLenum severity, GLsizei /*length*/, const GLchar* message, const void* /*userParam*/)
{
    if (severity != GL_DEBUG_SEVERITY_NOTIFICATION)
    SDL_LogError(SDL_LOG_CATEGORY_RENDER, "OpenGL: %s type = 0x%x, severity = 0x%x, \"%s\"\n",
            (type == GL_DEBUG_TYPE_ERROR ? "** GL ERROR **" : ""),
            type, severity, message);
}
PFNGLDEBUGMESSAGECALLBACKPROC glDebugMessageCallback;

namespace {
PFNGLUSEPROGRAMPROC useProgram;
PFNGLUNIFORM1FPROC uniform1f;

GLuint createPresentationProgram()
{
    const auto createShader = (PFNGLCREATESHADERPROC)SDL_GL_GetProcAddress("glCreateShader");
    const auto shaderSource = (PFNGLSHADERSOURCEPROC)SDL_GL_GetProcAddress("glShaderSource");
    const auto compileShader = (PFNGLCOMPILESHADERPROC)SDL_GL_GetProcAddress("glCompileShader");
    const auto getShaderiv = (PFNGLGETSHADERIVPROC)SDL_GL_GetProcAddress("glGetShaderiv");
    const auto getShaderInfoLog = (PFNGLGETSHADERINFOLOGPROC)SDL_GL_GetProcAddress("glGetShaderInfoLog");
    const auto createProgram = (PFNGLCREATEPROGRAMPROC)SDL_GL_GetProcAddress("glCreateProgram");
    const auto attachShader = (PFNGLATTACHSHADERPROC)SDL_GL_GetProcAddress("glAttachShader");
    const auto linkProgram = (PFNGLLINKPROGRAMPROC)SDL_GL_GetProcAddress("glLinkProgram");
    const auto getProgramiv = (PFNGLGETPROGRAMIVPROC)SDL_GL_GetProcAddress("glGetProgramiv");
    const auto getProgramInfoLog = (PFNGLGETPROGRAMINFOLOGPROC)SDL_GL_GetProcAddress("glGetProgramInfoLog");
    const auto deleteShader = (PFNGLDELETESHADERPROC)SDL_GL_GetProcAddress("glDeleteShader");
    const char* vertex = "#version 120\nvoid main() { gl_Position = gl_ModelViewProjectionMatrix * gl_Vertex; gl_TexCoord[0] = gl_MultiTexCoord0; }";
    const char* fragment = "#version 120\nuniform sampler2D frame; uniform float gamma; void main() { vec4 c = texture2D(frame, gl_TexCoord[0].st); gl_FragColor = vec4(pow(max(c.rgb, vec3(0.0)), vec3(1.0 / gamma)), c.a); }";
    const GLuint program = createProgram();
    for (const auto type : {GL_VERTEX_SHADER, GL_FRAGMENT_SHADER}) {
        const GLuint shader = createShader(type);
        const char* source = type == GL_VERTEX_SHADER ? vertex : fragment;
        shaderSource(shader, 1, &source, nullptr);
        compileShader(shader);
        GLint ok = 0;
        getShaderiv(shader, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            char log[2048]{};
            getShaderInfoLog(shader, sizeof(log), nullptr, log);
            SDL_LogError(SDL_LOG_CATEGORY_RENDER, "Presentation shader failed: %s", log);
            std::abort();
        }
        attachShader(program, shader);
        deleteShader(shader);
    }
    linkProgram(program);
    GLint ok = 0;
    getProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048]{};
        getProgramInfoLog(program, sizeof(log), nullptr, log);
        SDL_LogError(SDL_LOG_CATEGORY_RENDER, "Presentation program failed: %s", log);
        std::abort();
    }
    return program;
}
}

Renderer::Renderer(WinApplication* application, Window *window)
    :   m_application(application)
    ,   m_window(window)
    ,   m_renderer(onMainThread([&] { return SDL_GL_CreateContext(m_window->m_window); }))
    ,   m_videoMemory(new MemMap(800*600*2*2)) // double buffer 16 bits 800x600
    ,   m_currentBuffer(0)
    ,   m_pendingLfbBuffer(0)
    ,   m_depth(16)
    ,   m_colorPalette()
{
    onMainThread([&] {
    if (!m_renderer) {
        SDL_LogError(SDL_LOG_CATEGORY_RENDER, "OpenGL context creation failed: %s", SDL_GetError());
        std::abort();
    }
    setCurrent();
    SDL_Log("OpenGL version: %s; renderer: %s", glGetString(GL_VERSION), glGetString(GL_RENDERER));
    SDL_GL_SetSwapInterval(1);
    glDebugMessageCallback = (PFNGLDEBUGMESSAGECALLBACKPROC)SDL_GL_GetProcAddress("glDebugMessageCallback");
    if (glDebugMessageCallback)
    {
        glEnable(GL_DEBUG_OUTPUT);
        glDebugMessageCallback(errorCallback, 0);
    }

    glGenTextures(1, &m_texture);
    glBindTexture(GL_TEXTURE_2D, m_texture);
    glEnable(GL_TEXTURE_2D);

    useProgram = (PFNGLUSEPROGRAMPROC)SDL_GL_GetProcAddress("glUseProgram");
    uniform1f = (PFNGLUNIFORM1FPROC)SDL_GL_GetProcAddress("glUniform1f");
    m_presentProgram = createPresentationProgram();
    const auto getUniform = (PFNGLGETUNIFORMLOCATIONPROC)SDL_GL_GetProcAddress("glGetUniformLocation");
    const auto uniform1i = (PFNGLUNIFORM1IPROC)SDL_GL_GetProcAddress("glUniform1i");
    m_gammaUniform = getUniform(m_presentProgram, "gamma");
    useProgram(m_presentProgram);
    uniform1i(getUniform(m_presentProgram, "frame"), 0);
    useProgram(0);

    clearCurrent();
    });
}

Renderer::~Renderer()
{
    onMainThread([&] {
        // The guest can destroy its window before releasing this renderer.
        // Destroying the context releases its GL objects, including the
        // presentation program, without touching the expired Window pointer.
        SDL_GL_DestroyContext(static_cast<SDL_GLContext>(m_renderer));
    });
}

void Renderer::setGamma(float correction)
{
    // Invalid guest values must never turn the frame black or produce NaNs.
    if (!std::isfinite(correction) || correction <= 0.f) return;
    const float gamma = std::clamp(correction, .1f, 10.f);
    if (m_gamma.exchange(gamma) != gamma) SDL_Log("Glide display gamma: %.3f", gamma);
}

void Renderer::setCurrent()
{
    if (!SDL_GL_MakeCurrent(m_window->m_window, static_cast<SDL_GLContext>(m_renderer))) {
        SDL_LogError(SDL_LOG_CATEGORY_RENDER, "OpenGL context activation failed: %s", SDL_GetError());
        std::abort();
    }
}

void Renderer::clearCurrent()
{
    SDL_GL_MakeCurrent(m_window->m_window, nullptr);
}

void Renderer::setVideoMode(x86::reg32 w, x86::reg32 h, x86::reg32 bpp, bool widescreen, unsigned renderScale)
{
#ifdef __APPLE__
    if (!SDL_IsMainThread()) return onMainThread([&] { setVideoMode(w, h, bpp, widescreen, renderScale); });
#endif
    m_width = w;
    m_height = h;
    m_depth = bpp;
    m_canvasWidth = 0;
    configureRaceDisplay(widescreen, renderScale);
    setCurrent();
    glBindTexture(GL_TEXTURE_2D, m_texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, m_canvasWidth*m_renderScale, m_height*m_renderScale, 0, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, nullptr);
    clearCurrent();
    //glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, m_width, m_height, 0, GL_RGBA, GL_UNSIGNED_INT_8_8_8_8, nullptr);
}

bool Renderer::configureRaceDisplay(bool widescreen, unsigned renderScale)
{
    const bool scaleChanged = m_renderScale != renderScale;
    m_renderScale = renderScale;
    const unsigned windowWidth = m_window->setRaceDisplay(widescreen, renderScale);
    const unsigned margin = m_width == 640 && m_height == 480 ? (windowWidth - 640) / 2 : 0;
    const unsigned canvasWidth = m_width + 2 * margin;
    if (canvasWidth == m_canvasWidth) return scaleChanged;
    m_canvasWidth = canvasWidth;
    configureRaceWidescreen(margin);
    SDL_Log("Race canvas: %ux%u; horizontal margin=%u", m_canvasWidth, m_height, margin);
    return true;
}

void Renderer::updatePalette(x86::reg32 colorCount, const x86::reg32* colors)
{
    NFS2_ASSERT(colorCount <= 256);
    memcpy(m_colorPalette, colors, colorCount*4);
}

x86::reg32 Renderer::getFrontBuffer() const
{
    return m_videoMemory->getBlockStart() + m_currentBuffer * m_width * m_height * 2;
}

x86::reg32 Renderer::getBackBuffer() const
{
    return m_videoMemory->getBlockStart() + (1 - m_currentBuffer) * m_width * m_height * 2;
}

void Renderer::present()
{
#ifdef __APPLE__
    if (!SDL_IsMainThread()) return onMainThread([&] { present(); });
#endif
    static unsigned diagnosticFrames = 0;
    if (diagnosticFrames++ < 4) SDL_Log("Presenting frame: window %u, %ux%u, texture %u", SDL_GetWindowID(m_window->m_window), m_width, m_height, m_texture);
    Gamepad::updateKeys();
    // Presentation is a plain texture copy; Glide draw state must not affect it.
    glPushAttrib(GL_ALL_ATTRIB_BITS);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glDisable(GL_ALPHA_TEST);
    glDisable(GL_SCISSOR_TEST);
    glColor4f(1.f, 1.f, 1.f, 1.f);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, m_texture);
    int w, h;
    onMainThread([&] { SDL_GetWindowSizeInPixels(m_window->m_window, &w, &h); });

    const bool wideFrame=isWidescreenRaceFrame();
    float gameAspect = float(wideFrame ? m_canvasWidth : m_width) / float(m_height);
    const float texLeft=wideFrame ? 0.f : float((m_canvasWidth-m_width)/2)/m_canvasWidth;
    const float texRight=wideFrame ? 1.f : float((m_canvasWidth+m_width)/2)/m_canvasWidth;
    float windowAspect = float(w) / float(h);
    int vpX, vpY, vpW, vpH;
    if (windowAspect > gameAspect)
    {
        vpH = h;
        vpW = int(h * gameAspect + 0.5f);
        vpX = (w - vpW) / 2;
        vpY = 0;
    }
    else
    {
        vpW = w;
        vpH = int(w / gameAspect + 0.5f);
        vpX = 0;
        vpY = (h - vpH) / 2;
    }

    const int menuWidth = wideFrame ? int(std::lround(double(vpW) * m_width / m_canvasWidth)) : vpW;
    onMainThread([&] {
        Mouse::present(m_window->m_window,
                       {vpX + (vpW - menuWidth) / 2, h - vpY - vpH, menuWidth, vpH},
                       w, h, m_width, m_height);
    });

    glViewport(0, 0, w, h);
    glClearColor(0.f, 0.f, 0.f, 1.f);
    glClear(GL_COLOR_BUFFER_BIT);

    // Render the game texture into the aspect-ratio-correct viewport
    glViewport(vpX, vpY, vpW, vpH);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0, m_width, m_height, 0, -1.0f, 1.0f);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();

    // Hardware gamma is a display operation: apply it once, after all world,
    // blending, HUD and CPU framebuffer drawing has finished.
    GLint previousProgram = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &previousProgram);
    useProgram(m_presentProgram);
    uniform1f(m_gammaUniform, m_gamma.load());
    glBegin(GL_TRIANGLES);
        glTexCoord2f(texLeft, 0.f);
        glVertex3f(0.f, 0.f, 1.f);
        glTexCoord2f(texRight, 0.f);
        glVertex3f(GLfloat(m_width), 0.f, 1.f);
        glTexCoord2f(texLeft, 1.f);
        glVertex3f(0.f, GLfloat(m_height), 1.f);

        glTexCoord2f(texRight, 0.f);
        glVertex3f(GLfloat(m_width), 0.f, 1.f);
        glTexCoord2f(texRight, 1.f);
        glVertex3f(GLfloat(m_width), GLfloat(m_height), 1.f);
        glTexCoord2f(texLeft, 1.f);
        glVertex3f(0.f, GLfloat(m_height), 1.f);
    glEnd();
    useProgram(previousProgram);
    glFlush();
    static unsigned readbackFrames = 0;
    if (++readbackFrames == 30 || readbackFrames == 120) {
        unsigned char sample[8*8*3] = {};
        glReadPixels(w/2-4, h/2-4, 8, 8, GL_RGB, GL_UNSIGNED_BYTE, sample);
        unsigned sum = 0;
        for (auto value : sample) sum += value;
        SDL_Log("Presentation diagnostics: frame=%u GPU center RGB sum=%u GL error=0x%x", readbackFrames, sum, glGetError());
    }
    SDL_GL_SwapWindow(m_window->m_window);
    glPopAttrib();
}

void Renderer::uploadBuffer(x86::reg32 address)
{
#ifdef __APPLE__
    if (!SDL_IsMainThread()) return onMainThread([&] { uploadBuffer(address); });
#endif
    static unsigned uploadFrames = 0;
    if (++uploadFrames < 8 || uploadFrames == 30 || uploadFrames == 120) {
        const auto* pixels = &m_application->getMemory<x86::reg8>(address);
        size_t nonzero = 0;
        for (size_t i=0; i<size_t(m_width)*m_height*(m_depth/8); i+=17) nonzero += pixels[i] != 0;
        SDL_Log("Upload diagnostics: depth=%u nonzero samples=%zu front=%x", m_depth, nonzero, address);
    }
    glBindTexture(GL_TEXTURE_2D, m_texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    if (m_renderScale > 1 || m_canvasWidth != m_width) {
        const auto* bytes = &m_application->getMemory<x86::reg8>(address);
        const auto* words = reinterpret_cast<const x86::reg16*>(bytes);
        const unsigned width = m_canvasWidth*m_renderScale;
        m_scaledPixels.assign(size_t(width)*m_height*m_renderScale,0x000000ff);
        for (unsigned y=0; y<m_height; ++y) {
            auto* row = m_scaledPixels.data()+size_t(y*m_renderScale)*width;
            for (unsigned x=0; x<m_width; ++x) {
                const unsigned i=y*m_width+x;
                x86::reg32 color;
                if (m_depth == 16) {
                    const unsigned pixel=words[i];
                    color = ((((pixel>>11)&31)*255/31)<<24) | ((((pixel>>5)&63)*255/63)<<16) | (((pixel&31)*255/31)<<8) | 255;
                } else color=m_colorPalette[bytes[i]];
                for (unsigned dx=0; dx<m_renderScale; ++dx) row[(x+(m_canvasWidth-m_width)/2)*m_renderScale+dx]=color;
            }
            for (unsigned dy=1; dy<m_renderScale; ++dy)
                std::memcpy(row+size_t(dy)*width,row,size_t(width)*sizeof(*row));
        }
        glTexSubImage2D(GL_TEXTURE_2D,0,0,0,width,m_height*m_renderScale,GL_RGBA,GL_UNSIGNED_INT_8_8_8_8,m_scaledPixels.data());
        return;
    }
    if (m_depth == 16)
    {
        //MemMap::fillDebugGraph(&m_application->getMemory<x86::reg16>(address) + m_width*2);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, m_width, m_height, 0, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, &m_application->getMemory<x86::reg16>(address));
    }
    else
    {
        x86::reg8* srcData = &m_application->getMemory<x86::reg8>(address);
        x86::reg32* screenData = reinterpret_cast<x86::reg32*>(malloc(m_width * m_height * 4));
        for (x86::reg32 i = 0; i < m_width*m_height; ++i)
        {
            screenData[i] = m_colorPalette[srcData[i]];
        }
        //MemMap::fillDebugGraph(screenData + m_width*2);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, m_width, m_height, 0, GL_RGBA, GL_UNSIGNED_INT_8_8_8_8, screenData);
        free(screenData);
    }
}

void Renderer::update()
{
#ifdef __APPLE__
    if (!SDL_IsMainThread()) return onMainThread([&] { update(); });
#endif
    uploadBuffer(getFrontBuffer());
    present();
}

x86::reg32 Renderer::lock(x86::reg32 index)
{
    return index == 0 ? getFrontBuffer() : getBackBuffer();
}

void Renderer::unlock(x86::reg32 index)
{
#ifdef __APPLE__
    if (!SDL_IsMainThread()) return onMainThread([&] { unlock(index); });
#endif
    if (index != 0) {
        // Glide can write menus/video into the back LFB. Upload on its next swap.
        m_pendingLfbBuffer = lock(index);
        return;
    }
    if (index == 0)
    {
        setCurrent();
        SDL_GL_SetSwapInterval(0);
        update();
        clearCurrent();
    }
}

void Renderer::swap()
{
#ifdef __APPLE__
    if (!SDL_IsMainThread()) return onMainThread([&] { swap(); });
#endif
    setCurrent();
    const SDL_DisplayMode* mode = onMainThread([] { return SDL_GetCurrentDisplayMode(SDL_GetPrimaryDisplay()); });
    SDL_GL_SetSwapInterval(1);
    m_currentBuffer = 1 - m_currentBuffer;
    for (int i = 0; i < (mode ? (int)(mode->refresh_rate / 30) : 2); ++i)
    {
        // We enabled vsync and now render until we have a refresh rate of 30
        update();
    }
    clearCurrent();
}

}
