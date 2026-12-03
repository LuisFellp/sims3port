// SPDX-License-Identifier: GPL-2.0-or-later
// Performance overlay (F3): drawn on the default framebuffer right before each swap, with its own
// program/VAO/texture. All GL state it touches is saved and restored, since IwGL caches GL state.
#include "overlay.h"

#include <SDL.h>

#define GL_GLES_PROTOTYPES 0
#include <GLES3/gl32.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "emu.h"
#include "host.h"
#include "log.h"

namespace s3e {

namespace {
// ---------------------------------------------------------------------------------- 5x7 bitmap font
struct Glyph {
    char c;
    uint8_t rows[7];  // 5 bits per row, MSB = leftmost column
};
const Glyph kFont[] = {
    {'0', {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E}}, {'1', {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E}},
    {'2', {0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F}}, {'3', {0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E}},
    {'4', {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02}}, {'5', {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E}},
    {'6', {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E}}, {'7', {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08}},
    {'8', {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E}}, {'9', {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C}},
    {'A', {0x0E, 0x11, 0x11, 0x11, 0x1F, 0x11, 0x11}}, {'B', {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E}},
    {'C', {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E}}, {'D', {0x1C, 0x12, 0x11, 0x11, 0x11, 0x12, 0x1C}},
    {'E', {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F}}, {'F', {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10}},
    {'G', {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F}}, {'H', {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}},
    {'I', {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E}}, {'J', {0x07, 0x02, 0x02, 0x02, 0x02, 0x12, 0x0C}},
    {'K', {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11}}, {'L', {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F}},
    {'M', {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11}}, {'N', {0x11, 0x11, 0x19, 0x15, 0x13, 0x11, 0x11}},
    {'O', {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}}, {'P', {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10}},
    {'Q', {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D}}, {'R', {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11}},
    {'S', {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E}}, {'T', {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04}},
    {'U', {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}}, {'V', {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04}},
    {'W', {0x11, 0x11, 0x11, 0x15, 0x15, 0x15, 0x0A}}, {'X', {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11}},
    {'Y', {0x11, 0x11, 0x11, 0x0A, 0x04, 0x04, 0x04}}, {'Z', {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F}},
    {'.', {0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C}}, {':', {0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x0C, 0x00}},
    {'/', {0x00, 0x01, 0x02, 0x04, 0x08, 0x10, 0x00}}, {'%', {0x18, 0x19, 0x02, 0x04, 0x08, 0x13, 0x03}},
    {'-', {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00}}, {'+', {0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00}},
    {'=', {0x00, 0x00, 0x1F, 0x00, 0x1F, 0x00, 0x00}}, {'(', {0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02}},
    {')', {0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08}}, {'|', {0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04}},
};

const uint8_t* GlyphRows(char c) {
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 32);
    for (const auto& g : kFont)
        if (g.c == c) return g.rows;
    return nullptr;  // space / unknown -> blank
}

constexpr int kScale = 2, kCharW = 6, kCharH = 9, kPad = 6;

// ------------------------------------------------------------------------------------------- GL
template <typename T>
T Fn(const char* name) {
    return reinterpret_cast<T>(SDL_GL_GetProcAddress(name));
}

struct Gl {
    PFNGLGETINTEGERVPROC GetIntegerv;
    PFNGLISENABLEDPROC IsEnabled;
    PFNGLENABLEPROC Enable;
    PFNGLDISABLEPROC Disable;
    PFNGLUSEPROGRAMPROC UseProgram;
    PFNGLBINDVERTEXARRAYPROC BindVertexArray;
    PFNGLGENVERTEXARRAYSPROC GenVertexArrays;
    PFNGLBINDBUFFERPROC BindBuffer;
    PFNGLGENBUFFERSPROC GenBuffers;
    PFNGLBUFFERDATAPROC BufferData;
    PFNGLACTIVETEXTUREPROC ActiveTexture;
    PFNGLBINDTEXTUREPROC BindTexture;
    PFNGLGENTEXTURESPROC GenTextures;
    PFNGLTEXIMAGE2DPROC TexImage2D;
    PFNGLTEXPARAMETERIPROC TexParameteri;
    PFNGLPIXELSTOREIPROC PixelStorei;
    PFNGLBLENDFUNCSEPARATEPROC BlendFuncSeparate;
    PFNGLBLENDEQUATIONSEPARATEPROC BlendEquationSeparate;
    PFNGLVIEWPORTPROC Viewport;
    PFNGLCOLORMASKPROC ColorMask;
    PFNGLDEPTHMASKPROC DepthMask;
    PFNGLGETBOOLEANVPROC GetBooleanv;
    PFNGLBINDFRAMEBUFFERPROC BindFramebuffer;
    PFNGLCREATESHADERPROC CreateShader;
    PFNGLSHADERSOURCEPROC ShaderSource;
    PFNGLCOMPILESHADERPROC CompileShader;
    PFNGLCREATEPROGRAMPROC CreateProgram;
    PFNGLATTACHSHADERPROC AttachShader;
    PFNGLBINDATTRIBLOCATIONPROC BindAttribLocation;
    PFNGLLINKPROGRAMPROC LinkProgram;
    PFNGLGETUNIFORMLOCATIONPROC GetUniformLocation;
    PFNGLUNIFORM1IPROC Uniform1i;
    PFNGLUNIFORM4FPROC Uniform4f;
    PFNGLENABLEVERTEXATTRIBARRAYPROC EnableVertexAttribArray;
    PFNGLVERTEXATTRIBPOINTERPROC VertexAttribPointer;
    PFNGLDRAWARRAYSPROC DrawArrays;
    PFNGLGETPROGRAMIVPROC GetProgramiv;
};
Gl gl;
bool g_ready = false, g_failed = false, g_visible = true;
GLuint g_prog = 0, g_vao = 0, g_vbo = 0, g_tex = 0;
GLint g_u_rect = -1, g_u_tex = -1;
int g_tex_w = 0, g_tex_h = 0;

const char* kVs =
    "#version 300 es\n"
    "layout(location=0) in vec2 a_pos;\n"
    "uniform vec4 u_rect;\n"  // x, y, w, h in NDC
    "out vec2 v_uv;\n"
    "void main(){ v_uv = vec2(a_pos.x, 1.0 - a_pos.y);\n"
    "  gl_Position = vec4(u_rect.xy + a_pos * u_rect.zw, 0.0, 1.0); }\n";
const char* kFs =
    "#version 300 es\n"
    "precision mediump float;\n"
    "in vec2 v_uv; uniform sampler2D u_tex; out vec4 o;\n"
    "void main(){ o = texture(u_tex, v_uv); }\n";

bool Init() {
#define LOAD(n) gl.n = Fn<decltype(gl.n)>("gl" #n); if (!gl.n) return false;
    LOAD(GetIntegerv) LOAD(IsEnabled) LOAD(Enable) LOAD(Disable) LOAD(UseProgram) LOAD(BindVertexArray)
    LOAD(GenVertexArrays) LOAD(BindBuffer) LOAD(GenBuffers) LOAD(BufferData) LOAD(ActiveTexture)
    LOAD(BindTexture) LOAD(GenTextures) LOAD(TexImage2D) LOAD(TexParameteri) LOAD(PixelStorei)
    LOAD(BlendFuncSeparate) LOAD(BlendEquationSeparate) LOAD(Viewport) LOAD(ColorMask) LOAD(DepthMask)
    LOAD(GetBooleanv) LOAD(BindFramebuffer) LOAD(CreateShader) LOAD(ShaderSource) LOAD(CompileShader)
    LOAD(CreateProgram) LOAD(AttachShader) LOAD(BindAttribLocation) LOAD(LinkProgram)
    LOAD(GetUniformLocation) LOAD(Uniform1i) LOAD(Uniform4f) LOAD(EnableVertexAttribArray)
    LOAD(VertexAttribPointer) LOAD(DrawArrays) LOAD(GetProgramiv)
#undef LOAD
    GLuint vs = gl.CreateShader(GL_VERTEX_SHADER), fs = gl.CreateShader(GL_FRAGMENT_SHADER);
    gl.ShaderSource(vs, 1, &kVs, nullptr);
    gl.ShaderSource(fs, 1, &kFs, nullptr);
    gl.CompileShader(vs);
    gl.CompileShader(fs);
    g_prog = gl.CreateProgram();
    gl.AttachShader(g_prog, vs);
    gl.AttachShader(g_prog, fs);
    gl.LinkProgram(g_prog);
    GLint ok = 0;
    gl.GetProgramiv(g_prog, GL_LINK_STATUS, &ok);
    if (!ok) return false;
    g_u_rect = gl.GetUniformLocation(g_prog, "u_rect");
    g_u_tex = gl.GetUniformLocation(g_prog, "u_tex");
    gl.GenVertexArrays(1, &g_vao);
    gl.GenBuffers(1, &g_vbo);
    gl.GenTextures(1, &g_tex);
    return true;
}

// Text lines -> RGBA image (translucent black background, white text with a dark shadow).
void Rasterize(const std::vector<std::string>& lines, std::vector<uint8_t>* img, int* w, int* h) {
    size_t cols = 0;
    for (const auto& l : lines) cols = std::max(cols, l.size());
    *w = static_cast<int>(cols) * kCharW * kScale + 2 * kPad;
    *h = static_cast<int>(lines.size()) * kCharH * kScale + 2 * kPad;
    img->assign(static_cast<size_t>(*w) * *h * 4, 0);
    for (size_t i = 0; i < img->size(); i += 4) (*img)[i + 3] = 150;
    auto put = [&](int x, int y, uint8_t v) {
        if (x < 0 || y < 0 || x >= *w || y >= *h) return;
        uint8_t* p = &(*img)[(static_cast<size_t>(y) * *w + x) * 4];
        p[0] = p[1] = p[2] = v;
        p[3] = 255;
    };
    for (size_t li = 0; li < lines.size(); ++li) {
        for (size_t ci = 0; ci < lines[li].size(); ++ci) {
            const uint8_t* rows = GlyphRows(lines[li][ci]);
            if (!rows) continue;
            int ox = kPad + static_cast<int>(ci) * kCharW * kScale, oy = kPad + static_cast<int>(li) * kCharH * kScale;
            for (int r = 0; r < 7; ++r)
                for (int col = 0; col < 5; ++col)
                    if (rows[r] & (0x10 >> col))
                        for (int sy = 0; sy < kScale; ++sy)
                            for (int sx = 0; sx < kScale; ++sx) {
                                put(ox + col * kScale + sx + 1, oy + r * kScale + sy + 1, 0);    // shadow
                                put(ox + col * kScale + sx, oy + r * kScale + sy, 255);
                            }
        }
    }
}

// ------------------------------------------------------------------------------------------- stats
struct Stats {
    uint64_t window_start = 0, frames = 0, frame_max_ns = 0, last_frame = 0;
    uint64_t hle_ns0 = 0, calls0 = 0, draws0 = 0, gl_ns0 = 0, wait_ns0 = 0;
    std::vector<std::string> lines = {"PERF: MEASURING..."};
    bool dirty = true;
} g_st;

uint64_t DrawCalls(Emu& emu) {
    static std::vector<uint32_t> idx;
    if (idx.empty()) {
        const auto& imps = emu.Imports();
        for (uint32_t i = 0; i < imps.size(); ++i)
            if (imps[i].name == "glDrawArrays" || imps[i].name == "glDrawElements") idx.push_back(i);
    }
    uint64_t n = 0;
    for (uint32_t i : idx) n += emu.Imports()[i].calls;
    return n;
}

// Host time split: GL passthrough (gl*), waiting (eglSwapBuffers = vsync/GPU, s3eDeviceYield* = sleep).
void HostSplit(Emu& emu, uint64_t* gl_ns, uint64_t* wait_ns) {
    *gl_ns = *wait_ns = 0;
    for (const auto& i : emu.Imports()) {
        if (i.name == "eglSwapBuffers" || i.name.rfind("s3eDeviceYield", 0) == 0) *wait_ns += i.ns;
        else if (i.name.rfind("gl", 0) == 0) *gl_ns += i.ns;
    }
}

void UpdateStats(Emu& emu) {
    uint64_t now = NowNs();
    if (g_st.last_frame) g_st.frame_max_ns = std::max(g_st.frame_max_ns, now - g_st.last_frame);
    g_st.last_frame = now;
    g_st.frames++;
    if (!g_st.window_start) {
        g_st.window_start = now;
        g_st.hle_ns0 = emu.HleNs();
        g_st.calls0 = emu.HleCalls();
        g_st.draws0 = DrawCalls(emu);
        HostSplit(emu, &g_st.gl_ns0, &g_st.wait_ns0);
        return;
    }
    uint64_t span = now - g_st.window_start;
    if (span < 500000000ull) return;  // refresh twice a second
    double secs = span / 1e9, fps = g_st.frames / secs;
    uint64_t gl_ns, wait_ns;
    HostSplit(emu, &gl_ns, &wait_ns);
    double host = static_cast<double>(emu.HleNs() - g_st.hle_ns0) / span * 100.0;
    double glp = static_cast<double>(gl_ns - g_st.gl_ns0) / span * 100.0;
    double waitp = static_cast<double>(wait_ns - g_st.wait_ns0) / span * 100.0;
    double hle = std::max(0.0, host - glp - waitp);
    double calls = static_cast<double>(emu.HleCalls() - g_st.calls0) / g_st.frames;
    double draws = static_cast<double>(DrawCalls(emu) - g_st.draws0) / g_st.frames;
    char buf[4][96];
    std::snprintf(buf[0], sizeof buf[0], "FPS %.1f  FRAME %.1f MS (MAX %.1f)", fps, 1000.0 / fps,
                  g_st.frame_max_ns / 1e6);
    std::snprintf(buf[1], sizeof buf[1], "ARM %.0f%%  GL %.0f%%  HLE %.0f%%  WAIT %.0f%%",
                  std::max(0.0, 100.0 - host), glp, hle, waitp);
    std::snprintf(buf[2], sizeof buf[2], "HLE CALLS/FRAME %.0f  DRAWS/FRAME %.0f", calls, draws);
    std::snprintf(buf[3], sizeof buf[3], "SURFACE %dX%d  F3 = HIDE", SurfaceWidth(), SurfaceHeight());
    g_st.lines.assign(std::begin(buf), std::end(buf));
    g_st.dirty = true;
    g_st.window_start = now;
    g_st.frames = 0;
    g_st.frame_max_ns = 0;
    g_st.hle_ns0 = emu.HleNs();
    g_st.calls0 = emu.HleCalls();
    g_st.draws0 = DrawCalls(emu);
    g_st.gl_ns0 = gl_ns;
    g_st.wait_ns0 = wait_ns;
}
}  // namespace

void OverlayToggle() {
    g_visible = !g_visible;
    LOGI("overlay", "performance overlay %s", g_visible ? "on" : "off");
}

void OverlayDraw(Emu& emu, int drawable_w, int drawable_h) {
    UpdateStats(emu);
    if (!g_visible || g_failed) return;
    if (!g_ready) {
        if (!Init()) {
            g_failed = true;
            LOGW("overlay", "init failed; overlay disabled");
            return;
        }
        g_ready = true;
    }
    // ---- save state
    GLint prog, vao, abuf, active_tex, tex0, fb, vp[4], unpack, bsrc_rgb, bdst_rgb, bsrc_a, bdst_a, beq_rgb, beq_a;
    GLboolean cmask[4], dmask;
    gl.GetIntegerv(GL_CURRENT_PROGRAM, &prog);
    gl.GetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
    gl.GetIntegerv(GL_ARRAY_BUFFER_BINDING, &abuf);
    gl.GetIntegerv(GL_ACTIVE_TEXTURE, &active_tex);
    gl.ActiveTexture(GL_TEXTURE0);
    gl.GetIntegerv(GL_TEXTURE_BINDING_2D, &tex0);
    gl.GetIntegerv(GL_FRAMEBUFFER_BINDING, &fb);
    gl.GetIntegerv(GL_VIEWPORT, vp);
    gl.GetIntegerv(GL_UNPACK_ALIGNMENT, &unpack);
    gl.GetIntegerv(GL_BLEND_SRC_RGB, &bsrc_rgb);
    gl.GetIntegerv(GL_BLEND_DST_RGB, &bdst_rgb);
    gl.GetIntegerv(GL_BLEND_SRC_ALPHA, &bsrc_a);
    gl.GetIntegerv(GL_BLEND_DST_ALPHA, &bdst_a);
    gl.GetIntegerv(GL_BLEND_EQUATION_RGB, &beq_rgb);
    gl.GetIntegerv(GL_BLEND_EQUATION_ALPHA, &beq_a);
    gl.GetBooleanv(GL_COLOR_WRITEMASK, cmask);
    gl.GetBooleanv(GL_DEPTH_WRITEMASK, &dmask);
    const GLenum caps[] = {GL_BLEND, GL_DEPTH_TEST, GL_CULL_FACE, GL_SCISSOR_TEST, GL_STENCIL_TEST};
    GLboolean was[5];
    for (int i = 0; i < 5; ++i) was[i] = gl.IsEnabled(caps[i]);

    // ---- draw
    gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
    gl.Viewport(0, 0, drawable_w, drawable_h);
    for (int i = 1; i < 5; ++i) gl.Disable(caps[i]);
    gl.Enable(GL_BLEND);
    gl.BlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
    gl.BlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    gl.ColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    gl.DepthMask(GL_FALSE);
    gl.BindTexture(GL_TEXTURE_2D, g_tex);
    if (g_st.dirty) {
        std::vector<uint8_t> img;
        Rasterize(g_st.lines, &img, &g_tex_w, &g_tex_h);
        gl.PixelStorei(GL_UNPACK_ALIGNMENT, 1);
        gl.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, g_tex_w, g_tex_h, 0, GL_RGBA, GL_UNSIGNED_BYTE, img.data());
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        g_st.dirty = false;
    }
    gl.UseProgram(g_prog);
    gl.BindVertexArray(g_vao);
    gl.BindBuffer(GL_ARRAY_BUFFER, g_vbo);
    static const float quad[] = {0, 0, 1, 0, 0, 1, 1, 1};
    gl.BufferData(GL_ARRAY_BUFFER, sizeof quad, quad, GL_STATIC_DRAW);
    gl.EnableVertexAttribArray(0);
    gl.VertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    // Top-left corner, 1:1 pixels.
    float w = 2.0f * g_tex_w / drawable_w, h = 2.0f * g_tex_h / drawable_h;
    gl.Uniform4f(g_u_rect, -1.0f + 8.0f / drawable_w, 1.0f - h - 8.0f / drawable_h, w, h);
    gl.Uniform1i(g_u_tex, 0);
    gl.DrawArrays(GL_TRIANGLE_STRIP, 0, 4);

    // ---- restore
    gl.BindVertexArray(static_cast<GLuint>(vao));
    gl.BindBuffer(GL_ARRAY_BUFFER, static_cast<GLuint>(abuf));
    gl.UseProgram(static_cast<GLuint>(prog));
    gl.BindTexture(GL_TEXTURE_2D, static_cast<GLuint>(tex0));
    gl.ActiveTexture(static_cast<GLenum>(active_tex));
    gl.BindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(fb));
    gl.Viewport(vp[0], vp[1], vp[2], vp[3]);
    gl.PixelStorei(GL_UNPACK_ALIGNMENT, unpack);
    gl.BlendEquationSeparate(static_cast<GLenum>(beq_rgb), static_cast<GLenum>(beq_a));
    gl.BlendFuncSeparate(static_cast<GLenum>(bsrc_rgb), static_cast<GLenum>(bdst_rgb), static_cast<GLenum>(bsrc_a),
                         static_cast<GLenum>(bdst_a));
    gl.ColorMask(cmask[0], cmask[1], cmask[2], cmask[3]);
    gl.DepthMask(dmask);
    for (int i = 0; i < 5; ++i) (was[i] ? gl.Enable : gl.Disable)(caps[i]);
}

}  // namespace s3e
