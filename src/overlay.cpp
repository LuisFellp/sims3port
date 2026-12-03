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
#include <cstdio>
#include <cstdlib>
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
constexpr int kGraphH = 60;
// Frame-time graph under the text: one bar per frame (ms), green <= 16.7, yellow <= 33.3, red above.
// Guide lines at 16.7 ms and 33.3 ms; the bar scale tops out at 50 ms.
void Rasterize(const std::vector<std::string>& lines, const std::vector<float>& graph, std::vector<uint8_t>* img,
               int* w, int* h) {
    size_t cols = 0;
    for (const auto& l : lines) cols = std::max(cols, l.size());
    *w = std::max(static_cast<int>(cols) * kCharW * kScale, static_cast<int>(graph.size()) * 2) + 2 * kPad;
    int text_h = static_cast<int>(lines.size()) * kCharH * kScale;
    *h = text_h + 2 * kPad + (graph.empty() ? 0 : kGraphH + kPad);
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
    if (graph.empty()) return;
    int gy0 = kPad + text_h + kPad, gx0 = kPad;
    auto rgba = [&](int x, int y, uint8_t r, uint8_t g, uint8_t b) {
        if (x < 0 || y < 0 || x >= *w || y >= *h) return;
        uint8_t* p = &(*img)[(static_cast<size_t>(y) * *w + x) * 4];
        p[0] = r; p[1] = g; p[2] = b; p[3] = 255;
    };
    for (size_t i = 0; i < graph.size(); ++i) {
        float ms = graph[i];
        int bh = std::min(kGraphH, static_cast<int>(ms / 50.0f * kGraphH + 0.5f));
        uint8_t r = ms <= 16.7f ? 60 : 255, g = ms <= 33.3f ? 220 : 60;
        for (int y = 0; y < bh; ++y)
            for (int dx = 0; dx < 2; ++dx) rgba(gx0 + static_cast<int>(i) * 2 + dx, gy0 + kGraphH - 1 - y, r, g, 60);
    }
    for (float guide : {16.7f, 33.3f}) {
        int y = gy0 + kGraphH - 1 - static_cast<int>(guide / 50.0f * kGraphH);
        for (int x = gx0; x < *w - kPad; x += 3) rgba(x, y, 200, 200, 200);
    }
}

// ------------------------------------------------------------------------------------------- stats
// Mode (F3 cycles): 2 = full, 1 = compact (first two lines), 0 = hidden.
int g_mode = 2;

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

void UpdateStats(Emu& emu) {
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
    if (!g_st.window_start) {
        g_st.window_start = g_st.start_ns = now;
        Snapshot(emu);
        if (const char* p = std::getenv("S3E_PERF_LOG")) {
            g_st.csv = std::fopen(p, "w");
            if (g_st.csv)
                std::fprintf(g_st.csv,
                             "t_s,fps,frame_avg_ms,frame_max_ms,frame_p99_ms,arm_pct,gl_pct,float_pct,file_pct,"
                             "hle_pct,wait_pct,exits_per_s,draws_per_frame,gl_calls_per_frame,cpu_pct,ws_mb,"
                             "top1,top1_ms_s,top2,top2_ms_s,top3,top3_ms_s\n");
        }
        return;
    }
    uint64_t span = now - g_st.window_start;
    if (span < 500000000ull) return;  // refresh twice a second
    const double secs = span / 1e9, fps = g_st.frames / secs;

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
        if (cat != kCatWait) tops.push_back({i, dns, dc});
    }
    std::sort(tops.begin(), tops.end(), [](const Top& a, const Top& b) { return a.ns > b.ns; });
    double host = static_cast<double>(emu.HleNs() - g_st.hle_ns0) / span * 100.0;
    double pct[5];
    for (int k = 0; k < 5; ++k) pct[k] = cat_ns[k] / span * 100.0;
    double arm = std::max(0.0, 100.0 - host);
    double exits = static_cast<double>(emu.HleCalls() - g_st.calls0) / secs;
    double cpu = static_cast<double>(ProcessCpu100ns() - g_st.cpu0) * 100.0 / (span / 100.0);
    double ws = WorkingSetMb();
    double up = (now - g_st.start_ns) / 1e9;

    std::vector<std::string> L;
    char b[128];
    std::snprintf(b, sizeof b, "FPS %.1f  FRAME %.1f MS  MIN %.1f  MAX %.1f  P99 %.1f", fps, 1000.0 / fps, fmin, fmax,
                  p99);
    L.push_back(b);
    std::snprintf(b, sizeof b, "ARM %.0f%%  GL %.0f%%  FLOAT %.0f%%  FILE %.0f%%  HLE %.0f%%  WAIT %.0f%%", arm,
                  pct[kCatGl], pct[kCatFloat], pct[kCatFile], pct[kCatOther], pct[kCatWait]);
    L.push_back(b);
    if (g_mode == 2) {
        std::snprintf(b, sizeof b, "UNICORN EXITS/S %.0f  DRAWS/FRAME %.0f  GL CALLS/FRAME %.0f", exits,
                      draws / static_cast<double>(g_st.frames), gl_calls / static_cast<double>(g_st.frames));
        L.push_back(b);
        std::snprintf(b, sizeof b, "PROCESS CPU %.0f%% (1 CORE = 100)  RAM %.0f MB", cpu, ws);
        L.push_back(b);
        L.push_back("TOP HOST CALLS (MS/S, CALLS/S):");
        for (size_t k = 0; k < 4; ++k) {
            if (k < tops.size()) {
                std::snprintf(b, sizeof b, " %-28s %6.1f %8.0f", Short(imps[tops[k].i].name, 28).c_str(),
                              tops[k].ns / 1e6 / secs, tops[k].calls / secs);
                L.push_back(b);
            } else {
                L.push_back(" -");
            }
        }
        std::snprintf(b, sizeof b, "SURFACE %dX%d  UP %.0f S  FRAME %llu  F3 = MODE", SurfaceWidth(),
                      SurfaceHeight(), up, static_cast<unsigned long long>(g_st.total_frames));
        L.push_back(b);
    }
    g_st.lines = L;
    g_st.dirty = true;

    if (g_st.csv) {
        std::fprintf(g_st.csv, "%.2f,%.2f,%.2f,%.2f,%.2f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.0f,%.1f,%.1f,%.1f,%.1f", up,
                     fps, 1000.0 / fps, fmax, p99, arm, pct[kCatGl], pct[kCatFloat], pct[kCatFile], pct[kCatOther],
                     pct[kCatWait], exits, draws / static_cast<double>(g_st.frames),
                     gl_calls / static_cast<double>(g_st.frames), cpu, ws);
        for (size_t k = 0; k < 3; ++k) {
            if (k < tops.size())
                std::fprintf(g_st.csv, ",%s,%.2f", imps[tops[k].i].name.c_str(), tops[k].ns / 1e6 / secs);
            else
                std::fprintf(g_st.csv, ",,");
        }
        std::fprintf(g_st.csv, "\n");
        std::fflush(g_st.csv);
    }

    g_st.window_start = now;
    g_st.frames = 0;
    g_st.win_ms.clear();
    Snapshot(emu);
}
}  // namespace

void OverlayToggle() {
    g_mode = (g_mode + 2) % 3;  // full -> compact -> hidden -> full
    g_visible = g_mode != 0;
    g_st.dirty = true;
    LOGI("overlay", "performance overlay mode %d", g_mode);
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
        Rasterize(g_st.lines, g_mode == 2 ? g_st.graph : std::vector<float>{}, &img, &g_tex_w, &g_tex_h);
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
