// SPDX-License-Identifier: GPL-2.0-or-later
// Performance overlay (F3): drawn on the default framebuffer right before each swap, with its own
// program/VAO/texture. All GL state it touches is saved and restored, since IwGL caches GL state.
#include "overlay.h"

#include <SDL.h>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>

#define GL_GLES_PROTOTYPES 0
#include <GLES3/gl32.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <cstring>
#include <string>
#include <vector>

#include "emu.h"
#include "host.h"
#include "log.h"
#include "perf.h"

namespace s3e {

double g_perf[kPfCount];
int g_perf_sound_channels = 0;
int g_perf_music = 0;
int g_perf_audio_peak = 0;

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
    {'_', {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1F}}, {',', {0x00, 0x00, 0x00, 0x00, 0x0C, 0x04, 0x08}},
    {'>', {0x08, 0x04, 0x02, 0x01, 0x02, 0x04, 0x08}}, {'<', {0x02, 0x04, 0x08, 0x10, 0x08, 0x04, 0x02}},
    {'[', {0x0E, 0x08, 0x08, 0x08, 0x08, 0x08, 0x0E}}, {']', {0x0E, 0x02, 0x02, 0x02, 0x02, 0x02, 0x0E}},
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
bool g_ready = false, g_failed = false, g_visible = false;  // hidden until F3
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
constexpr int kGraphH = 60;
// Frame-time graph under the text: one bar per frame (ms), green <= 16.7, yellow <= 33.3, red above.
// Guide lines at 16.7 ms and 33.3 ms; the bar scale tops out at 50 ms.
// Inline colour codes in overlay strings (not drawn). kBarRow as a whole line = stacked time bar.
const uint8_t kPalette[][3] = {
    {0, 0, 0},        // 0x00 unused
    {235, 235, 235},  // 0x01 white (values)
    {150, 160, 175},  // 0x02 grey (labels)
    {90, 220, 120},   // 0x03 green
    {245, 210, 70},   // 0x04 yellow
    {255, 90, 80},    // 0x05 red
    {80, 200, 255},   // 0x06 cyan (section titles)
    {255, 160, 60},   // 0x07 orange
};
const uint8_t kCatColor[][3] = {
    {90, 150, 255},   // 0x10 ARM
    {110, 220, 110},  // 0x11 GL
    {255, 160, 60},   // 0x12 FLOAT
    {220, 110, 220},  // 0x13 FILE
    {240, 220, 90},   // 0x14 HLE
    {120, 125, 135},  // 0x15 WAIT
};
const char kBarRow = '\x1f';
std::vector<float> g_bar;         // ARM, GL, FLOAT, FILE, HLE, WAIT in percent (displayed)
std::vector<float> g_bar_target;  // latest measurement

bool ColorOf(char ch, uint8_t rgb[3]) {
    auto c = static_cast<unsigned char>(ch);
    if (c >= 1 && c <= 7) { std::memcpy(rgb, kPalette[c], 3); return true; }
    if (c >= 0x10 && c <= 0x15) { std::memcpy(rgb, kCatColor[c - 0x10], 3); return true; }
    return false;
}
size_t VisibleLen(const std::string& l) {
    size_t n = 0;
    uint8_t tmp[3];
    for (char ch : l) n += !ColorOf(ch, tmp);
    return n;
}

void Rasterize(const std::vector<std::string>& lines, const std::vector<float>& graph, std::vector<uint8_t>* img,
               int* w, int* h) {
    size_t cols = 0;
    for (const auto& l : lines) cols = std::max(cols, VisibleLen(l));
    // Width never shrinks while the line count stays the same: animated numbers change length every frame
    // and the panel would otherwise jitter.
    static size_t s_cols = 0, s_rows = 0;
    if (lines.size() != s_rows) s_cols = 0, s_rows = lines.size();
    cols = s_cols = std::max(s_cols, cols);
    *w = std::max(static_cast<int>(cols) * kCharW * kScale, static_cast<int>(graph.size()) * 2) + 2 * kPad;
    int text_h = static_cast<int>(lines.size()) * kCharH * kScale;
    *h = text_h + 2 * kPad + (graph.empty() ? 0 : kGraphH + kPad);
    static std::vector<uint8_t> s_bg;
    static int s_bw = 0, s_bh = 0;
    const bool cached = s_bw == *w && s_bh == *h;
    if (cached) *img = s_bg;
    else img->assign(static_cast<size_t>(*w) * *h * 4, 0);
    // Panel: dark blue-grey, translucent, rounded corners (radius 6), 1 px lighter border.
    const int rad = 6;
    for (int y = 0; !cached && y < *h; ++y)
        for (int x = 0; x < *w; ++x) {
            int dx = std::max({rad - x, x - (*w - 1 - rad), 0}), dy = std::max({rad - y, y - (*h - 1 - rad), 0});
            int d2 = dx * dx + dy * dy;
            if (d2 > rad * rad) continue;
            uint8_t* p = &(*img)[(static_cast<size_t>(y) * *w + x) * 4];
            bool border = x == 0 || y == 0 || x == *w - 1 || y == *h - 1 || d2 > (rad - 1) * (rad - 1);
            p[0] = border ? 90 : 14;
            p[1] = border ? 110 : 18;
            p[2] = border ? 140 : 28;
            p[3] = border ? 235 : 215;
        }
    if (!cached) {
        s_bg = *img;
        s_bw = *w;
        s_bh = *h;
    }
    auto rgba = [&](int x, int y, const uint8_t* c, uint8_t a = 255) {
        if (x < 0 || y < 0 || x >= *w || y >= *h) return;
        uint8_t* p = &(*img)[(static_cast<size_t>(y) * *w + x) * 4];
        p[0] = c[0]; p[1] = c[1]; p[2] = c[2]; p[3] = a;
    };
    const uint8_t black[3] = {0, 0, 0};
    for (size_t li = 0; li < lines.size(); ++li) {
        int oy = kPad + static_cast<int>(li) * kCharH * kScale;
        if (lines[li].size() == 1 && lines[li][0] == kBarRow) {  // stacked bar of the time split
            int bw = *w - 2 * kPad, x = kPad, bh = kCharH * kScale - 6;
            for (size_t k = 0; k < g_bar.size() && k < 6; ++k) {
                int seg = static_cast<int>(bw * std::clamp(g_bar[k], 0.0f, 100.0f) / 100.0f + 0.5f);
                for (int yy = 0; yy < bh; ++yy)
                    for (int xx = 0; xx < seg && x + xx < kPad + bw; ++xx) rgba(x + xx, oy + 2 + yy, kCatColor[k]);
                x += seg;
            }
            continue;
        }
        uint8_t cur[3];
        std::memcpy(cur, kPalette[1], 3);
        int col_i = 0;
        for (char ch : lines[li]) {
            if (ColorOf(ch, cur)) continue;
            const uint8_t* rows = GlyphRows(ch);
            int ox = kPad + col_i * kCharW * kScale;
            ++col_i;
            if (!rows) continue;
            for (int r = 0; r < 7; ++r)
                for (int c = 0; c < 5; ++c)
                    if (rows[r] & (0x10 >> c))
                        for (int sy = 0; sy < kScale; ++sy)
                            for (int sx = 0; sx < kScale; ++sx) {
                                rgba(ox + c * kScale + sx + 1, oy + r * kScale + sy + 1, black);  // shadow
                                rgba(ox + c * kScale + sx, oy + r * kScale + sy, cur);
                            }
        }
    }
    if (graph.empty()) return;
    int gy0 = kPad + text_h + kPad, gx0 = kPad;
    for (size_t i = 0; i < graph.size(); ++i) {
        float ms = graph[i];
        int bh = std::min(kGraphH, static_cast<int>(ms / 50.0f * kGraphH + 0.5f));
        const uint8_t* c = ms <= 17.5f ? kPalette[3] : ms <= 34.0f ? kPalette[4] : kPalette[5];
        for (int y = 0; y < bh; ++y)
            for (int dx = 0; dx < 2; ++dx) rgba(gx0 + static_cast<int>(i) * 2 + dx, gy0 + kGraphH - 1 - y, c);
    }
    for (float guide : {16.7f, 33.3f}) {
        int y = gy0 + kGraphH - 1 - static_cast<int>(guide / 50.0f * kGraphH);
        for (int x = gx0; x < *w - kPad; x += 3) rgba(x, y, kPalette[2]);
    }
}

// ------------------------------------------------------------------------------------------- stats
// Mode (F3 cycles): 2 = full, 1 = compact (first two lines), 0 = hidden.
int g_mode = 0;  // 0 hidden (default), 1 compact, 2 full; F3: hidden -> full -> compact -> hidden

struct Stats {
    uint64_t window_start = 0, frames = 0, last_frame = 0, start_ns = 0, total_frames = 0;
    uint64_t hle_ns0 = 0, calls0 = 0;
    std::vector<uint64_t> imp_ns0, imp_calls0;  // per-import counters at the window start
    std::vector<float> win_ms;                  // frame times in this window
    std::vector<float> graph;                   // last kGraphN frame times
    std::vector<std::string> lines = {"PERF: MEASURING..."};
    bool dirty = true;
    FILE* csv = nullptr;
    uint64_t cpu0 = 0;  // process CPU time (100 ns units) at the window start
} g_st;
constexpr size_t kGraphN = 240;

uint64_t ProcessCpu100ns() {
    FILETIME c, e, k, u;
    if (!GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u)) return 0;
    return (static_cast<uint64_t>(k.dwHighDateTime) << 32 | k.dwLowDateTime) +
           (static_cast<uint64_t>(u.dwHighDateTime) << 32 | u.dwLowDateTime);
}

double WorkingSetMb() {
    PROCESS_MEMORY_COUNTERS pmc{};
    if (!K32GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof pmc)) return 0;
    return pmc.WorkingSetSize / (1024.0 * 1024.0);
}

enum Cat { kCatGl, kCatWait, kCatFloat, kCatFile, kCatOther };
Cat Category(const std::string& n) {
    if (n == "eglSwapBuffers" || n.rfind("s3eDeviceYield", 0) == 0) return kCatWait;
    if (n.rfind("gl", 0) == 0) return kCatGl;
    if (n.rfind("__aeabi_", 0) == 0) return kCatFloat;
    if (n.rfind("s3eFile", 0) == 0 || n.rfind("s3eCompression", 0) == 0) return kCatFile;
    return kCatOther;
}

void Snapshot(Emu& emu) {
    const auto& imps = emu.Imports();
    g_st.imp_ns0.resize(imps.size());
    g_st.imp_calls0.resize(imps.size());
    for (size_t i = 0; i < imps.size(); ++i) {
        g_st.imp_ns0[i] = imps[i].ns;
        g_st.imp_calls0[i] = imps[i].calls;
    }
    g_st.hle_ns0 = emu.HleNs();
    g_st.calls0 = emu.HleCalls();
    g_st.cpu0 = ProcessCpu100ns();
}

std::string Short(const std::string& n, size_t max) { return n.size() <= max ? n : n.substr(0, max); }

const char* FrameCapText() {
    static char buf[16];
    const char* e = std::getenv("S3E_FPS");
    int cap = e ? std::atoi(e) : 60;
    if (cap > 0) std::snprintf(buf, sizeof buf, "%d FPS", cap);
    else std::snprintf(buf, sizeof buf, "OFF");
    return buf;
}

uint64_t ImportCalls(Emu& emu, std::initializer_list<const char*> names) {
    uint64_t n = 0;
    for (const auto& imp : emu.Imports())
        for (const char* nm : names)
            if (imp.name == nm) n += imp.calls;
    return n;
}

double GuestMappedMb(Emu& emu) {
    uint64_t t = 0;
    for (const auto& r : emu.Regions()) t += r.second;
    return t / (1024.0 * 1024.0);
}

// ---- smooth display: numbers glide to each new measurement instead of jumping (display only; the
// measurement window and the CSV are unchanged). Lines are split into a text skeleton and numbers; if a
// new line has the same skeleton the numbers are eased toward the new values every frame, otherwise
// (e.g. another function name in a top list) the line is replaced at once.
struct AnimNum {
    double shown = 0, target = 0;
    int decimals = 0;
};
struct AnimLine {
    std::string skeleton;  // numbers replaced by kNumMark
    std::vector<AnimNum> nums;
};
constexpr char kNumMark = '\x1e';
std::vector<AnimLine> g_anim;
uint64_t g_anim_last = 0;

AnimLine Tokenize(const std::string& l) {
    AnimLine a;
    for (size_t i = 0; i < l.size();) {
        unsigned char c = static_cast<unsigned char>(l[i]);
        unsigned char prev = i ? static_cast<unsigned char>(l[i - 1]) : ' ';
        bool start = std::isdigit(c) && !std::isalnum(prev) && prev != '.';
        if (!start) {
            a.skeleton += l[i++];
            continue;
        }
        size_t j = i;
        while (j < l.size() && std::isdigit(static_cast<unsigned char>(l[j]))) ++j;
        int dec = 0;
        if (j + 1 < l.size() && l[j] == '.' && std::isdigit(static_cast<unsigned char>(l[j + 1]))) {
            size_t k = ++j;
            while (j < l.size() && std::isdigit(static_cast<unsigned char>(l[j]))) ++j;
            dec = static_cast<int>(j - k);
        }
        double v = std::strtod(l.substr(i, j - i).c_str(), nullptr);
        a.nums.push_back({v, v, dec});
        a.skeleton += kNumMark;
        i = j;
    }
    return a;
}

void AnimSetTarget(const std::vector<std::string>& lines) {
    g_anim.resize(lines.size());
    for (size_t i = 0; i < lines.size(); ++i) {
        AnimLine t = Tokenize(lines[i]);
        AnimLine& cur = g_anim[i];
        if (cur.skeleton == t.skeleton && cur.nums.size() == t.nums.size()) {
            for (size_t k = 0; k < t.nums.size(); ++k) {
                cur.nums[k].target = t.nums[k].target;
                cur.nums[k].decimals = t.nums[k].decimals;
            }
        } else {
            cur = t;
        }
    }
}

// Advance the easing (time constant ~0.15 s) and rebuild the displayed lines.
void AnimStep(uint64_t now) {
    double dt = g_anim_last ? (now - g_anim_last) / 1e9 : 0.0;
    g_anim_last = now;
    const double k = 1.0 - std::exp(-dt / 0.15);
    std::vector<std::string> out;
    out.reserve(g_anim.size());
    char b[48];
    for (auto& a : g_anim) {
        std::string l;
        size_t n = 0;
        for (char c : a.skeleton) {
            if (c != kNumMark) {
                l += c;
                continue;
            }
            AnimNum& x = a.nums[n++];
            x.shown += (x.target - x.shown) * k;
            if (std::fabs(x.target - x.shown) < 0.5 * std::pow(10.0, -x.decimals)) x.shown = x.target;
            std::snprintf(b, sizeof b, "%.*f", x.decimals, x.shown);
            l += b;
        }
        out.push_back(std::move(l));
    }
    if (!out.empty()) g_st.lines = std::move(out);
    g_bar.resize(g_bar_target.size());
    for (size_t i = 0; i < g_bar.size(); ++i) g_bar[i] += (g_bar_target[i] - g_bar[i]) * static_cast<float>(k);
    g_st.dirty = true;
}

void UpdateStats(Emu& emu) {
    static double perf0[kPfCount];
    static uint64_t tex0 = 0;
    uint64_t now = NowNs();
    if (g_st.last_frame) {
        float ms = static_cast<float>((now - g_st.last_frame) / 1e6);
        g_st.win_ms.push_back(ms);
        g_st.graph.push_back(ms);
        if (g_st.graph.size() > kGraphN) g_st.graph.erase(g_st.graph.begin());
    }
    g_st.last_frame = now;
    g_st.frames++;
    g_st.total_frames++;
    auto tex_uploads = [&] {
        return ImportCalls(emu, {"glTexImage2D", "glTexSubImage2D", "glCompressedTexImage2D",
                                 "glCompressedTexSubImage2D", "glTexImage3D", "glTexSubImage3D"});
    };
    if (!g_st.window_start) {
        g_st.window_start = g_st.start_ns = now;
        Snapshot(emu);
        std::copy(std::begin(g_perf), std::end(g_perf), perf0);
        tex0 = tex_uploads();
        if (const char* p = std::getenv("S3E_PERF_LOG")) {
            g_st.csv = std::fopen(p, "w");
            if (g_st.csv)
                std::fprintf(g_st.csv,
                             "t_s,frame,fps,frame_avg_ms,frame_max_ms,frame_p99_ms,arm_pct,gl_pct,float_pct,file_pct,"
                             "hle_pct,wait_pct,exits_per_s,draws_per_frame,gl_calls_per_frame,indices_per_frame,"
                             "tex_uploads_per_s,yields_per_frame,yield_ms_req_per_frame,yield_zero_pct,timers_per_s,"
                             "guest_calls_per_s,file_reads_per_s,file_kb_per_s,file_opens_per_s,sfx_channels,music,"
                             "audio_peak,cpu_pct,ws_mb,guest_mb,top1,top1_ms_s,top2,top2_ms_s,top3,top3_ms_s,"
                             "present_ms,swap_ms,cap_ms\n");
        }
        return;
    }
    uint64_t span = now - g_st.window_start;
    if (span < 500000000ull) return;  // refresh twice a second
    const double secs = span / 1e9, fps = g_st.frames / secs, fr = static_cast<double>(g_st.frames);
    double d[kPfCount];
    for (int k = 0; k < kPfCount; ++k) d[k] = g_perf[k] - perf0[k];
    uint64_t tex = tex_uploads();
    double tex_s = (tex - tex0) / secs;

    // Frame-time stats.
    std::vector<float> sorted = g_st.win_ms;
    std::sort(sorted.begin(), sorted.end());
    float fmax = sorted.empty() ? 0 : sorted.back();
    float p99 = sorted.empty() ? 0 : sorted[std::min(sorted.size() - 1, sorted.size() * 99 / 100)];
    float fmin = sorted.empty() ? 0 : sorted.front();

    // Per-import deltas.
    const auto& imps = emu.Imports();
    double cat_ns[5] = {};
    uint64_t draws = 0, gl_calls = 0;
    struct Top { size_t i; uint64_t ns, calls; };
    std::vector<Top> tops;
    for (size_t i = 0; i < imps.size(); ++i) {
        uint64_t dns = imps[i].ns - (i < g_st.imp_ns0.size() ? g_st.imp_ns0[i] : 0);
        uint64_t dc = imps[i].calls - (i < g_st.imp_calls0.size() ? g_st.imp_calls0[i] : 0);
        if (!dc) continue;
        Cat cat = Category(imps[i].name);
        cat_ns[cat] += static_cast<double>(dns);
        if (cat == kCatGl) gl_calls += dc;
        if (imps[i].name == "glDrawArrays" || imps[i].name == "glDrawElements") draws += dc;
        tops.push_back({i, dns, dc});
    }
    double host = static_cast<double>(emu.HleNs() - g_st.hle_ns0) / span * 100.0;
    double pct[5];
    for (int k = 0; k < 5; ++k) pct[k] = cat_ns[k] / span * 100.0;
    double arm = std::max(0.0, 100.0 - host);
    double exits = static_cast<double>(emu.HleCalls() - g_st.calls0) / secs;
    double cpu = static_cast<double>(ProcessCpu100ns() - g_st.cpu0) * 100.0 / (span / 100.0);
    double ws = WorkingSetMb(), gmb = GuestMappedMb(emu);
    double up = (now - g_st.start_ns) / 1e9;
    double ms_frame = 1000.0 / fps;
    double yields_f = d[kPfYields] / fr, yreq_f = d[kPfYieldMsReq] / fr;
    double yzero = d[kPfYields] > 0 ? 100.0 * d[kPfYieldZero] / d[kPfYields] : 0;
    const char* music = g_perf_music == 2 ? "PLAYING" : g_perf_music == 1 ? "DECODING" : "OFF";

    // Colour codes (see kPalette / kCatColor).
#define CW "\x01"
#define CL "\x02"
#define CT "\x06"
    auto sev = [](double v, double good, double bad) -> const char* {  // green / yellow / red
        bool higher_better = good > bad;
        if (higher_better ? v >= good : v <= good) return "\x03";
        if (higher_better ? v >= bad : v <= bad) return "\x04";
        return "\x05";
    };
    g_bar_target = {static_cast<float>(arm), static_cast<float>(pct[kCatGl]), static_cast<float>(pct[kCatFloat]),
             static_cast<float>(pct[kCatFile]), static_cast<float>(pct[kCatOther]), static_cast<float>(pct[kCatWait])};
    std::vector<std::string> L;
    char b[256];
    std::snprintf(b, sizeof b, CL "FPS %s%.1f" CL "  FRAME %s%.1f MS" CL "  MIN " CW "%.1f" CL "  MAX %s%.1f" CL
                  "  P99 %s%.1f", sev(fps, 55, 30), fps, sev(ms_frame, 18, 34), ms_frame, fmin, sev(fmax, 20, 50),
                  fmax, sev(p99, 20, 40), p99);
    L.push_back(b);
    std::snprintf(b, sizeof b, "\x10" "ARM %.0f%%  " "\x11" "GL %.0f%%  " "\x12" "FLOAT %.0f%%  " "\x13" "FILE %.0f%%  "
                  "\x14" "HLE %.0f%%  " "\x15" "WAIT %.0f%%", arm, pct[kCatGl], pct[kCatFloat], pct[kCatFile],
                  pct[kCatOther], pct[kCatWait]);
    L.push_back(b);
    L.push_back(std::string(1, kBarRow));
    if (g_mode == 2) {
        auto msf = [&](double p) { return p / 100.0 * ms_frame; };
        std::snprintf(b, sizeof b, CL "MS/FRAME " "\x10" "ARM %.1f " "\x11" "GL %.1f " "\x12" "FLOAT %.1f " "\x13"
                      "FILE %.1f " "\x14" "HLE %.1f " "\x15" "WAIT %.1f", msf(arm), msf(pct[kCatGl]),
                      msf(pct[kCatFloat]), msf(pct[kCatFile]), msf(pct[kCatOther]), msf(pct[kCatWait]));
        L.push_back(b);
        L.push_back(CT "GAME LOOP");
        std::snprintf(b, sizeof b, CL " YIELDS/FRAME " CW "%.2f" CL "  ASKED SLEEP " CW "%.1f MS/FRAME" CL
                      "  YIELD(0) " CW "%.0f%%", yields_f, yreq_f, yzero);
        L.push_back(b);
        std::snprintf(b, sizeof b, CL " TIMERS/S " CW "%.1f" CL "  HOST->GUEST/S " CW "%.0f" CL "  CPU EXITS/S %s%.0f",
                      d[kPfTimersFired] / secs, d[kPfGuestCalls] / secs, sev(exits, 200000, 1500000), exits);
        L.push_back(b);
        std::snprintf(b, sizeof b, CT "IO   " CL "READS/S " CW "%.0f  " CL "KB/S " CW "%.0f  " CL "OPENS/S " CW "%.1f",
                      d[kPfFileReads] / secs, d[kPfFileBytes] / 1024.0 / secs, d[kPfFileOpens] / secs);
        L.push_back(b);
        std::snprintf(b, sizeof b, CT "GPU  " CL "DRAWS/FRAME " CW "%.0f  " CL "INDICES/FRAME " CW "%.0f  " CL
                      "GL CALLS/FRAME " CW "%.0f  " CL "TEX UPLOADS/S " CW "%.1f",
                      draws / fr, d[kPfIndices] / fr, gl_calls / fr, tex_s);
        L.push_back(b);
        std::snprintf(b, sizeof b, CT "AUDIO " CL "SFX CHANNELS " CW "%d  " CL "MUSIC %s%s  " CL "PEAK " CW "%d",
                      g_perf_sound_channels, g_perf_music == 2 ? "\x03" : g_perf_music == 1 ? "\x04" : "\x05", music,
                      g_perf_audio_peak);
        L.push_back(b);
        std::snprintf(b, sizeof b, CT "PROC " CL "CPU %s%.0f%%" CL " (1 CORE = 100)  RAM " CW "%.0f MB" CL
                      "  GUEST MAPPED " CW "%.0f MB", sev(cpu, 60, 95), cpu, ws, gmb);
        L.push_back(b);
        std::sort(tops.begin(), tops.end(), [](const Top& a, const Top& c) { return a.ns > c.ns; });
        L.push_back(CT "TOP HOST TIME           " CL "MS/S   CALLS/S");
        for (size_t k = 0; k < 6 && k < tops.size(); ++k) {
            Cat cat = Category(imps[tops[k].i].name);
            const char* cc = cat == kCatGl ? "\x11" : cat == kCatWait ? "\x15" : cat == kCatFloat ? "\x12"
                             : cat == kCatFile ? "\x13" : "\x14";
            std::snprintf(b, sizeof b, " %s%-22s " CW "%6.1f %9.0f", cc, Short(imps[tops[k].i].name, 22).c_str(),
                          tops[k].ns / 1e6 / secs, tops[k].calls / secs);
            L.push_back(b);
        }
        std::vector<Top> bycalls = tops;
        std::sort(bycalls.begin(), bycalls.end(), [](const Top& a, const Top& c) { return a.calls > c.calls; });
        L.push_back(CT "TOP HOST CALLS          " CL "CALLS/FRAME");
        for (size_t k = 0; k < 4 && k < bycalls.size(); ++k) {
            std::snprintf(b, sizeof b, " " CW "%-22s %9.1f", Short(imps[bycalls[k].i].name, 22).c_str(),
                          bycalls[k].calls / fr);
            L.push_back(b);
        }
        std::snprintf(b, sizeof b, CL "SURFACE " CW "%dX%d" CL "  UP " CW "%.0f S" CL "  FRAME " CW "%llu" CL
                      "  CAP " CW "%s" CL "  CPU " CW "%s" CL "  F3", SurfaceWidth(), SurfaceHeight(), up,
                      static_cast<unsigned long long>(g_st.total_frames), FrameCapText(), emu.CpuName());
        L.push_back(b);
    }
#undef CW
#undef CL
#undef CT
    AnimSetTarget(L);

    if (g_st.csv) {
        std::sort(tops.begin(), tops.end(), [](const Top& a, const Top& c) { return a.ns > c.ns; });
        std::fprintf(g_st.csv,
                     "%.2f,%llu,%.2f,%.2f,%.2f,%.2f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.0f,%.1f,%.1f,%.0f,%.1f,%.2f,%.2f,"
                     "%.0f,%.1f,%.0f,%.0f,%.0f,%.1f,%d,%d,%d,%.1f,%.1f,%.1f",
                     up, static_cast<unsigned long long>(g_st.total_frames), fps, ms_frame, fmax, p99, arm,
                     pct[kCatGl], pct[kCatFloat], pct[kCatFile], pct[kCatOther], pct[kCatWait], exits, draws / fr,
                     gl_calls / fr, d[kPfIndices] / fr, tex_s, yields_f, yreq_f, yzero, d[kPfTimersFired] / secs,
                     d[kPfGuestCalls] / secs, d[kPfFileReads] / secs, d[kPfFileBytes] / 1024.0 / secs,
                     d[kPfFileOpens] / secs, g_perf_sound_channels, g_perf_music, g_perf_audio_peak, cpu, ws, gmb);
        for (size_t k = 0; k < 3; ++k) {
            if (k < tops.size())
                std::fprintf(g_st.csv, ",%s,%.2f", imps[tops[k].i].name.c_str(), tops[k].ns / 1e6 / secs);
            else
                std::fprintf(g_st.csv, ",,");
        }
        std::fprintf(g_st.csv, ",%.3f,%.3f,%.3f\n", d[kPfPresentNs] / 1e6 / fr, d[kPfSwapNs] / 1e6 / fr,
                     d[kPfCapNs] / 1e6 / fr);
        std::fflush(g_st.csv);
    }

    g_st.window_start = now;
    g_st.frames = 0;
    g_st.win_ms.clear();
    Snapshot(emu);
    std::copy(std::begin(g_perf), std::end(g_perf), perf0);
    tex0 = tex;
}
}  // namespace

// Draw an RGBA texture (uploading `upload` first when given) on the default framebuffer, saving and
// restoring all GL state it touches (the game's IwGL keeps a state cache).
void DrawTex(GLuint tex, const std::vector<uint8_t>* upload, int tw, int th, int x, int y, int drawable_w,
             int drawable_h) {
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
    gl.BindTexture(GL_TEXTURE_2D, tex);
    if (upload) {
        gl.PixelStorei(GL_UNPACK_ALIGNMENT, 1);
        gl.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, tw, th, 0, GL_RGBA, GL_UNSIGNED_BYTE, upload->data());
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    gl.UseProgram(g_prog);
    gl.BindVertexArray(g_vao);
    gl.BindBuffer(GL_ARRAY_BUFFER, g_vbo);
    static const float quad[] = {0, 0, 1, 0, 0, 1, 1, 1};
    gl.BufferData(GL_ARRAY_BUFFER, sizeof quad, quad, GL_STATIC_DRAW);
    gl.EnableVertexAttribArray(0);
    gl.VertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    // 1:1 pixels, top-left corner at (x, y) window pixels.
    float w = 2.0f * tw / drawable_w, h = 2.0f * th / drawable_h;
    gl.Uniform4f(g_u_rect, -1.0f + 2.0f * x / drawable_w, 1.0f - h - 2.0f * y / drawable_h, w, h);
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

GLuint g_prompt_tex = 0;

void OverlayDrawImage(unsigned* tex, const std::vector<uint8_t>* img, int w, int h, int x, int y, int drawable_w,
                      int drawable_h) {
    if (g_failed) return;
    if (!g_ready) {
        if (!Init()) {
            g_failed = true;
            return;
        }
        g_ready = true;
    }
    if (!*tex) gl.GenTextures(1, tex);
    DrawTex(*tex, img, w, h, x, y, drawable_w, drawable_h);
}

void OverlayToggle() {
    g_mode = (g_mode + 2) % 3;  // hidden -> full -> compact -> hidden
    g_visible = g_mode != 0;
    g_st.dirty = true;
    LOGI("overlay", "performance overlay mode %d", g_mode);
}

void OverlayDraw(Emu& emu, int drawable_w, int drawable_h) {
    UpdateStats(emu);
    if (!g_visible || g_failed) return;
    {  // redraw at most ~60 times a second
        static uint64_t last = 0;
        uint64_t now = NowNs();
        if (now - last >= 15'000'000ull) {
            AnimStep(now);
            last = now;
        }
    }
    if (!g_ready) {
        if (!Init()) {
            g_failed = true;
            LOGW("overlay", "init failed; overlay disabled");
            return;
        }
        g_ready = true;
    }
    std::vector<uint8_t> img;
    const bool dirty = g_st.dirty;
    if (dirty) {
        Rasterize(g_st.lines, g_mode == 2 ? g_st.graph : std::vector<float>{}, &img, &g_tex_w, &g_tex_h);
        g_st.dirty = false;
    }
    DrawTex(g_tex, dirty ? &img : nullptr, g_tex_w, g_tex_h, 4, 4, drawable_w, drawable_h);
}

// Text-entry box for s3eOSReadString (centred; call before the swap).
void OverlayDrawPrompt(const std::string& title, const std::string& text, int drawable_w, int drawable_h) {
    if (g_failed) return;
    if (!g_ready) {
        if (!Init()) {
            g_failed = true;
            return;
        }
        g_ready = true;
    }
    if (!g_prompt_tex) gl.GenTextures(1, &g_prompt_tex);
    const bool blink = (NowNs() / 500'000'000ull) & 1;
    std::vector<std::string> lines = {"\x06" + title, "\x01" + text + (blink ? "_" : " "), "",
                                      "\x02ENTER = OK    ESC = CANCEL"};
    std::vector<uint8_t> img;
    int w = 0, h = 0;
    Rasterize(lines, {}, &img, &w, &h);
    DrawTex(g_prompt_tex, &img, w, h, (drawable_w - w) / 2, drawable_h * 2 / 5, drawable_w, drawable_h);
}

}  // namespace s3e
