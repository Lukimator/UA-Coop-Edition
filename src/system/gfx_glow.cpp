// COOP (Remastered): GLOW, bloom on fire, energy and light. Port of UA Reforged's system/gfx_glow.cpp
// (Amelia Aura, GPLv2), fitted to our engine (GLSL 1.40, compatibility context, the frame drawn into the
// default framebuffer or the colour-effects FBO).
//
// The glow source is a MASK, not a luminance threshold: after the 3D scene, the frame's lumtracy draws (the game's
// additive/translucent lights, our HdFx fire and the trails' hot parts) are drawn again into an off-screen mask that
// shares the scene's depth (blitted from the frame), so a bright ground, sky or building never blooms and effects
// behind a wall do not glow through it. Smoke is drawn into it as an occluder only. The mask is blurred through a
// dual-filter (Kawase-style) half-res pyramid and added onto the frame ('screen' blend) before the HUD.
//
// Levels (env UA_GLOW, default 2; Classic: 0): 1 pyramid to 1/8, 2 to 1/16 (RGBA16F), 3 to 1/32. 0 = nothing
// allocated, nothing compiled, the draw path untouched.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <string>
#include <SDL2/SDL_opengl.h>
#if defined(__APPLE__) && defined(__MACH__)
#include <OpenGL/glext.h>
#else
#include <GL/glext.h>
#endif
#include "../log.h"
#include "gfx.h"
#include "glfuncs.h"

#ifndef GL_HALF_FLOAT
#define GL_HALF_FLOAT 0x140B
#endif
#ifndef GL_RGBA16F
#define GL_RGBA16F 0x881A
#endif

namespace GFX
{

namespace
{
typedef void (APIENTRY *PfnBlit)(GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum);
typedef void (APIENTRY *PfnDel)(GLsizei, const GLuint *);
typedef void (APIENTRY *PfnBlendColor)(GLfloat, GLfloat, GLfloat, GLfloat);
PfnBlit pBlit = NULL;
PfnDel pDelFbo = NULL, pDelRbo = NULL;
PfnBlendColor pBlendColor = NULL;
PFNGLGETPROGRAMIVPROC pGetProgramiv = NULL;
PFNGLACTIVETEXTUREPROC pActiveTexture = NULL;

const int MAXLV = 5;

struct
{
    int level = -1;
    bool broken = false;
    int w = 0, h = 0;
    GLuint maskFbo = 0, maskTex = 0, maskDepth = 0;
    GLenum depthFmt = GL_DEPTH_COMPONENT24;
    bool depthOk = true;
    int n = 0, compose = 1;
    GLuint fbo[MAXLV] = {0}, tex[MAXLV] = {0};
    int lw[MAXLV] = {0}, lh[MAXLV] = {0};
    GLuint vao = 0;
    GLuint progDown = 0, progUp = 0, progComp = 0;
    GLint downTexel = -1, upTexel = -1, upBoost = -1, compGain = -1, compCap = -1;
    TShaderProg replay;
    GLint replayW = -1, replayPremul = -1, replayHot = -1;
    float hot = 1.0f;
    float cap = 0.4f, gain = 1.0f, keep = 0.5f, boost = 1.7f, wide = 0.0f, areaRef = 0.2f;
    bool view = false;
} G;

const char *kVS = "#version 140\n"
"out vec2 uv;\n"
"void main()\n"
"{\n"
"    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));\n"
"    uv = p;\n"
"    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);\n"
"}\n";

// Dual-filter downsample (Bjorge 2015): centre x4 + 4 diagonal bilinear taps
const char *kDown = "#version 140\n"
"uniform sampler2D src;\n"
"uniform vec2 texel;\n"
"in vec2 uv;\n"
"out vec4 o;\n"
"void main()\n"
"{\n"
"    vec2 h = texel;\n"
"    vec4 s = texture(src, uv) * 4.0;\n"
"    s += texture(src, uv - h);\n"
"    s += texture(src, uv + h);\n"
"    s += texture(src, uv + vec2(h.x, -h.y));\n"
"    s += texture(src, uv - vec2(h.x, -h.y));\n"
"    o = s * 0.125;\n"
"}\n";

// Dual-filter upsample: 4 edge taps (w 1) + 4 diagonal taps (w 2), /12
const char *kUp = "#version 140\n"
"uniform sampler2D src;\n"
"uniform vec2 texel;\n"
"uniform float boost;\n"
"in vec2 uv;\n"
"out vec4 o;\n"
"void main()\n"
"{\n"
"    vec2 h = texel;\n"
"    vec4 s = texture(src, uv + vec2(-2.0 * h.x, 0.0));\n"
"    s += texture(src, uv + vec2( 2.0 * h.x, 0.0));\n"
"    s += texture(src, uv + vec2(0.0, -2.0 * h.y));\n"
"    s += texture(src, uv + vec2(0.0,  2.0 * h.y));\n"
"    s += texture(src, uv + vec2(-h.x,  h.y)) * 2.0;\n"
"    s += texture(src, uv + vec2( h.x,  h.y)) * 2.0;\n"
"    s += texture(src, uv + vec2(-h.x, -h.y)) * 2.0;\n"
"    s += texture(src, uv + vec2( h.x, -h.y)) * 2.0;\n"
"    o = s * (boost / 12.0);\n"
"}\n";

// Composite: soft-saturated, so stacked effects never flood to flat white; keeps the light's colour
const char *kComp = "#version 140\n"
"uniform sampler2D src;\n"
"uniform float gain;\n"
"uniform float cap;\n"
"in vec2 uv;\n"
"out vec4 o;\n"
"void main()\n"
"{\n"
"    vec3 g = texture(src, uv).rgb * gain;\n"
"    float l = max(g.r, max(g.g, g.b));\n"
"    if (l > 1e-5)\n"
"        g *= cap * (1.0 - exp(-l / cap)) / l;\n"
"    float y = dot(g, vec3(0.2126, 0.7152, 0.0722));\n"
"    g = max(mix(vec3(y), g, 1.25), 0.0);\n"
"    o = vec4(g, 0.0);\n"
"}\n";

void MakeTex(GLuint &t, int w, int h, bool half)
{
    if ( !t )
        glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    if ( half )
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, w, h, 0, GL_RGBA, GL_HALF_FLOAT, NULL);
    else
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
}
} // namespace

GLuint GFXEngine::GlowLink(const char *fs)
{
    GLuint vs = CompileShader(GL_VERTEX_SHADER, kVS);
    GLuint ps = CompileShader(GL_FRAGMENT_SHADER, fs);
    if ( !vs || !ps )
        return 0;
    GLuint p = Glext::GLCreateProgram();
    Glext::GLAttachShader(p, vs);
    Glext::GLAttachShader(p, ps);
    Glext::GLLinkProgram(p);
    Glext::GLDeleteShader(vs);
    Glext::GLDeleteShader(ps);
    GLint ok = 0;
    pGetProgramiv(p, GL_LINK_STATUS, &ok);
    if ( !ok )
    {
        printf("GLOW: link failed\n");
        return 0;
    }
    Glext::GLUseProgram(p);
    Glext::GLUniform1i(Glext::GLGetUniformLocation(p, "src"), 0);
    return p;
}

int GFXEngine::GlowLevel()
{
    if ( G.level < 0 )
    {
        G.level = 2;
        if ( const char *e = getenv("UA_GLOW") )
            G.level = std::max(0, std::min(3, atoi(e)));
        if ( !_vbo )
            G.level = 0;
        static const float kWide[4] = {0.0f, 0.0f, 0.8f, 0.8f}, kCap[4] = {0.4f, 0.4f, 0.5f, 0.6f};
        G.wide = kWide[G.level];
        G.cap = kCap[G.level];
        if ( const char *v = getenv("UA_GLOW_GAIN") )
            G.gain = atof(v);
        if ( const char *v = getenv("UA_GLOW_HOT") )
            G.hot = atof(v);
        if ( const char *v = getenv("UA_GLOW_VIEW") )
            G.view = atoi(v) != 0;
    }
    return (G.broken || !Reforged()) ? 0 : G.level; // 08-12: style Reforged only
}

bool GFXEngine::GlowBuild()
{
    pBlit = (PfnBlit)SDL_GL_GetProcAddress("glBlitFramebuffer");
    pDelFbo = (PfnDel)SDL_GL_GetProcAddress("glDeleteFramebuffers");
    pDelRbo = (PfnDel)SDL_GL_GetProcAddress("glDeleteRenderbuffers");
    pBlendColor = (PfnBlendColor)SDL_GL_GetProcAddress("glBlendColor");
    pGetProgramiv = (PFNGLGETPROGRAMIVPROC)SDL_GL_GetProcAddress("glGetProgramiv");
    pActiveTexture = (PFNGLACTIVETEXTUREPROC)SDL_GL_GetProcAddress("glActiveTexture");
    if ( !pBlit || !pDelFbo || !pDelRbo || !pBlendColor || !pGetProgramiv || !pActiveTexture )
        return false;
    {
        // the mask's program = the standard one, writing the light it adds premultiplied (rgb * a when the game
        // blends it SRC_ALPHA / ONE_MINUS_SRC_ALPHA, rgb when ONE / ONE), x GlowW (anti-wash), blended ONE / ONE
        std::string ps = _stdPShaderText;
        size_t a = ps.find("if (ATest && gl_FragColor.w <= 0.0)");
        size_t b = ps.find("uniform sampler2D texture;");
        if ( a == std::string::npos || b == std::string::npos || ps.rfind('}') == std::string::npos )
            return false;
        size_t end = ps.rfind('}');
        // + only what is hot: coloured (fire, lasers) or near white (cores); the 1998 grey smoke sprites are
        // lumtracy too and bloomed white (Reforged's pack replaces them, we do not)
        ps.insert(end, "vec3 gc = gl_FragColor.rgb * mix(1.0, gl_FragColor.a, GlowPremul); float gmx = max(gc.r, max(gc.g, gc.b)), gmn = min(gc.r, min(gc.g, gc.b));"
                       "float hot = clamp((gmx - gmn) * 2.5 + (gmx - 0.8) * 5.0, 0.0, 1.0);"
                       "gl_FragColor = vec4(gc * GlowW * mix(1.0, hot, GlowHot), gl_FragColor.a);");
        ps.insert(b, "uniform float GlowW; uniform float GlowPremul; uniform float GlowHot;");
        GLuint v = CompileShader(GL_VERTEX_SHADER, _stdVShaderText), f = CompileShader(GL_FRAGMENT_SHADER, ps);
        if ( !v || !f )
            return false;
        GLuint p = Glext::GLCreateProgram();
        Glext::GLAttachShader(p, f);
        Glext::GLAttachShader(p, v);
        Glext::GLLinkProgram(p);
        GLint ok = 0;
        pGetProgramiv(p, GL_LINK_STATUS, &ok);
        if ( !ok )
            return false;
        G.replay = TShaderProg(p);
        BindVBOParameters(G.replay);
        G.replayW = Glext::GLGetUniformLocation(p, "GlowW");
        G.replayPremul = Glext::GLGetUniformLocation(p, "GlowPremul");
        G.replayHot = Glext::GLGetUniformLocation(p, "GlowHot");
    }
    G.progDown = GlowLink(kDown);
    G.progUp = GlowLink(kUp);
    G.progComp = GlowLink(kComp);
    if ( !G.progDown || !G.progUp || !G.progComp )
        return false;
    G.downTexel = Glext::GLGetUniformLocation(G.progDown, "texel");
    G.upTexel = Glext::GLGetUniformLocation(G.progUp, "texel");
    G.upBoost = Glext::GLGetUniformLocation(G.progUp, "boost");
    G.compGain = Glext::GLGetUniformLocation(G.progComp, "gain");
    G.compCap = Glext::GLGetUniformLocation(G.progComp, "cap");
    Glext::GLGenVertexArrays(1, &G.vao);
    return G.vao != 0;
}

bool GFXEngine::GlowEnsure(int w, int h)
{
    if ( !G.progComp && !GlowBuild() )
        return false;
    if ( G.w == w && G.h == h && G.maskFbo )
        return true;
    G.w = w;
    G.h = h;
    const bool half = G.level >= 2;
    G.n = G.level == 1 ? 3 : (G.level == 2 ? 4 : 5);
    G.compose = 1;
    if ( !G.maskFbo )
    {
        Glext::GLGenFramebuffers(1, &G.maskFbo);
        Glext::GLGenRenderbuffers(1, &G.maskDepth);
    }
    MakeTex(G.maskTex, w, h, false);
    Glext::GLBindRenderbuffer(GL_RENDERBUFFER, G.maskDepth);
    Glext::GLRenderbufferStorage(GL_RENDERBUFFER, G.depthFmt, w, h);
    Glext::GLBindRenderbuffer(GL_RENDERBUFFER, 0);
    Glext::GLBindFramebuffer(GL_FRAMEBUFFER, G.maskFbo);
    Glext::GLFrameBufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, G.maskTex, 0);
    Glext::GLFramebufferRenderbuffer(GL_FRAMEBUFFER, G.depthFmt == GL_DEPTH24_STENCIL8 ? GL_DEPTH_STENCIL_ATTACHMENT : GL_DEPTH_ATTACHMENT,
                                     GL_RENDERBUFFER, G.maskDepth);
    bool ok = Glext::GLCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    for (int i = 0; i < G.n && ok; i++)
    {
        G.lw[i] = std::max(1, w >> (i + 1));
        G.lh[i] = std::max(1, h >> (i + 1));
        MakeTex(G.tex[i], G.lw[i], G.lh[i], half);
        if ( !G.fbo[i] )
            Glext::GLGenFramebuffers(1, &G.fbo[i]);
        Glext::GLBindFramebuffer(GL_FRAMEBUFFER, G.fbo[i]);
        Glext::GLFrameBufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, G.tex[i], 0);
        ok = Glext::GLCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    }
    glBindTexture(GL_TEXTURE_2D, 0);
    ypa_log_out("GLOW: level %d, targets %dx%d, %d levels, %s\n", G.level, w, h, G.n, ok ? "ok" : "INCOMPLETE");
    return ok;
}

// RenderingMesh(), a node drawn again into the mask
void GFXEngine::GlowReplayStates(const TRenderNode *node)
{
    const bool premul = _states.SrcBlend == GL_SRC_ALPHA;
    _states.Zwrite = false;
    _states.Prog = G.replay;
    _states.AlphaBlend = true;
    _states.Stipple = false;
    if ( node->Flags & RFLAGS_FX_ALPHA ) // smoke / debris sprites: hide the glow behind them, add none
    {
        _states.SrcBlend = GL_ZERO;
        _states.DstBlend = GL_ONE_MINUS_SRC_ALPHA;
        _glowW = 0.0f;
        _glowPremul = 1.0f;
        return;
    }
    _states.SrcBlend = GL_ONE;
    _states.DstBlend = GL_ONE;
    // anti-wash: a source that fills a big part of the screen (a fireball in the camera's face, the beam gate's
    // curtain) gets its glow scaled by (ref / size)^2
    float w = 1.0f;
    const TMesh *m = node->Mesh;
    if ( m && m->BoundBox.Inited )
    {
        vec3d c = (m->BoundBox.Min + m->BoundBox.Max) * 0.5;
        vec3d hh = (m->BoundBox.Max - m->BoundBox.Min) * 0.5;
        const mat4x4 &t = node->TForm;
        double sc = sqrt(t.m00 * t.m00 + t.m10 * t.m10 + t.m20 * t.m20);
        double r = hh.length() * sc;
        double z = t.m20 * c.x + t.m21 * c.y + t.m22 * c.z + t.m23;
        double sz = (z > r * 0.25) ? r / z : 4.0;
        if ( sz > G.areaRef )
            w = (float)((G.areaRef / sz) * (G.areaRef / sz));
    }
    _glowW = w;
    _glowPremul = premul ? 1.0f : 0.0f;
}

void GFXEngine::GlowSetUniforms()
{
    Glext::GLUniform1f(G.replayW, _glowW);
    Glext::GLUniform1f(G.replayPremul, _glowPremul);
    Glext::GLUniform1f(G.replayHot, G.hot);
}

void GFXEngine::GlowCollect(TRenderNode *node)
{
    if ( !node )
        return;
    // the map-border energy curtain (FALLOFF without FOG): it would bloom a third of the sky
    if ( (node->Flags & RFLAGS_FALLOFF) && !(node->Flags & RFLAGS_FOG) )
        return;
    if ( node->Flags & RFLAGS_SKY )
        return;
    _glowNodes.push_back(node);
}

void GFXEngine::GlowApply()
{
    if ( _glowNodes.empty() && _hdFx.empty() && _hdTrails.empty() )
        return;
    GLint prevFb = 0, vp[4];
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFb);
    glGetIntegerv(GL_VIEWPORT, vp);
    const int w = vp[2], h = vp[3];
    if ( w < 8 || h < 8 || !GlowEnsure(w, h) )
    {
        ypa_log_out("GLOW: setup failed, glow off\n");
        G.broken = true;
        _glowNodes.clear();
        Glext::GLBindFramebuffer(GL_FRAMEBUFFER, prevFb);
        SetRenderStates(2);
        return;
    }

    // 1. the mask gets the frame's depth, its colour cleared
    while ( glGetError() != GL_NO_ERROR ) {}
    Glext::GLBindFramebuffer(GL_READ_FRAMEBUFFER, prevFb);
    Glext::GLBindFramebuffer(GL_DRAW_FRAMEBUFFER, G.maskFbo);
    if ( G.depthOk )
    {
        pBlit(vp[0], vp[1], vp[0] + w, vp[1] + h, 0, 0, w, h, GL_DEPTH_BUFFER_BIT, GL_NEAREST);
        if ( glGetError() != GL_NO_ERROR )
        {
            if ( G.depthFmt == GL_DEPTH_COMPONENT24 )
            {
                ypa_log_out("GLOW: depth blit refused with D24, trying D24S8\n");
                G.depthFmt = GL_DEPTH24_STENCIL8;
                G.w = 0; // rebuilt next frame
            }
            else
            {
                ypa_log_out("GLOW: depth blit refused; mask without occlusion\n");
                G.depthOk = false;
            }
        }
    }
    Glext::GLBindFramebuffer(GL_FRAMEBUFFER, G.maskFbo);
    glViewport(0, 0, w, h);
    glClearColor(0, 0, 0, 0);
    if ( G.depthOk )
        glClear(GL_COLOR_BUFFER_BIT);
    else
    {
        glDepthMask(GL_TRUE);
        glClearDepth(1.0);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    }
    SetRenderStates(2); // the cache's states again (depth mask, program...)

    // 2. the frame's lights again, into the mask
    _glowReplay = true;
    for (TRenderNode *n : _glowNodes)
        RenderNode(n);
    DrawHdFx(true);
    _glowReplay = false;
    _glowNodes.clear();

    // 3. pyramid: downs, then additive ups to the composed level
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    Glext::GLBindVertexArray(G.vao);
    pActiveTexture(GL_TEXTURE0);
    Glext::GLUseProgram(G.progDown);
    GLuint src = G.maskTex;
    int sw = w, sh = h;
    for (int i = 0; i < G.n; i++)
    {
        Glext::GLBindFramebuffer(GL_FRAMEBUFFER, G.fbo[i]);
        glViewport(0, 0, G.lw[i], G.lh[i]);
        Glext::GLUniform2f(G.downTexel, 1.0 / sw, 1.0 / sh);
        glBindTexture(GL_TEXTURE_2D, src);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        src = G.tex[i];
        sw = G.lw[i];
        sh = G.lh[i];
    }
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_CONSTANT_ALPHA);
    Glext::GLUseProgram(G.progUp);
    for (int i = G.n - 1; i > G.compose; i--)
    {
        const bool last = (i - 1 == G.compose);
        pBlendColor(0, 0, 0, last ? G.keep : 1.0f);
        Glext::GLUniform1f(G.upBoost, last ? G.boost : G.wide);
        Glext::GLBindFramebuffer(GL_FRAMEBUFFER, G.fbo[i - 1]);
        glViewport(0, 0, G.lw[i - 1], G.lh[i - 1]);
        Glext::GLUniform2f(G.upTexel, 1.0 / G.lw[i], 1.0 / G.lh[i]);
        glBindTexture(GL_TEXTURE_2D, G.tex[i]);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }

    // 4. onto the frame, 'screen' blend (bright areas cannot burn to white)
    Glext::GLBindFramebuffer(GL_FRAMEBUFFER, prevFb);
    glViewport(vp[0], vp[1], vp[2], vp[3]);
    if ( G.view )
    {
        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
    }
    glBlendFunc(GL_ONE_MINUS_DST_COLOR, GL_ONE);
    Glext::GLUseProgram(G.progComp);
    Glext::GLUniform1f(G.compGain, 3.5f * G.gain);
    Glext::GLUniform1f(G.compCap, G.cap);
    glBindTexture(GL_TEXTURE_2D, G.tex[G.compose]);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    // 5. the GL state back to the engine's cache
    glEnable(GL_CULL_FACE);
    Glext::GLBindVertexArray(_globalVao);
    SetRenderStates(2);
}

}
