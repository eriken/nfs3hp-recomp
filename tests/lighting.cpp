#include <lib/nightlighting.h>
#include <lib/renderer.h>
#include <lib/gliderenderer.h>
#include <lib/window.h>
#include <SDL3/SDL_opengl.h>
#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <fstream>

static void report(const char* message)
{
    if (const auto path = std::getenv("NFS3HP_TEST_RESULT")) std::ofstream(path) << message << '\n';
}

static void check(bool condition, const char* message)
{
    if (!condition) { report(message); std::cerr << message << '\n'; std::exit(1); }
}

class TestApplication : public win32::WinApplication {
public:
    TestApplication() : WinApplication("synthetic", 0x400000, {{nullptr, 0x500000, 0x300000}}) {}
};

namespace win32 {
struct GlideRendererTestAccess {
    static void gpuFog(Renderer& renderer)
    {
        renderer.setVideoMode(640, 480, 16);
        GlideRenderer glide(&renderer);
        renderer.setCurrent();
        GLint linked = 0;
        const auto getProgramiv = (PFNGLGETPROGRAMIVPROC)SDL_GL_GetProcAddress("glGetProgramiv");
        getProgramiv(glide.m_shaderProgram, GL_LINK_STATUS, &linked);
        check(linked, "Fog shader failed to link");
        renderer.clearCurrent();
        const x86::reg16 white = 0xffff;
        glide.setTextureData(0, 0, &white, 8, 8, TF_ARGB_4444);
        glide.setTexture(0, 0);
        glide.setColorFactor(1.f);
        glide.setAlphaFactor(1.f);
        glide.setDepthMode(0);
        glide.setZWrite(false);
        glide.setBlendFactors({{GL_ONE, GL_ZERO, GL_ONE, GL_ZERO}});
        auto triangle = [&](float x, float q, float alpha = 128.f) {
            GrVertex vertices[3]{};
            for (auto& vertex : vertices) {
                vertex.r = 200; vertex.g = 80; vertex.b = 40;
                vertex.a = alpha; vertex.oow = q;
            }
            vertices[0].x = x; vertices[0].y = 0;
            vertices[1].x = x + 16; vertices[1].y = 0;
            vertices[2].x = x; vertices[2].y = 16;
            glide.drawTriangle(&vertices[0], &vertices[1], &vertices[2]);
        };
        auto pixel = [&](int x) {
            glide.submitPending();
            renderer.setCurrent();
            const auto bindFramebuffer = (PFNGLBINDFRAMEBUFFERPROC)SDL_GL_GetProcAddress("glBindFramebuffer");
            bindFramebuffer(GL_FRAMEBUFFER, glide.m_framebuffer);
            std::array<unsigned char, 4> value{};
            glReadPixels(x + 2, 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, value.data());
            check(glGetError() == GL_NO_ERROR, "Fog rendering produced an OpenGL error");
            bindFramebuffer(GL_FRAMEBUFFER, 0);
            renderer.clearCurrent();
            return value;
        };
        auto expect = [&](int x, std::array<int, 4> expected, const char* message) {
            const auto actual = pixel(x);
            for (unsigned i = 0; i < 4; ++i) {
                if (std::abs(int(actual[i]) - expected[i]) > 1) {
                    std::cerr << message << " channel " << i << ": " << int(actual[i]) << " expected " << expected[i] << '\n';
                    check(false, message);
                }
            }
        };
        std::array<x86::reg8, 64> table;
        table.fill(255);
        glide.setFogTable(table.data());
        glide.setFogColor(0x204060);
        glide.clear(0);
        // Queue all these before submission, exercising mode/color/table snapshots.
        triangle(0, 1.f);
        glide.setFogMode(2); triangle(20, 1.f);
        glide.setFogColor(0x604020); triangle(40, 1.f);
        table.fill(0); glide.setFogTable(table.data()); triangle(60, 1.f);
        glide.setFogMode(0); triangle(80, 1.f);
        expect(0, {{200, 80, 40, 128}}, "Disabled fog changed pixels");
        expect(20, {{32, 64, 96, 128}}, "Full table fog did not use fog color or preserve alpha");
        expect(40, {{96, 64, 32, 128}}, "Fog color change damaged queued geometry");
        expect(60, {{200, 80, 40, 128}}, "Fog table change damaged queued geometry");
        expect(80, {{200, 80, 40, 128}}, "Fog disable leaked into queued geometry");
        glide.clear(0); glide.setFogColor(0x204060);
        glide.setFogMode(1); triangle(0, 1.f);
        glide.setFogMode(0x101); triangle(20, 1.f);
        glide.setFogMode(0x201); triangle(40, 1.f);
        expect(0, {{116, 72, 68, 128}}, "Iterated alpha fog incorrect");
        expect(20, {{16, 32, 48, 128}}, "MULT2 fog term incorrect");
        expect(40, {{100, 40, 20, 128}}, "ADD2 fog term incorrect");
        glide.clear(0); glide.setFogMode(2);
        // Nonlinear W nodes, including endpoints and interpolation in reciprocal W.
        for (unsigned i = 0; i < 64; ++i) table[i] = x86::reg8(i * 4);
        glide.setFogTable(table.data());
        triangle(0, 1.f); // index 0
        triangle(20, 1.f / 32.f); // index 20 -> 80/255
        triangle(40, 7.5f / 256.f); // halfway between indices 20 and 21
        triangle(60, 0.f); // saturate at last node
        expect(0, {{200, 80, 40, 128}}, "Near fog table endpoint incorrect");
        expect(20, {{147, 75, 58, 128}}, "Fog W table node incorrect");
        expect(40, {{146, 75, 58, 128}}, "Fog table interpolation incorrect");
        expect(60, {{34, 64, 95, 128}}, "Far fog table endpoint incorrect");
        // Vary reciprocal W across a large triangle. A per-vertex fog blend
        // would incorrectly haze the near sample and under-fog the far sample.
        glide.clear(0);
        for (unsigned i = 0; i < 64; ++i) table[i] = i < 16 ? 0 : 255;
        glide.setFogTable(table.data());
        GrVertex gradient[3]{};
        for (auto& vertex : gradient) {
            vertex.r = 200; vertex.g = 80; vertex.b = 40; vertex.a = 128;
            vertex.oow = 1.f / 8.f;
        }
        gradient[1].x = 64; gradient[1].oow = 1.f / 128.f;
        gradient[2].y = 64;
        glide.drawTriangle(&gradient[0], &gradient[1], &gradient[2]);
        expect(0, {{200, 80, 40, 128}}, "Fog evaluated per vertex instead of per pixel near camera");
        expect(43, {{32, 64, 96, 128}}, "Fog evaluated per vertex instead of per pixel at distance");
        // A fully fogged textured surface must equal fog color, regardless
        // of the texture's brightness (fog must not be texture-modulated).
        const x86::reg16 grey = 0xf888;
        glide.setTextureData(0, 0, &grey, 8, 8, TF_ARGB_4444);
        glide.setTexture(0, 0);
        glide.clear(0); table.fill(255); glide.setFogTable(table.data());
        triangle(0, 1.f);
        expect(0, {{32, 64, 96, 128}}, "Texture incorrectly modulated fog color");
        glide.setTextureData(0, 0, &white, 8, 8, TF_ARGB_4444);
        glide.setTexture(0, 0);
        // Fog must follow texture combining and precede alpha blending.
        glide.clear(0x0000ff); table.fill(128); glide.setFogTable(table.data());
        glide.setBlendFactors({{GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ZERO}});
        triangle(0, 1.f);
        expect(0, {{58, 36, 161, 128}}, "Fog and alpha blending order incorrect");
    }
};
struct RendererTestAccess {
    static void gpuGamma(Renderer& renderer)
    {
        renderer.setCurrent();
        const auto useProgram = (PFNGLUSEPROGRAMPROC)SDL_GL_GetProcAddress("glUseProgram");
        const auto uniform1f = (PFNGLUNIFORM1FPROC)SDL_GL_GetProcAddress("glUniform1f");
        const auto genFramebuffers = (PFNGLGENFRAMEBUFFERSPROC)SDL_GL_GetProcAddress("glGenFramebuffers");
        const auto bindFramebuffer = (PFNGLBINDFRAMEBUFFERPROC)SDL_GL_GetProcAddress("glBindFramebuffer");
        const auto framebufferTexture = (PFNGLFRAMEBUFFERTEXTURE2DPROC)SDL_GL_GetProcAddress("glFramebufferTexture2D");
        const auto checkFramebuffer = (PFNGLCHECKFRAMEBUFFERSTATUSPROC)SDL_GL_GetProcAddress("glCheckFramebufferStatus");
        const auto deleteFramebuffers = (PFNGLDELETEFRAMEBUFFERSPROC)SDL_GL_GetProcAddress("glDeleteFramebuffers");
        GLuint textures[2], fbo;
        glGenTextures(2, textures);
        // Unequal channels catch accidental colour-space or channel changes.
        const unsigned char source[4]{64, 16, 0, 255};
        for (unsigned i = 0; i < 2; ++i) {
            glBindTexture(GL_TEXTURE_2D, textures[i]);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, i == 0 ? source : nullptr);
        }
        genFramebuffers(1, &fbo);
        bindFramebuffer(GL_FRAMEBUFFER, fbo);
        framebufferTexture(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, textures[1], 0);
        check(checkFramebuffer(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE, "Gamma test framebuffer incomplete");
        glViewport(0, 0, 1, 1);
        glDisable(GL_DEPTH_TEST); glDisable(GL_BLEND); glDisable(GL_SCISSOR_TEST);
        glMatrixMode(GL_PROJECTION); glLoadIdentity();
        glMatrixMode(GL_MODELVIEW); glLoadIdentity();
        glBindTexture(GL_TEXTURE_2D, textures[0]);
        useProgram(renderer.m_presentProgram);
        auto sample = [&](float gamma) {
            renderer.setGamma(gamma);
            uniform1f(renderer.m_gammaUniform, renderer.m_gamma.load());
            glBegin(GL_TRIANGLES);
            glTexCoord2f(0, 0); glVertex2f(-1, -1);
            glTexCoord2f(2, 0); glVertex2f(3, -1);
            glTexCoord2f(0, 2); glVertex2f(-1, 3);
            glEnd();
            std::array<unsigned char, 4> pixel{};
            glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel.data());
            return pixel;
        };
        auto pixel = sample(1.f);
        check(pixel[0] == 64 && pixel[1] == 16 && pixel[2] == 0 && pixel[3] == 255, "Identity gamma changed pixels");
        pixel = sample(2.f);
        check(std::abs(int(pixel[0]) - 128) <= 1 && std::abs(int(pixel[1]) - 64) <= 1 && pixel[2] == 0 && pixel[3] == 255,
              "Gamma did not lift shadows once while preserving black and alpha");
        renderer.setGamma(std::numeric_limits<float>::quiet_NaN());
        renderer.setGamma(0.f);
        renderer.setGamma(-1.f);
        check(renderer.m_gamma.load() == 2.f, "Invalid gamma damaged display state");
        check(glGetError() == GL_NO_ERROR, "Gamma draw produced an OpenGL error");
        useProgram(0); bindFramebuffer(GL_FRAMEBUFFER, 0);
        deleteFramebuffers(1, &fbo); glDeleteTextures(2, textures);
        renderer.clearCurrent();
    }
};
}

int main(int argc, char**)
{
    TestApplication app;
    constexpr unsigned ambient = 0x55d148;
    auto set = [&](unsigned night) {
        app.getMemory<x86::reg32>(0x6fd4c8) = night;
        for (unsigned i = 0; i < 3; ++i) app.getMemory<x86::reg32>(ambient + 4 * i) = (i + 1) * 5;
    };
    set(0); win32::applyNightVisibility(&app, 100.f);
    check(app.getMemory<x86::reg32>(ambient) == 5, "Daytime light changed");
    set(1); win32::applyNightVisibility(&app, 0.f);
    check(app.getMemory<x86::reg32>(ambient) == 5, "Zero visibility did not retain original ambient");
    set(1); win32::applyNightVisibility(&app, 25.f);
    check(app.getMemory<x86::reg32>(ambient) == 13 && app.getMemory<x86::reg32>(ambient + 4) == 18 &&
          app.getMemory<x86::reg32>(ambient + 8) == 22, "Brighter preset ambient lift incorrect");
    set(1); win32::applyNightVisibility(&app, 1000.f);
    check(app.getMemory<x86::reg32>(ambient) == 38, "Visibility limit incorrect");
    set(1); win32::applyNightVisibility(&app, std::numeric_limits<float>::infinity());
    check(app.getMemory<x86::reg32>(ambient) == 5, "Invalid visibility changed ambient");
    if (argc > 1 || std::getenv("NFS3HP_TEST_GPU")) {
        check(SDL_Init(SDL_INIT_VIDEO), SDL_GetError());
        {
            auto* window = new win32::Window("Lighting regression", 0, 0, 64, 64);
            auto* renderer = new win32::Renderer(&app, window);
            win32::RendererTestAccess::gpuGamma(*renderer);
            win32::GlideRendererTestAccess::gpuFog(*renderer);
            // Normal guest exit destroys the native window first. Renderer
            // cleanup must not reactivate GL through that expired window.
            delete window;
            delete renderer;
        }
        SDL_Quit();
    }
    std::cout << "Lighting regressions passed.\n";
    report("Lighting regressions passed, including GPU gamma, fog rendering/state changes, and window-first shutdown.");
}
