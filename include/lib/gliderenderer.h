#ifndef LIB_GLIDERENDERER_H_
#define LIB_GLIDERENDERER_H_

#include <lib/winapp.h>
#include <array>
#include <winapi/types.h>

namespace win32
{

class Renderer;
class GlideTMU;

enum TextureFormat
{
    TF_RGB_565,
    TF_ARGB_1555,
    TF_ARGB_4444,
    TF_RGBA_8888,
    TF_PALETTE_8,
    TF_ALPHA_PALETTE_88,
};

enum AlphaBlend
{
    AB_1mSrcAlpha,
    AB_1
};

static const x86::reg32 RENDERER_NUM_TMU    = 2;

struct GrTmuVertex
{
    float  sow;
    float  tow;
    float  oow;
};

struct GrVertex
{
    float x, y, z;
    float r, g, b;
    float ooz;
    float a;
    float oow;
    GrTmuVertex  tmuvtx[RENDERER_NUM_TMU];
};

struct GlVertex;

struct DrawCall
{
    x86::reg32 lastTriangle;
    x86::reg32 fogMode;
    x86::reg32 fogColor;
    std::array<float, 64> fogTable;
    bool depthEnabled;
    bool zTest;
    bool zBuffer;
    bool alphaBlend;
    std::array<unsigned int, 4> blendFactors;
};

class GlideRenderer: public GenericResource
{
    friend struct GlideRendererTestAccess;
public:
    GlideRenderer(Renderer* renderer);
    ~GlideRenderer();

    void clear(x86::reg32 color);
    void swap(bool widescreen, unsigned renderScale);
    void render(x86::reg32 buffer);
    void setClipWindow(x86::reg32 minX, x86::reg32 minY, x86::reg32 maxX, x86::reg32 maxY);
    x86::reg32 textureMemStart(x86::reg32 tmu);
    x86::reg32 textureMemEnd(x86::reg32 tmu);
    x86::reg32 getTextureMemSize(x86::reg32 tmu, x86::reg32 largeMipmapSize, TextureFormat format);
    void setDepthMode(x86::reg32 mode);
    void setZWrite(bool enable);
    void setZTest(bool enable);
    void setAlphaBlendDst(AlphaBlend method);
    void setBlendFactors(const std::array<unsigned int, 4>& factors);
    void setFogMode(x86::reg32 mode);
    void setFogColor(x86::reg32 color);
    void setFogTable(const x86::reg8* table);
    void setColorFactor(float colorFactor);
    void setAlphaFactor(float alphaFactor);
    void setTextureClamp(x86::reg32 tmu, bool clampS, bool clampT);
    void setTexture(x86::reg32 tmu, x86::reg32 address);
    void setPalette(const x86::reg32* colors);
    void setTextureData(x86::reg32 tmu, x86::reg32 address, const void* data,
                        x86::reg32 largeMipmap, x86::reg32 smallMimmap, TextureFormat format);
    void drawTriangle(const GrVertex* a, const GrVertex* b, const GrVertex* c);

private:
    void submitPending();
    void compileShaders();
    void resizeFrameBuffers();
    void flush();

private:
    Renderer*               m_renderer;
    unsigned int            m_depthBuffer;
    unsigned int            m_framebuffer;
    GlVertex*               m_vertices;
    x86::reg32              m_vertexCount;
    std::vector<DrawCall>   m_drawCalls;
    unsigned int            m_vertexBuffer;
    unsigned int            m_shaderProgram;
    unsigned int            m_atlas;
    unsigned int            m_frontTexture;
    unsigned int            m_backTexture;
    x86::reg32              m_renderBuffer = 1;
    std::array<int, 4>      m_clipRectangle;
    unsigned int            m_paletteTexture;
    std::array<x86::reg32, 256> m_palette{};
    float                   m_texturePaletteMode = 0;
    unsigned                m_textureWrap = 3; // S and T default to wrap.
    int                     m_attributes[6];
    int                     m_transform;
    int                     m_fogSourceUniform;
    int                     m_fogColorUniform;
    int                     m_fogTermsUniform;
    int                     m_fogTableUniform;
    x86::reg32              m_fogMode = 0;
    x86::reg32              m_fogColor = 0;
    std::array<float, 64>   m_fogTable{};
    //int                     m_textureBind;
    x86::reg32              m_textureOffsetX;
    x86::reg32              m_textureOffsetY;
    x86::reg32              m_textureOffsetW;
    float                   m_colorFactor;
    float                   m_alphaFactor;
    x86::reg32              m_depthMode = 0;
    bool                    m_zBuffer;
    bool                    m_zTest;
    bool                    m_alphaBlend;
    std::array<unsigned int, 4> m_blendFactors;
    GlideTMU*               m_tmus[2];
};

}

#endif
