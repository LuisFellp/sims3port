// SPDX-License-Identifier: GPL-2.0-or-later
// EGL (emulated on SDL2), s3eSurface, s3eGL and the GLES 2/3 passthrough.
// Host context: OpenGL ES via SDL (WGL_EXT_create_context_es2_profile on desktop drivers).
#include <SDL.h>

#define GL_GLES_PROTOTYPES 0
#include <GLES3/gl32.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <regex>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "emu.h"
#include "host.h"
#include "log.h"
#include "perf.h"
#include "overlay.h"
#include "settings_menu.h"
#include "hle/fsr.h"
#include "hle/tv_video.h"

namespace s3e {

namespace {
SDL_Window* g_window = nullptr;
SDL_GLContext g_ctx = nullptr;
int g_client_version = 2;
bool g_current = false;
uint32_t g_soft_surface = 0;
bool g_gl_check = false;

// EGL handles we hand out
constexpr uint32_t kDisplay = 1, kSurface = 1, kContext = 1;
constexpr uint32_t EGL_TRUE_ = 1, EGL_SUCCESS_ = 0x3000;

void* GlProc(const char* name) {
    void* p = SDL_GL_GetProcAddress(name);
    if (!p) LOGW("gl", "host has no %s", name);
    return p;
}

void* GuestPtr(uint32_t a) { return a ? TheEmu().Host(a) : nullptr; }

void GlCheck(const char* name) {
    if (!g_gl_check) return;
    static auto get_error = reinterpret_cast<GLenum(GL_APIENTRY*)()>(GlProc("glGetError"));
    GLenum e = get_error();
    if (e != GL_NO_ERROR) LOGW("gl", "%s -> GL error 0x%x", name, e);
}

GLint GetInt(GLenum pname) {
    static auto fn = reinterpret_cast<void(GL_APIENTRY*)(GLenum, GLint*)>(GlProc("glGetIntegerv"));
    GLint v = 0;
    fn(pname, &v);
    return v;
}

}  // namespace

SDL_Window* HostWindow() { return g_window; }
namespace {
int g_surf_w = 0, g_surf_h = 0;  // surface size reported to the game (fixed after start-up)

// The game renders into an offscreen FBO standing in for the default framebuffer ("FBO 0"); each
// swap scales it into the window with letterboxing. The game never sees the real window size, so
// any window size works (the game ignores S3E_SURFACE_SCREENSIZE: measured, it keeps 1280x720).
GLuint g_fbo = 0, g_fbo_color = 0, g_fbo_depth = 0;
GLuint g_game_fb = 0;            // framebuffer the game believes is bound (0 = default)
int g_dst_x = 0, g_dst_y = 0, g_dst_w = 0, g_dst_h = 0;  // letterbox rect in drawable pixels

// ---- Anti-aliasing (--aa off|msaa2|msaa4|msaa8|ssaa2|ssaa4; NOTES.md "Anti-aliasing") ----
// MSAA: the surface FBO is multisampled and resolved into g_res_fbo before presenting; alpha-to-coverage
// is switched on for draws whose program has `discard` (alpha-tested cut-outs) and blending off.
// SSAA: the surface FBO is N times the pixels (sqrt(N) per axis); the game's viewport/scissor are scaled
// while it draws into "FBO 0". The 2D UI stays native: at the first draw with depth test off after a
// depth-tested one (the HUD pass), the 3D image is downsampled into g_res_fbo and the rest of the frame
// is drawn there unscaled.
enum class AaKind { kOff, kMsaa, kSsaa };
AaKind g_aa = AaKind::kOff;
int g_aa_n = 0;                  // MSAA samples / SSAA pixel factor
int g_int_w = 0, g_int_h = 0;    // size of g_fbo (surface size, larger with SSAA)
GLuint g_res_fbo = 0, g_res_color = 0, g_res_depth = 0;  // surface-size single-sample target
bool g_a2c_enabled = true, g_a2c_on = false, g_ui_native = true;
bool g_split = false, g_drew3d = false, g_depth_blit_ok = true;
uint64_t g_late3d = 0, g_splits = 0, g_a2c_draws = 0;
GLint g_vp[4] = {0, 0, 0, 0}, g_sc[4] = {0, 0, 0, 0};  // the game's viewport / scissor (surface coords)
bool g_blend = false, g_depth_test = false, g_cur_discard = false;
std::map<GLuint, bool> g_sh_discard, g_prog_discard;

template <typename T>
T P(const char* n) {
    return reinterpret_cast<T>(SDL_GL_GetProcAddress(n));
}
GLuint MapFb(GLuint fb) { return fb == 0 ? (g_split ? g_res_fbo : g_fbo) : fb; }

bool AaScaled() { return g_aa == AaKind::kSsaa && g_game_fb == 0 && !g_split; }
int AaSx(int v) { return static_cast<int>(std::llround(static_cast<double>(v) * g_int_w / std::max(SurfaceWidth(), 1))); }
int AaSy(int v) { return static_cast<int>(std::llround(static_cast<double>(v) * g_int_h / std::max(SurfaceHeight(), 1))); }
void AaApplyViewport() {
    static auto vp = P<PFNGLVIEWPORTPROC>("glViewport");
    if (AaScaled())
        vp(AaSx(g_vp[0]), AaSy(g_vp[1]), AaSx(g_vp[0] + g_vp[2]) - AaSx(g_vp[0]), AaSy(g_vp[1] + g_vp[3]) - AaSy(g_vp[1]));
    else
        vp(g_vp[0], g_vp[1], g_vp[2], g_vp[3]);
}
void AaApplyScissor() {
    static auto sc = P<PFNGLSCISSORPROC>("glScissor");
    if (AaScaled())
        sc(AaSx(g_sc[0]), AaSy(g_sc[1]), AaSx(g_sc[0] + g_sc[2]) - AaSx(g_sc[0]), AaSy(g_sc[1] + g_sc[3]) - AaSy(g_sc[1]));
    else
        sc(g_sc[0], g_sc[1], g_sc[2], g_sc[3]);
}

void AaParse() {
    const char* env = SDL_getenv("S3E_AA");
    const std::string s = env ? env : Config().aa;
    if (s.rfind("msaa", 0) == 0) g_aa = AaKind::kMsaa, g_aa_n = std::atoi(s.c_str() + 4);
    else if (s.rfind("ssaa", 0) == 0) g_aa = AaKind::kSsaa, g_aa_n = std::atoi(s.c_str() + 4);
    if (g_aa != AaKind::kOff && g_aa_n < 2) {
        LOGW("gl", "--aa %s not understood: anti-aliasing off", s.c_str());
        g_aa = AaKind::kOff;
    }
    if (const char* e = SDL_getenv("S3E_AA_A2C")) g_a2c_enabled = *e != '0';
    if (const char* e = SDL_getenv("S3E_AA_UI_NATIVE")) g_ui_native = *e != '0';
}

// SSAA: 3D done, the HUD pass starts: downsample colour (+ depth/stencil) into g_res_fbo and go on there.
void AaSplit() {
    auto bind_fb = P<PFNGLBINDFRAMEBUFFERPROC>("glBindFramebuffer");
    auto blit = P<PFNGLBLITFRAMEBUFFERPROC>("glBlitFramebuffer");
    auto is_enabled = P<PFNGLISENABLEDPROC>("glIsEnabled");
    auto enable = P<PFNGLENABLEPROC>("glEnable");
    auto disable = P<PFNGLDISABLEPROC>("glDisable");
    auto get_error = P<PFNGLGETERRORPROC>("glGetError");
    const bool scissor = is_enabled(GL_SCISSOR_TEST);
    if (scissor) disable(GL_SCISSOR_TEST);
    bind_fb(GL_READ_FRAMEBUFFER, g_fbo);
    bind_fb(GL_DRAW_FRAMEBUFFER, g_res_fbo);
    blit(0, 0, g_int_w, g_int_h, 0, 0, SurfaceWidth(), SurfaceHeight(), GL_COLOR_BUFFER_BIT, GL_LINEAR);
    if (g_depth_blit_ok) {
        while (get_error() != GL_NO_ERROR) {}
        blit(0, 0, g_int_w, g_int_h, 0, 0, SurfaceWidth(), SurfaceHeight(), GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT, GL_NEAREST);
        if (get_error() != GL_NO_ERROR) {
            g_depth_blit_ok = false;
            LOGW("gl", "SSAA: scaled depth/stencil blit refused by the driver; UI pass gets cleared depth");
        }
    }
    if (!g_depth_blit_ok) {  // no stale depth from the previous frame under the UI
        auto get_floatv = P<PFNGLGETFLOATVPROC>("glGetFloatv");
        auto get_intv = P<PFNGLGETINTEGERVPROC>("glGetIntegerv");
        auto get_boolv = P<PFNGLGETBOOLEANVPROC>("glGetBooleanv");
        GLfloat dclear = 1;
        GLint sclear = 0, smask = 0;
        GLboolean dmask = GL_TRUE;
        get_floatv(GL_DEPTH_CLEAR_VALUE, &dclear);
        get_intv(GL_STENCIL_CLEAR_VALUE, &sclear);
        get_intv(GL_STENCIL_WRITEMASK, &smask);
        get_boolv(GL_DEPTH_WRITEMASK, &dmask);
        P<PFNGLBINDFRAMEBUFFERPROC>("glBindFramebuffer")(GL_FRAMEBUFFER, g_res_fbo);
        P<PFNGLDEPTHMASKPROC>("glDepthMask")(GL_TRUE);
        P<PFNGLSTENCILMASKPROC>("glStencilMask")(0xff);
        P<PFNGLCLEARDEPTHFPROC>("glClearDepthf")(1.0f);
        P<PFNGLCLEARSTENCILPROC>("glClearStencil")(0);
        P<PFNGLCLEARPROC>("glClear")(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
        P<PFNGLCLEARDEPTHFPROC>("glClearDepthf")(dclear);
        P<PFNGLCLEARSTENCILPROC>("glClearStencil")(sclear);
        P<PFNGLSTENCILMASKPROC>("glStencilMask")(static_cast<GLuint>(smask));
        P<PFNGLDEPTHMASKPROC>("glDepthMask")(dmask);
    }
    g_split = true;
    ++g_splits;
    bind_fb(GL_FRAMEBUFFER, g_res_fbo);
    if (scissor) enable(GL_SCISSOR_TEST);
    AaApplyViewport();
    AaApplyScissor();
}

void AaBeforeDraw() {
    if (g_aa == AaKind::kOff || g_game_fb != 0) return;
    if (g_aa == AaKind::kSsaa && g_ui_native) {
        if (!g_split) {
            if (g_depth_test) g_drew3d = true;
            else if (g_drew3d) AaSplit();
        } else if (g_depth_test) {
            ++g_late3d;
        }
    }
    if (g_aa == AaKind::kMsaa && g_a2c_enabled) {
        const bool want = g_cur_discard && !g_blend;
        if (want != g_a2c_on) {
            static auto enable = P<PFNGLENABLEPROC>("glEnable");
            static auto disable = P<PFNGLDISABLEPROC>("glDisable");
            (want ? enable : disable)(GL_SAMPLE_ALPHA_TO_COVERAGE);
            g_a2c_on = want;
        }
        g_a2c_draws += want;
    }
}

// End of frame (after present): back to the full-resolution target.
void AaEndFrame() {
    if (g_aa == AaKind::kMsaa) {
        static uint64_t frames = 0;
        if (++frames % 1800 == 0)
            LOGI("gl", "MSAA: %llu frames, alpha-to-coverage draws %llu", static_cast<unsigned long long>(frames),
                 static_cast<unsigned long long>(g_a2c_draws));
    }
    if (g_aa != AaKind::kSsaa) return;
    static uint64_t frames = 0;
    if (++frames % 1800 == 0)
        LOGI("gl", "SSAA: %llu frames, UI split in %llu, depth-tested draws after the split %llu",
             static_cast<unsigned long long>(frames), static_cast<unsigned long long>(g_splits),
             static_cast<unsigned long long>(g_late3d));
    g_split = false;
    g_drew3d = false;
}


// ---- Motion vectors + camera jitter (NOTES.md "Plano da fase futura", phase D; inputs for FSR) ----
// S3E_MV=1 (or --fsr): every shader is rewritten at glShaderSource. main() becomes s3e_main(), and a new main
// runs it, then adds:
//   VS: s3e_cur = gl_Position; s3e_prev = s3e_reproj * gl_Position; gl_Position.xy += s3e_jitter * gl_Position.w
//   FS: gl_FragColor -> gl_FragData[0]; gl_FragData[1] = 0.5 * (prevNDC - curNDC)   (UV units, GL row order)
// s3e_reproj = PMV(previous frame) * PMV(this frame)^-1 for the same draw. The draw's identity is (program,
// buffers, offset, count, n-th occurrence in the frame) and PMV is the game's inPMVMat / g_WorldViewProjection
// uniform, so camera and whole-object motion are covered; bone animation (inSkinMats) is not (v1).
// Only depth-tested draws without blending write MVs (colour mask of attachment 1) and get jitter; the
// 2D UI stays unjittered. The MV target is RG16F attachment 1 of the surface FBO, cleared to 0 with every
// colour clear of the game.
struct MvProg {
    GLint pmv = -1, reproj = -1, jitter = -1;
    float pmv_val[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
};
bool g_mv = false, g_mv_view = false;
GLuint g_mv_tex = 0, g_cur_prog = 0;
std::map<GLuint, GLenum> g_shader_type;
std::unordered_map<GLuint, MvProg> g_mv_prog;
std::unordered_map<uint64_t, std::array<float, 16>> g_mv_prev, g_mv_cur;
std::unordered_map<uint64_t, uint32_t> g_mv_seen;
float g_jitter_ndc[2] = {0, 0};
// FSR (--fsr): see FsrBeforeDraw
bool g_fsr = false, g_fsr_drew3d = false, g_fsr_done = false, g_fsr_reset = true;
GLuint g_fsr_out = 0, g_fsr_out_fbo = 0;
uint64_t g_fsr_t = 0;  // set per frame by the FSR path (NDC units); 0 = no jitter
uint64_t g_mv_draws = 0, g_mv_matched = 0;

bool MvInvert(const float* m, float* out) {  // 4x4, column-major (gluInvertMatrix)
    float inv[16];
    inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] + m[9] * m[7] * m[14] + m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
    inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] - m[8] * m[7] * m[14] - m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
    inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] + m[8] * m[7] * m[13] + m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
    inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] - m[8] * m[6] * m[13] - m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
    inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] - m[9] * m[3] * m[14] - m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
    inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] + m[8] * m[3] * m[14] + m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
    inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] - m[8] * m[3] * m[13] - m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
    inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] + m[8] * m[2] * m[13] + m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
    inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] + m[5] * m[3] * m[14] + m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
    inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] - m[4] * m[3] * m[14] - m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
    inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] + m[4] * m[3] * m[13] + m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
    inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] - m[4] * m[2] * m[13] - m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
    inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] - m[5] * m[3] * m[10] - m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
    inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] + m[4] * m[3] * m[10] + m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
    inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] - m[4] * m[3] * m[9] - m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
    inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] + m[4] * m[2] * m[9] + m[8] * m[1] * m[6] - m[8] * m[2] * m[5];
    const float det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
    if (!(std::fabs(det) > 1e-30f)) return false;
    for (int i = 0; i < 16; ++i) out[i] = inv[i] / det;
    return true;
}
void MvMul(const float* a, const float* b, float* out) {  // out = a * b, column-major
    for (int c = 0; c < 4; ++c)
        for (int r = 0; r < 4; ++r) {
            float s = 0;
            for (int k = 0; k < 4; ++k) s += a[k * 4 + r] * b[c * 4 + k];
            out[c * 4 + r] = s;
        }
}

// Rewrites a game shader (see above). Returns "" when the shader is left alone.
std::string MvInject(const std::string& src, GLenum type) {
    // The game's shaders are GLSL ES 1.00, which has a single colour output on this driver (it lists
    // GL_EXT_draw_buffers, but its ESSL 1.00 compiler rejects it), so they are converted to ES 3.00:
    // attribute/varying -> in/out, texture2D/Cube/Proj/Lod -> texture*, gl_FragColor -> s3e_color.
    static const std::regex main_re(R"(void\s+main\s*\(\s*(void)?\s*\))");
    static const std::regex version_re(R"(^[ \t]*#[ \t]*version[^\n]*)");
    static const std::regex ext_re(R"(^[ \t]*#[ \t]*extension[^\n]*)");
    std::smatch m;
    if (src.find("#version 3") != std::string::npos) return "";  // only GLSL ES 1.00 shaders (all of the game's)
    std::string out = std::regex_replace(src, version_re, "", std::regex_constants::format_first_only);
    out = std::regex_replace(out, ext_re, "");  // OES_standard_derivatives etc. are core in ES 3.00
    if (!std::regex_search(out, m, main_re)) return "";
    out = out.substr(0, static_cast<size_t>(m.position(0))) + "void s3e_main()" +
          out.substr(static_cast<size_t>(m.position(0) + m.length(0)));
    auto words = [&](const char* from, const char* to) {
        out = std::regex_replace(out, std::regex(std::string("\\b") + from + "\\b"), to);
    };
    words("texture2DLod", "textureLod");
    words("texture2DProj", "textureProj");
    words("textureCubeLod", "textureLod");
    words("texture2D", "texture");
    words("textureCube", "texture");
    if (type == GL_VERTEX_SHADER) {
        words("attribute", "in");
        words("varying", "out");
        return "#version 300 es\n" + out +
               "\nuniform highp mat4 s3e_reproj;\nuniform highp vec2 s3e_jitter;\n"
               "out highp vec4 s3e_cur;\nout highp vec4 s3e_prev;\n"
               "void main() {\n  s3e_main();\n  s3e_cur = gl_Position;\n  s3e_prev = s3e_reproj * gl_Position;\n"
               "  gl_Position.xy += s3e_jitter * gl_Position.w;\n}\n";
    }
    words("varying", "in");
    words("gl_FragColor", "s3e_color");
    words("gl_FragData\\[0\\]", "s3e_color");
    return "#version 300 es\nlayout(location = 0) out mediump vec4 s3e_color;\n"
           "layout(location = 1) out highp vec4 s3e_mv;\n" + out +
           "\nin highp vec4 s3e_cur;\nin highp vec4 s3e_prev;\n"
           "void main() {\n  s3e_main();\n"
           "  s3e_mv = vec4(0.5 * (s3e_prev.xy / s3e_prev.w - s3e_cur.xy / s3e_cur.w), 0.0, 1.0);\n}\n";
}

uint64_t MvKey(GLenum mode, GLsizei count, uint64_t where) {
    uint64_t h = 1469598103934665603ull;
    auto mix = [&](uint64_t v) { h = (h ^ v) * 1099511628211ull; };
    mix(g_cur_prog);
    mix(static_cast<uint64_t>(GetInt(GL_ELEMENT_ARRAY_BUFFER_BINDING)));
    mix(static_cast<uint64_t>(GetInt(GL_ARRAY_BUFFER_BINDING)));
    mix(mode);
    mix(static_cast<uint64_t>(count));
    mix(where);
    return h;
}

void MvBeforeDraw(GLenum mode, GLsizei count, uint64_t where) {
    if (!g_mv || g_game_fb != 0) return;
    auto it = g_mv_prog.find(g_cur_prog);
    if (it == g_mv_prog.end() || it->second.reproj < 0) return;
    MvProg& pi = it->second;
    static auto uniform_m4 = P<PFNGLUNIFORMMATRIX4FVPROC>("glUniformMatrix4fv");
    static auto uniform_2f = P<PFNGLUNIFORM2FPROC>("glUniform2f");
    static auto color_maski = reinterpret_cast<void(GL_APIENTRY*)(GLuint, GLboolean, GLboolean, GLboolean, GLboolean)>(
        SDL_GL_GetProcAddress("glColorMaski"));
    const bool scene = g_depth_test;
    float reproj[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    if (scene && pi.pmv >= 0) {
        const uint64_t key = MvKey(mode, count, where);
        const uint64_t k2 = key * 31 + g_mv_seen[key]++;
        std::array<float, 16>& cur = g_mv_cur[k2];
        std::copy(pi.pmv_val, pi.pmv_val + 16, cur.begin());
        ++g_mv_draws;
        if (auto pv = g_mv_prev.find(k2); pv != g_mv_prev.end()) {
            float inv[16];
            if (MvInvert(pi.pmv_val, inv)) {
                MvMul(pv->second.data(), inv, reproj);
                ++g_mv_matched;
            }
        }
    }
    uniform_m4(pi.reproj, 1, GL_FALSE, reproj);
    const bool jit = scene && !g_fsr_done;
    if (pi.jitter >= 0) uniform_2f(pi.jitter, jit ? g_jitter_ndc[0] : 0.f, jit ? g_jitter_ndc[1] : 0.f);
    const bool write = scene && !g_blend;
    if (color_maski) color_maski(1, write, write, write, write);
}

void MvEndFrame() {
    if (!g_mv) return;
    static uint64_t frames = 0;
    if (++frames % 1800 == 0)
        LOGI("gl", "MV: %llu frames, %llu scene draws, %llu matched to the previous frame",
             static_cast<unsigned long long>(frames), static_cast<unsigned long long>(g_mv_draws),
             static_cast<unsigned long long>(g_mv_matched));
    g_mv_prev.swap(g_mv_cur);
    g_mv_cur.clear();
    g_mv_seen.clear();
    // next frame starts with zero motion everywhere (sky, UI, anything that draws no MVs)
    static auto bind_fb = P<PFNGLBINDFRAMEBUFFERPROC>("glBindFramebuffer");
    static auto is_enabled = P<PFNGLISENABLEDPROC>("glIsEnabled");
    static auto clear_bf = P<PFNGLCLEARBUFFERFVPROC>("glClearBufferfv");
    static auto color_maski = reinterpret_cast<void(GL_APIENTRY*)(GLuint, GLboolean, GLboolean, GLboolean, GLboolean)>(
        SDL_GL_GetProcAddress("glColorMaski"));
    const bool scissor = is_enabled(GL_SCISSOR_TEST);
    if (scissor) P<PFNGLDISABLEPROC>("glDisable")(GL_SCISSOR_TEST);
    bind_fb(GL_FRAMEBUFFER, g_fbo);
    if (color_maski) color_maski(1, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    const GLfloat zero[4] = {0, 0, 0, 0};
    clear_bf(GL_COLOR, 1, zero);
    if (scissor) P<PFNGLENABLEPROC>("glEnable")(GL_SCISSOR_TEST);
}

// S3E_MV_VIEW=1: show the motion vectors (x -> red, y -> green, 0 = grey) instead of the game image.
void MvDebugView() {
    static GLuint prog = 0, vao_dummy = 0;
    (void)vao_dummy;
    if (!prog) {
        const char* vs = "#version 300 es\nout vec2 uv;\nvoid main(){ vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);"
                         " uv = p; gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0); }\n";
        const char* fs = "#version 300 es\nprecision highp float;\nin vec2 uv;\nuniform sampler2D mv;\nout vec4 o;\n"
                         "void main(){ vec2 v = texture(mv, uv).xy * 50.0; o = vec4(0.5 + v.x, 0.5 + v.y, 0.5, 1.0); }\n";
        auto mk = [](GLenum t, const char* s) {
            GLuint sh = P<PFNGLCREATESHADERPROC>("glCreateShader")(t);
            P<PFNGLSHADERSOURCEPROC>("glShaderSource")(sh, 1, &s, nullptr);
            P<PFNGLCOMPILESHADERPROC>("glCompileShader")(sh);
            return sh;
        };
        prog = P<PFNGLCREATEPROGRAMPROC>("glCreateProgram")();
        P<PFNGLATTACHSHADERPROC>("glAttachShader")(prog, mk(GL_VERTEX_SHADER, vs));
        P<PFNGLATTACHSHADERPROC>("glAttachShader")(prog, mk(GL_FRAGMENT_SHADER, fs));
        P<PFNGLLINKPROGRAMPROC>("glLinkProgram")(prog);
    }
    GLint prev_prog = GetInt(GL_CURRENT_PROGRAM), prev_tex = 0, prev_unit = GetInt(GL_ACTIVE_TEXTURE);
    P<PFNGLACTIVETEXTUREPROC>("glActiveTexture")(GL_TEXTURE0);
    prev_tex = GetInt(GL_TEXTURE_BINDING_2D);
    P<PFNGLUSEPROGRAMPROC>("glUseProgram")(prog);
    P<PFNGLBINDTEXTUREPROC>("glBindTexture")(GL_TEXTURE_2D, g_mv_tex);
    P<PFNGLDISABLEPROC>("glDisable")(GL_BLEND);
    P<PFNGLDISABLEPROC>("glDisable")(GL_DEPTH_TEST);
    P<PFNGLDISABLEPROC>("glDisable")(GL_CULL_FACE);
    P<PFNGLVIEWPORTPROC>("glViewport")(g_dst_x, g_dst_y, g_dst_w, g_dst_h);
    P<PFNGLDRAWARRAYSPROC>("glDrawArrays")(GL_TRIANGLES, 0, 3);
    P<PFNGLBINDTEXTUREPROC>("glBindTexture")(GL_TEXTURE_2D, static_cast<GLuint>(prev_tex));
    P<PFNGLACTIVETEXTUREPROC>("glActiveTexture")(static_cast<GLenum>(prev_unit));
    P<PFNGLUSEPROGRAMPROC>("glUseProgram")(static_cast<GLuint>(prev_prog));
    if (g_blend) P<PFNGLENABLEPROC>("glEnable")(GL_BLEND);
    if (g_depth_test) P<PFNGLENABLEPROC>("glEnable")(GL_DEPTH_TEST);
}

// ---- FSR (--fsr): NativeAA on the 3D image, before the 2D UI is drawn on top ----
// The game draws the 3D scene (depth test on, jittered), then the HUD (depth test off). At the first
// HUD draw FSR turns colour + depth + motion vectors into g_fsr_out, which is copied back into the
// surface colour, and the HUD lands on the anti-aliased image unjittered. A frame without a HUD runs
// FSR at present. A frame without 3D (menus, loading) skips it and the next one resets FSR's history.
void FsrRun() {
    const uint64_t now = SDL_GetPerformanceCounter();
    const float dt = g_fsr_t ? static_cast<float>((now - g_fsr_t) * 1000.0 / SDL_GetPerformanceFrequency()) : 16.7f;
    g_fsr_t = now;
    FsrDispatch(std::min(dt, 100.f), g_fsr_reset);
    g_fsr_reset = false;
    g_fsr_done = true;
    auto bind_fb = P<PFNGLBINDFRAMEBUFFERPROC>("glBindFramebuffer");
    auto blit = P<PFNGLBLITFRAMEBUFFERPROC>("glBlitFramebuffer");
    auto is_enabled = P<PFNGLISENABLEDPROC>("glIsEnabled");
    auto draw_bufs = P<PFNGLDRAWBUFFERSPROC>("glDrawBuffers");
    const bool scissor = is_enabled(GL_SCISSOR_TEST);
    if (scissor) P<PFNGLDISABLEPROC>("glDisable")(GL_SCISSOR_TEST);
    bind_fb(GL_READ_FRAMEBUFFER, g_fsr_out_fbo);
    bind_fb(GL_DRAW_FRAMEBUFFER, g_fbo);
    const GLenum only0[2] = {GL_COLOR_ATTACHMENT0, GL_NONE}, both[2] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
    draw_bufs(2, only0);
    blit(0, 0, g_int_w, g_int_h, 0, 0, g_int_w, g_int_h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    draw_bufs(2, both);
    bind_fb(GL_FRAMEBUFFER, MapFb(g_game_fb));
    if (scissor) P<PFNGLENABLEPROC>("glEnable")(GL_SCISSOR_TEST);
}

void FsrBeforeDraw() {
    if (!g_fsr || g_game_fb != 0 || g_fsr_done) return;
    if (g_depth_test) g_fsr_drew3d = true;
    else if (g_fsr_drew3d) FsrRun();
}

// After present: next frame's jitter; a frame without 3D breaks FSR's history.
void FsrEndFrame(uint64_t next_frame) {
    if (!g_fsr) return;
    if (!g_fsr_drew3d) g_fsr_reset = true;
    g_fsr_drew3d = g_fsr_done = false;
    FsrJitter(next_frame, &g_jitter_ndc[0], &g_jitter_ndc[1]);
    static uint64_t frames = 0;
    if (++frames % 1800 == 0)
        LOGI("gl", "FSR: %llu frames, %llu dispatches", static_cast<unsigned long long>(frames),
             static_cast<unsigned long long>(FsrDispatchCount()));
}


bool CreateSurfaceFbo(int w, int h) {
    auto gen_fb = P<PFNGLGENFRAMEBUFFERSPROC>("glGenFramebuffers");
    auto bind_fb = P<PFNGLBINDFRAMEBUFFERPROC>("glBindFramebuffer");
    auto gen_rb = P<PFNGLGENRENDERBUFFERSPROC>("glGenRenderbuffers");
    auto bind_rb = P<PFNGLBINDRENDERBUFFERPROC>("glBindRenderbuffer");
    auto rb_storage = P<PFNGLRENDERBUFFERSTORAGEPROC>("glRenderbufferStorage");
    auto fb_rb = P<PFNGLFRAMEBUFFERRENDERBUFFERPROC>("glFramebufferRenderbuffer");
    auto status = P<PFNGLCHECKFRAMEBUFFERSTATUSPROC>("glCheckFramebufferStatus");
    auto rb_storage_ms = P<PFNGLRENDERBUFFERSTORAGEMULTISAMPLEPROC>("glRenderbufferStorageMultisample");
    auto get_int = P<PFNGLGETINTEGERVPROC>("glGetIntegerv");
    AaParse();
    if (const char* e = SDL_getenv("S3E_FSR")) g_fsr = *e == '1' || *e == '4';
    else g_fsr = Config().fsr;
    if (g_fsr && g_aa != AaKind::kOff) {
        LOGW("gl", "--fsr replaces --aa: anti-aliasing modes off");
        g_aa = AaKind::kOff;
    }
    g_int_w = w, g_int_h = h;
    int samples = 0;
    if (g_aa == AaKind::kMsaa) {
        GLint max_samples = 0;
        get_int(GL_MAX_SAMPLES, &max_samples);
        samples = std::min(g_aa_n, static_cast<int>(max_samples));
        if (samples != g_aa_n) LOGW("gl", "MSAA %dx requested, driver max %d", g_aa_n, max_samples);
    } else if (g_aa == AaKind::kSsaa) {
        const double f = std::sqrt(static_cast<double>(g_aa_n));
        g_int_w = static_cast<int>(std::lround(w * f));
        g_int_h = static_cast<int>(std::lround(h * f));
    }
    auto storage = [&](GLenum fmt, int sw, int sh, int n) {
        if (n > 0) rb_storage_ms(GL_RENDERBUFFER, n, fmt, sw, sh);
        else rb_storage(GL_RENDERBUFFER, fmt, sw, sh);
    };
    auto make = [&](GLuint* fb, GLuint* color, GLuint* depth, int fw, int fh, int n) {
        gen_fb(1, fb);
        bind_fb(GL_FRAMEBUFFER, *fb);
        if (g_fsr && n == 0) {  // FSR reads colour and depth as images: textures instead of renderbuffers
            auto gen_tex = P<PFNGLGENTEXTURESPROC>("glGenTextures");
            auto bind_tex = P<PFNGLBINDTEXTUREPROC>("glBindTexture");
            auto tex_storage = P<PFNGLTEXSTORAGE2DPROC>("glTexStorage2D");
            auto fb_tex = P<PFNGLFRAMEBUFFERTEXTURE2DPROC>("glFramebufferTexture2D");
            gen_tex(1, color);
            bind_tex(GL_TEXTURE_2D, *color);
            tex_storage(GL_TEXTURE_2D, 1, GL_RGBA8, fw, fh);
            fb_tex(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, *color, 0);
            gen_tex(1, depth);
            bind_tex(GL_TEXTURE_2D, *depth);
            tex_storage(GL_TEXTURE_2D, 1, GL_DEPTH24_STENCIL8, fw, fh);
            fb_tex(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D, *depth, 0);
            bind_tex(GL_TEXTURE_2D, 0);
            return status(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        }
        gen_rb(1, color);
        bind_rb(GL_RENDERBUFFER, *color);
        storage(GL_RGBA8, fw, fh, n);
        fb_rb(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, *color);
        gen_rb(1, depth);
        bind_rb(GL_RENDERBUFFER, *depth);
        storage(GL_DEPTH24_STENCIL8, fw, fh, n);
        fb_rb(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, *depth);
        bind_rb(GL_RENDERBUFFER, 0);
        return status(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    };
    bool ok = true;
    if (g_aa != AaKind::kOff) ok = make(&g_res_fbo, &g_res_color, &g_res_depth, w, h, 0);
    ok = make(&g_fbo, &g_fbo_color, &g_fbo_depth, g_int_w, g_int_h, samples) && ok;
    if (const char* e = SDL_getenv("S3E_MV"); e && *e == '1') g_mv = true;
    if (g_fsr) g_mv = true;
    if (const char* e = SDL_getenv("S3E_MV_VIEW"); e && *e == '1') g_mv = g_mv_view = true;
    if (g_mv) {
        auto get_string = P<PFNGLGETSTRINGPROC>("glGetString");
        const char* ext = reinterpret_cast<const char*>(get_string(GL_EXTENSIONS));
        if (g_aa != AaKind::kOff || !ext || std::strncmp(reinterpret_cast<const char*>(get_string(GL_VERSION)), "OpenGL ES 3", 11) != 0 ||
            !SDL_GL_GetProcAddress("glColorMaski")) {
            LOGW("gl", "motion vectors off: need --aa off, a GLES 3 context and glColorMaski");
            g_mv = g_mv_view = false;
        } else {
            auto gen_tex = P<PFNGLGENTEXTURESPROC>("glGenTextures");
            auto bind_tex = P<PFNGLBINDTEXTUREPROC>("glBindTexture");
            auto tex_storage = P<PFNGLTEXSTORAGE2DPROC>("glTexStorage2D");
            auto tex_param = P<PFNGLTEXPARAMETERIPROC>("glTexParameteri");
            auto fb_tex = P<PFNGLFRAMEBUFFERTEXTURE2DPROC>("glFramebufferTexture2D");
            auto draw_bufs = P<PFNGLDRAWBUFFERSPROC>("glDrawBuffers");
            gen_tex(1, &g_mv_tex);
            bind_tex(GL_TEXTURE_2D, g_mv_tex);
            tex_storage(GL_TEXTURE_2D, 1, GL_RG16F, g_int_w, g_int_h);
            tex_param(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            tex_param(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            bind_tex(GL_TEXTURE_2D, 0);
            bind_fb(GL_FRAMEBUFFER, g_fbo);
            fb_tex(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, g_mv_tex, 0);
            const GLenum bufs[2] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
            draw_bufs(2, bufs);
            const bool mv_ok = status(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
            LOGI("gl", "motion vectors: RG16F %dx%d on the surface FBO: %s%s", g_int_w, g_int_h,
                 mv_ok ? "complete" : "INCOMPLETE", g_mv_view ? " (debug view)" : "");
            ok = ok && mv_ok;
        }
    }
    if (g_fsr && g_mv && ok) {
        auto gen_tex = P<PFNGLGENTEXTURESPROC>("glGenTextures");
        auto bind_tex = P<PFNGLBINDTEXTUREPROC>("glBindTexture");
        auto tex_storage = P<PFNGLTEXSTORAGE2DPROC>("glTexStorage2D");
        auto fb_tex = P<PFNGLFRAMEBUFFERTEXTURE2DPROC>("glFramebufferTexture2D");
        gen_tex(1, &g_fsr_out);
        bind_tex(GL_TEXTURE_2D, g_fsr_out);
        tex_storage(GL_TEXTURE_2D, 1, GL_RGBA8, g_int_w, g_int_h);
        bind_tex(GL_TEXTURE_2D, 0);
        const unsigned tex[4] = {g_fbo_color, g_fbo_depth, g_mv_tex, g_fsr_out};
        std::string err;
        if (!FsrInit(g_int_w, g_int_h, tex, &err)) {
            LOGW("gl", "--fsr off: %s", err.c_str());
            g_fsr = false;
        } else {
            gen_fb(1, &g_fsr_out_fbo);
            bind_fb(GL_FRAMEBUFFER, g_fsr_out_fbo);
            fb_tex(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_fsr_out, 0);
            ok = status(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
            FsrJitter(0, &g_jitter_ndc[0], &g_jitter_ndc[1]);
        }
        bind_fb(GL_FRAMEBUFFER, g_fbo);
    } else if (g_fsr) {
        LOGW("gl", "--fsr off: motion vectors unavailable");
        g_fsr = false;
    }
    LOGI("gl", "surface FBO %dx%d (render %dx%d, %s%s): %s", w, h, g_int_w, g_int_h,
         g_aa == AaKind::kMsaa ? "MSAA x" : g_aa == AaKind::kSsaa ? "SSAA x" : "no AA",
         g_aa == AaKind::kOff ? "" : std::to_string(g_aa == AaKind::kMsaa ? samples : g_aa_n).c_str(),
         ok ? "complete" : "INCOMPLETE");
    g_vp[2] = g_sc[2] = w;
    g_vp[3] = g_sc[3] = h;
    return ok;
}

// S3E_DRAWLOG_AT=ms (research): logs every draw of the first frame after ms: program, texture, index
// count, the PMV matrix and the first vertices of every enabled attribute (read back from the VBO).
int g_drawlog = 0;  // 1 = logging the current frame
void DrawLogFrameEnd() {
    static long long at = [] {
        const char* e = SDL_getenv("S3E_DRAWLOG_AT");
        return e ? std::atoll(e) : -1LL;
    }();
    if (g_drawlog == 1) {
        g_drawlog = 0;
        LOGI("drawlog", "--- end of frame ---");
    }
    if (at >= 0 && static_cast<long long>(HostMs()) >= at) {
        at = -1;
        g_drawlog = 1;
        LOGI("drawlog", "--- frame start ---");
    }
}
// Client-side vertex arrays (no buffer bound) as the game set them: guest address, size, type, stride.
struct ClientAttr { uint32_t guest = 0; int size = 0; GLenum type = 0; int stride = 0; };
ClientAttr g_client_attr[8];

// Fishing minigame arrows (input.cpp maps A / D to them): the arrow icon is a 4-vertex HUD quad with
// int16 texcoords u 961..1023, v 897..959 (1/1024 units) in client arrays (attribute 0 = position,
// 5 = texcoord), placed by g_WorldViewProjection; measured with S3E_DRAWLOG_AT in the minigame. Both
// arrows use it. At 1280x720 the right one is drawn off screen (x 1436..1564), so a mouse cannot reach it,
// but a touch injected at its centre still turns the rod right (tested).
void FishingArrowScan(Emu& emu, int first) {
    const ClientAttr& tc = g_client_attr[5];
    const ClientAttr& pos = g_client_attr[0];
    if (!tc.guest || tc.type != GL_SHORT || tc.size != 2 || !pos.guest || pos.type != GL_SHORT || pos.size < 2) return;
    const int ts = tc.stride ? tc.stride : 4, ps = pos.stride ? pos.stride : pos.size * 2;
    int u0 = 1 << 30, u1 = -(1 << 30), v0 = u0, v1 = u1;
    float x0 = 1e30f, x1 = -1e30f, y0 = 1e30f, y1 = -1e30f;
    for (int i = first; i < first + 4; ++i) {
        const uint32_t ta = tc.guest + static_cast<uint32_t>(i * ts), pa = pos.guest + static_cast<uint32_t>(i * ps);
        const int u = static_cast<int16_t>(emu.R16(ta)), v = static_cast<int16_t>(emu.R16(ta + 2));
        u0 = std::min(u0, u), u1 = std::max(u1, u), v0 = std::min(v0, v), v1 = std::max(v1, v);
        const float x = static_cast<int16_t>(emu.R16(pa)), y = static_cast<int16_t>(emu.R16(pa + 2));
        x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y);
    }
    if (u0 != 961 || u1 != 1023 || v0 != 897 || v1 != 959) return;
    static auto get_uloc = reinterpret_cast<GLint(GL_APIENTRY*)(GLuint, const GLchar*)>(GlProc("glGetUniformLocation"));
    static auto get_uf = reinterpret_cast<void(GL_APIENTRY*)(GLuint, GLint, GLfloat*)>(GlProc("glGetUniformfv"));
    const GLint loc = get_uloc(g_cur_prog, "g_WorldViewProjection");
    if (loc < 0) return;
    float m[16];
    get_uf(g_cur_prog, loc, m);
    const float cx = (x0 + x1) / 2, cy = (y0 + y1) / 2;
    const float nx = m[0] * cx + m[4] * cy + m[12], ny = m[1] * cx + m[5] * cy + m[13], w = m[3] * cx + m[7] * cy + m[15];
    if (w == 0) return;
    // NDC -> surface pixels (top-left origin) through the game's viewport
    const float vw = g_vp[2] ? g_vp[2] : SurfaceWidth(), vh = g_vp[3] ? g_vp[3] : SurfaceHeight();
    const float sx = g_vp[0] + (nx / w + 1) / 2 * vw;
    const float sy = SurfaceHeight() - (g_vp[1] + (ny / w + 1) / 2 * vh);
    FishingArrowDrawn(sx > SurfaceWidth() / 2.0f, static_cast<int>(sx), static_cast<int>(sy));
}

void DrawLog(GLenum mode, GLsizei count, GLenum itype, uint32_t ioff, bool indexed) {
    if (g_drawlog != 1) return;
    static auto get_uloc = reinterpret_cast<GLint(GL_APIENTRY*)(GLuint, const GLchar*)>(GlProc("glGetUniformLocation"));
    static auto get_uf = reinterpret_cast<void(GL_APIENTRY*)(GLuint, GLint, GLfloat*)>(GlProc("glGetUniformfv"));
    static auto get_va = reinterpret_cast<void(GL_APIENTRY*)(GLuint, GLenum, GLint*)>(GlProc("glGetVertexAttribiv"));
    static auto get_vap = reinterpret_cast<void(GL_APIENTRY*)(GLuint, GLenum, void**)>(GlProc("glGetVertexAttribPointerv"));
    static auto bind = reinterpret_cast<void(GL_APIENTRY*)(GLenum, GLuint)>(GlProc("glBindBuffer"));
    static auto map = reinterpret_cast<void*(GL_APIENTRY*)(GLenum, GLintptr, GLsizeiptr, GLbitfield)>(GlProc("glMapBufferRange"));
    static auto unmap = reinterpret_cast<GLboolean(GL_APIENTRY*)(GLenum)>(GlProc("glUnmapBuffer"));
    const GLuint prog = g_cur_prog;
    static auto get_pi = reinterpret_cast<void(GL_APIENTRY*)(GLuint, GLenum, GLint*)>(GlProc("glGetProgramiv"));
    static auto get_au = reinterpret_cast<void(GL_APIENTRY*)(GLuint, GLuint, GLsizei, GLsizei*, GLint*, GLenum*, GLchar*)>(
        GlProc("glGetActiveUniform"));
    float m[16] = {};
    GLint nu = 0;
    get_pi(prog, GL_ACTIVE_UNIFORMS, &nu);
    std::string uni;
    for (GLint u = 0; u < nu; ++u) {
        char name[64] = {};
        GLint sz = 0;
        GLenum ty = 0;
        get_au(prog, static_cast<GLuint>(u), sizeof name, nullptr, &sz, &ty, name);
        GLint l = get_uloc(prog, name);
        if (ty == GL_FLOAT_MAT4 && l >= 0) {
            float t[16] = {};
            get_uf(prog, l, t);
            if (std::strcmp(name, "g_WorldViewProjection") == 0) std::copy(t, t + 16, m);
            else {
                char b[160];
                std::snprintf(b, sizeof b, "%s=[%g %g | %g %g | t %g %g] ", name, t[0], t[1], t[4], t[5], t[12], t[13]);
                uni += b;
            }
        } else if ((ty == GL_FLOAT_VEC4 || ty == GL_FLOAT_VEC2) && l >= 0) {
            float v[4] = {};
            get_uf(prog, l, v);
            char b[128];
            std::snprintf(b, sizeof b, "%s=(%g,%g,%g,%g) ", name, v[0], v[1], v[2], v[3]);
            uni += b;
        }
    }
    LOGI("drawlog", "uniforms: %s", uni.c_str());
    LOGI("drawlog", "draw mode %u count %d prog %u tex %d pmv [%g %g %g %g | %g %g %g %g | %g %g %g %g | %g %g %g %g]", mode,
         count, prog, GetInt(GL_TEXTURE_BINDING_2D), m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7], m[8], m[9], m[10],
         m[11], m[12], m[13], m[14], m[15]);
    {
        static std::set<GLint> dumped;
        const GLint tex = GetInt(GL_TEXTURE_BINDING_2D);
        if (tex && dumped.insert(tex).second) {
            static auto lvl = reinterpret_cast<void(GL_APIENTRY*)(GLenum, GLint, GLenum, GLint*)>(GlProc("glGetTexLevelParameteriv"));
            static auto tpar = reinterpret_cast<void(GL_APIENTRY*)(GLenum, GLenum, GLint*)>(GlProc("glGetTexParameteriv"));
            static auto gen_fb = reinterpret_cast<void(GL_APIENTRY*)(GLsizei, GLuint*)>(GlProc("glGenFramebuffers"));
            static auto del_fb = reinterpret_cast<void(GL_APIENTRY*)(GLsizei, const GLuint*)>(GlProc("glDeleteFramebuffers"));
            static auto bind_fb = reinterpret_cast<void(GL_APIENTRY*)(GLenum, GLuint)>(GlProc("glBindFramebuffer"));
            static auto att = reinterpret_cast<void(GL_APIENTRY*)(GLenum, GLenum, GLenum, GLuint, GLint)>(GlProc("glFramebufferTexture2D"));
            static auto rd = reinterpret_cast<void(GL_APIENTRY*)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void*)>(GlProc("glReadPixels"));
            GLint w = 0, h = 0, fmt = 0, minf = 0, magf = 0;
            lvl(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &w);
            lvl(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &h);
            lvl(GL_TEXTURE_2D, 0, GL_TEXTURE_INTERNAL_FORMAT, &fmt);
            tpar(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, &minf);
            tpar(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, &magf);
            LOGI("drawlog", "texture %d: %dx%d fmt 0x%x min 0x%x mag 0x%x", tex, w, h, fmt, minf, magf);
            if (w > 0 && h > 0) {
                const GLint prev_fb = GetInt(GL_FRAMEBUFFER_BINDING);
                GLuint fb = 0;
                gen_fb(1, &fb);
                bind_fb(GL_FRAMEBUFFER, fb);
                att(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, static_cast<GLuint>(tex), 0);
                std::vector<uint8_t> px(static_cast<size_t>(w) * h * 4);
                rd(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
                bind_fb(GL_FRAMEBUFFER, static_cast<GLuint>(prev_fb));
                del_fb(1, &fb);
                char name[64];
                std::snprintf(name, sizeof name, "tex%d_%dx%d.rgba", tex, w, h);
                if (FILE* f = std::fopen(name, "wb")) {
                    std::fwrite(px.data(), 1, px.size(), f);
                    std::fclose(f);
                }
            }
        }
    }
    std::vector<uint32_t> idx;
    const int n = std::min<int>(count, 6);
    const GLint ebo = GetInt(GL_ELEMENT_ARRAY_BUFFER_BINDING);
    const GLint prev_abo = GetInt(GL_ARRAY_BUFFER_BINDING);
    const int isz = itype == GL_UNSIGNED_BYTE ? 1 : itype == GL_UNSIGNED_SHORT ? 2 : 4;
    if (indexed) {
        const uint8_t* src = nullptr;
        void* mp = nullptr;
        if (ebo) {
            mp = map(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLintptr>(ioff), n * isz, GL_MAP_READ_BIT);
            src = static_cast<const uint8_t*>(mp);
        } else {
            src = static_cast<const uint8_t*>(GuestPtr(ioff));
        }
        for (int i = 0; src && i < n; ++i)
            idx.push_back(isz == 1 ? src[i]
                          : isz == 2 ? reinterpret_cast<const uint16_t*>(src)[i]
                                     : reinterpret_cast<const uint32_t*>(src)[i]);
        if (mp) unmap(GL_ELEMENT_ARRAY_BUFFER);
    } else {
        for (int i = 0; i < n; ++i) idx.push_back(ioff + static_cast<uint32_t>(i));
    }
    uint32_t maxi = 0;
    for (uint32_t v : idx) maxi = std::max(maxi, v);
    for (GLuint a = 0; a < 6; ++a) {
        GLint en = 0, size = 0, type = 0, stride = 0, buf = 0, norm = 0;
        get_va(a, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &en);
        if (!en) continue;
        get_va(a, GL_VERTEX_ATTRIB_ARRAY_SIZE, &size);
        get_va(a, GL_VERTEX_ATTRIB_ARRAY_TYPE, &type);
        get_va(a, GL_VERTEX_ATTRIB_ARRAY_STRIDE, &stride);
        get_va(a, GL_VERTEX_ATTRIB_ARRAY_BUFFER_BINDING, &buf);
        get_va(a, GL_VERTEX_ATTRIB_ARRAY_NORMALIZED, &norm);
        void* ptr = nullptr;
        get_vap(a, GL_VERTEX_ATTRIB_ARRAY_POINTER, &ptr);
        const int csz = type == GL_FLOAT ? 4 : (type == GL_SHORT || type == GL_UNSIGNED_SHORT) ? 2 : 1;
        const int st = stride ? stride : csz * size;
        const uintptr_t off = reinterpret_cast<uintptr_t>(ptr);
        const size_t len = static_cast<size_t>(st) * (maxi + 1);
        const uint8_t* base = nullptr;
        void* mp = nullptr;
        if (buf) {
            bind(GL_ARRAY_BUFFER, static_cast<GLuint>(buf));
            mp = map(GL_ARRAY_BUFFER, static_cast<GLintptr>(off), static_cast<GLsizeiptr>(len), GL_MAP_READ_BIT);
            base = static_cast<const uint8_t*>(mp);
        } else {
            base = static_cast<const uint8_t*>(ptr);
        }
        std::string out;
        for (uint32_t v : idx) {
            if (!base) break;
            const uint8_t* e = base + static_cast<size_t>(st) * v;
            out += "(";
            for (int k = 0; k < size; ++k) {
                char b[32];
                double x = type == GL_FLOAT            ? reinterpret_cast<const float*>(e)[k]
                           : type == GL_SHORT          ? reinterpret_cast<const int16_t*>(e)[k]
                           : type == GL_UNSIGNED_SHORT ? reinterpret_cast<const uint16_t*>(e)[k]
                           : type == GL_BYTE           ? reinterpret_cast<const int8_t*>(e)[k]
                                                       : e[k];
                std::snprintf(b, sizeof b, k ? ",%g" : "%g", x);
                out += b;
            }
            out += ")";
        }
        if (mp) unmap(GL_ARRAY_BUFFER);
        LOGI("drawlog", "  attr %u size %d type 0x%x norm %d buf %d: %s", a, size, type, norm, buf, out.c_str());
    }
    bind(GL_ARRAY_BUFFER, static_cast<GLuint>(prev_abo));
}

// Scale the surface FBO into the window (aspect preserved, black bars).
void PresentSurface() {
    if (g_fsr && g_fsr_drew3d && !g_fsr_done) FsrRun();
    auto bind_fb = P<PFNGLBINDFRAMEBUFFERPROC>("glBindFramebuffer");
    auto blit = P<PFNGLBLITFRAMEBUFFERPROC>("glBlitFramebuffer");
    auto clear_color = P<PFNGLCLEARCOLORPROC>("glClearColor");
    auto clear = P<PFNGLCLEARPROC>("glClear");
    auto is_enabled = P<PFNGLISENABLEDPROC>("glIsEnabled");
    auto enable = P<PFNGLENABLEPROC>("glEnable");
    auto disable = P<PFNGLDISABLEPROC>("glDisable");
    auto get_floatv = P<PFNGLGETFLOATVPROC>("glGetFloatv");
    auto get_boolv = P<PFNGLGETBOOLEANVPROC>("glGetBooleanv");
    auto color_mask = P<PFNGLCOLORMASKPROC>("glColorMask");
    int dw = 0, dh = 0;
    SDL_GL_GetDrawableSize(g_window, &dw, &dh);
    int sw = SurfaceWidth(), sh = SurfaceHeight();
    if (dw <= 0 || dh <= 0) return;
    if (static_cast<int64_t>(dw) * sh > static_cast<int64_t>(dh) * sw) {  // window wider: bars left/right
        g_dst_h = dh;
        g_dst_w = static_cast<int>(static_cast<int64_t>(dh) * sw / sh);
    } else {
        g_dst_w = dw;
        g_dst_h = static_cast<int>(static_cast<int64_t>(dw) * sh / sw);
    }
    g_dst_x = (dw - g_dst_w) / 2;
    g_dst_y = (dh - g_dst_h) / 2;
    GLboolean scissor = is_enabled(GL_SCISSOR_TEST), cmask[4];
    GLfloat cc[4];
    get_floatv(GL_COLOR_CLEAR_VALUE, cc);
    get_boolv(GL_COLOR_WRITEMASK, cmask);
    disable(GL_SCISSOR_TEST);
    color_mask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    bind_fb(GL_FRAMEBUFFER, 0);
    clear_color(0, 0, 0, 1);
    clear(GL_COLOR_BUFFER_BIT);
    GLuint src = g_fbo;
    if (g_aa == AaKind::kMsaa || (g_aa == AaKind::kSsaa && !g_split)) {  // resolve / downsample first
        bind_fb(GL_READ_FRAMEBUFFER, g_fbo);
        bind_fb(GL_DRAW_FRAMEBUFFER, g_res_fbo);
        blit(0, 0, g_int_w, g_int_h, 0, 0, sw, sh, GL_COLOR_BUFFER_BIT,
             g_aa == AaKind::kMsaa ? GL_NEAREST : GL_LINEAR);
    }
    if (g_aa != AaKind::kOff) src = g_res_fbo;
    bind_fb(GL_READ_FRAMEBUFFER, src);
    bind_fb(GL_DRAW_FRAMEBUFFER, 0);
    bool same = g_dst_w == sw && g_dst_h == sh;
    blit(0, 0, sw, sh, g_dst_x, g_dst_y, g_dst_x + g_dst_w, g_dst_y + g_dst_h, GL_COLOR_BUFFER_BIT,
         same ? GL_NEAREST : GL_LINEAR);
    bind_fb(GL_FRAMEBUFFER, 0);
    clear_color(cc[0], cc[1], cc[2], cc[3]);
    color_mask(cmask[0], cmask[1], cmask[2], cmask[3]);
    if (scissor) enable(GL_SCISSOR_TEST);
}
}  // namespace

// Window (client) coordinates -> surface coordinates, through the letterbox.
void HostWindowToSurface(int wx, int wy, int* sx, int* sy) {
    int ww = 1, wh = 1, dw = 1, dh = 1;
    if (g_window) {
        SDL_GetWindowSize(g_window, &ww, &wh);
        SDL_GL_GetDrawableSize(g_window, &dw, &dh);
    }
    double px = static_cast<double>(wx) * dw / std::max(ww, 1), py = static_cast<double>(wy) * dh / std::max(wh, 1);
    if (g_dst_w <= 0 || g_dst_h <= 0) {
        *sx = static_cast<int>(px * SurfaceWidth() / std::max(dw, 1));
        *sy = static_cast<int>(py * SurfaceHeight() / std::max(dh, 1));
        return;
    }
    *sx = std::clamp(static_cast<int>((px - g_dst_x) * SurfaceWidth() / g_dst_w), 0, SurfaceWidth() - 1);
    *sy = std::clamp(static_cast<int>((py - g_dst_y) * SurfaceHeight() / g_dst_h), 0, SurfaceHeight() - 1);
}
int SurfaceWidth() { return g_surf_w ? g_surf_w : Config().width; }
int SurfaceHeight() { return g_surf_h ? g_surf_h : Config().height; }
void SurfaceSetSize(int w, int h) {
    g_surf_w = w;
    g_surf_h = h;
}

bool HostIsFullscreen() {
    return g_window && (SDL_GetWindowFlags(g_window) & SDL_WINDOW_FULLSCREEN_DESKTOP) == SDL_WINDOW_FULLSCREEN_DESKTOP;
}

void HostToggleFullscreen() {
    if (!g_window) return;
    const bool fs = (SDL_GetWindowFlags(g_window) & SDL_WINDOW_FULLSCREEN_DESKTOP) == SDL_WINDOW_FULLSCREEN_DESKTOP;
    SDL_SetWindowFullscreen(g_window, fs ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
    LOGI("host", "fullscreen %s", fs ? "off" : "on");
}

bool HostCreateGLWindow(std::string* err) {
    if (g_window) return true;
    g_gl_check = SDL_getenv("S3E_GLCHECK") != nullptr;
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    // Always GLES 3.0 (backward compatible with the game's GLES 2): AMD's driver hands out 3.2 for a 2.0
    // request anyway, ANGLE does not, and the motion-vector shaders (S3E_MV) are ESSL 3.00.
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    // Linear (non-sRGB) default framebuffer: AMD's ES-on-desktop context otherwise hands out an sRGB
    // backbuffer with write conversion on, re-encoding the game's sRGB colours (washed-out image:
    // measured 164->210, 79->151, 36->105 = linear->sRGB encode of the source PNG values).
    SDL_GL_SetAttribute(SDL_GL_FRAMEBUFFER_SRGB_CAPABLE, 0);
    int w = Config().width * std::max(Config().window_scale, 1), h = Config().height * std::max(Config().window_scale, 1);
    {
        // Keep the initial window inside the display's usable area (same aspect as the surface).
        SDL_Rect r{};
        if (SDL_GetDisplayUsableBounds(0, &r) == 0 && r.w > 0 && r.h > 0) {
            const int mw = r.w * 9 / 10, mh = r.h * 9 / 10;
            if (w > mw || h > mh) {
                const double k = std::min(static_cast<double>(mw) / w, static_cast<double>(mh) / h);
                w = static_cast<int>(w * k);
                h = static_cast<int>(h * k);
            }
        }
    }
    g_window = SDL_CreateWindow("The Sims 3", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, w, h,
                                SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE |
                                    (Config().fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0));
    if (!g_window) {
        *err = std::string("SDL_CreateWindow: ") + SDL_GetError();
        return false;
    }
    g_ctx = SDL_GL_CreateContext(g_window);
    if (!g_ctx) {
        *err = std::string("SDL_GL_CreateContext (GLES): ") + SDL_GetError();
        return false;
    }
    SDL_GL_MakeCurrent(g_window, g_ctx);
    // S3E_VSYNC=0: no vsync (benchmarks: shows the real cost per frame above the monitor rate)
    const char* vs = SDL_getenv("S3E_VSYNC");
    SDL_GL_SetSwapInterval(vs && *vs == '0' ? 0 : 1);
    if (!CreateSurfaceFbo(SurfaceWidth(), SurfaceHeight())) {
        *err = "surface FBO incomplete";
        return false;
    }
    {
        constexpr GLenum kFramebufferSrgb = 0x8DB9;  // GL_FRAMEBUFFER_SRGB(_EXT)
        auto disable = reinterpret_cast<void(GL_APIENTRY*)(GLenum)>(GlProc("glDisable"));
        auto get_error = reinterpret_cast<GLenum(GL_APIENTRY*)()>(GlProc("glGetError"));
        auto is_enabled = reinterpret_cast<GLboolean(GL_APIENTRY*)(GLenum)>(GlProc("glIsEnabled"));
        GLboolean was = is_enabled(kFramebufferSrgb);
        get_error();
        disable(kFramebufferSrgb);
        GLenum e = get_error();
        LOGI("gl", "GL_FRAMEBUFFER_SRGB was %s; disable -> %s", was ? "on" : "off", e ? "error (unsupported)" : "ok");
    }
    auto get_string = reinterpret_cast<const GLubyte*(GL_APIENTRY*)(GLenum)>(GlProc("glGetString"));
    LOGI("gl", "context: %s | %s | %s", get_string(GL_VERSION), get_string(GL_RENDERER),
         get_string(GL_SHADING_LANGUAGE_VERSION));
    g_current = true;
    return true;
}

namespace {
uint64_t g_frames = 0;
std::vector<std::string> g_shot_requests;
// S3E_SHOT=120,600: save the backbuffer of those frames as shot_<frame>.bmp (debugging aid).
void MaybeScreenshot() {
    static std::set<uint64_t> wanted = [] {
        std::set<uint64_t> s;
        if (const char* e = SDL_getenv("S3E_SHOT")) {
            std::string v = e;
            size_t pos = 0;
            while (pos < v.size()) {
                size_t comma = v.find(',', pos);
                s.insert(std::strtoull(v.substr(pos, comma - pos).c_str(), nullptr, 10));
                if (comma == std::string::npos) break;
                pos = comma + 1;
            }
        }
        return s;
    }();
    std::string name;
    if (!g_shot_requests.empty()) {
        name = g_shot_requests.front() + ".bmp";
        g_shot_requests.erase(g_shot_requests.begin());
    } else if (wanted.count(g_frames)) {
        name = "shot_" + std::to_string(g_frames) + ".bmp";
    } else {
        return;
    }
    static auto read_pixels = reinterpret_cast<void(GL_APIENTRY*)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void*)>(
        GlProc("glReadPixels"));
    static auto bind_fb = reinterpret_cast<void(GL_APIENTRY*)(GLenum, GLuint)>(GlProc("glBindFramebuffer"));
    int w = 0, h = 0;
    SDL_GL_GetDrawableSize(g_window, &w, &h);
    GLint prev_fb = GetInt(GL_FRAMEBUFFER_BINDING);
    bind_fb(GL_FRAMEBUFFER, 0);
    // S3E_SHOT_SURFACE=1: the game's image at surface size (after AA resolve), without window scaling
    // or overlay; for pixel comparisons (tools/aa_compare.py).
    if (const char* e = SDL_getenv("S3E_SHOT_SURFACE"); e && *e == '1') {
        w = SurfaceWidth(), h = SurfaceHeight();
        bind_fb(GL_FRAMEBUFFER, g_aa != AaKind::kOff ? g_res_fbo : g_fbo);
    }
    std::vector<uint8_t> px(static_cast<size_t>(w) * h * 4);
    read_pixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    bind_fb(GL_FRAMEBUFFER, static_cast<GLuint>(prev_fb));
    SDL_Surface* s = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ABGR8888);
    for (int y = 0; y < h; ++y)
        std::memcpy(static_cast<uint8_t*>(s->pixels) + static_cast<size_t>(y) * s->pitch,
                    px.data() + static_cast<size_t>(h - 1 - y) * w * 4, static_cast<size_t>(w) * 4);
    SDL_SaveBMP(s, name.c_str());
    SDL_FreeSurface(s);
    LOGI("gl", "frame %llu saved to %s", static_cast<unsigned long long>(g_frames), name.c_str());
}
}  // namespace

void HostRequestShot(const std::string& name) { g_shot_requests.push_back(name); }
uint64_t HostFrameCount() { return g_frames; }

namespace {
int g_fps_cap = -1;  // -1 = not read yet
}  // namespace

int HostFpsCap() {
    if (g_fps_cap < 0) {
        const char* e = SDL_getenv("S3E_FPS");
        g_fps_cap = std::max(0, e ? std::atoi(e) : Config().fps);
    }
    return g_fps_cap;
}

void HostSetFpsCap(int fps) {
    g_fps_cap = std::max(0, fps);
    LOGI("gl", "frame cap %d", g_fps_cap);
}

void HostSwap() {
    if (!g_window) return;
    const uint64_t t0 = SDL_GetPerformanceCounter();
    const double ns_per_tick = 1e9 / static_cast<double>(SDL_GetPerformanceFrequency());
    DrawLogFrameEnd();
    PresentSurface();
    if (g_mv_view) MvDebugView();
    static const bool shot_overlay = SDL_getenv("S3E_SHOT_OVERLAY") != nullptr;
    if (!shot_overlay) MaybeScreenshot();  // captures are overlay-free unless S3E_SHOT_OVERLAY is set
    int dw = 0, dh = 0;
    SDL_GL_GetDrawableSize(g_window, &dw, &dh);
    OverlayDraw(TheEmu(), dw, dh);
    if (shot_overlay) MaybeScreenshot();
    static bool antilag = [] {
        const char* e = SDL_getenv("S3E_ANTILAG");
        if (!(e ? *e == '1' : Config().antilag)) return false;
        std::string err;
        if (AntiLagInit(&err)) return true;
        LOGW("gl", "--antilag off: %s", err.c_str());
        return false;
    }();
    if (antilag) AntiLagMark(true);
    const uint64_t t1 = SDL_GetPerformanceCounter();
    SDL_GL_SwapWindow(g_window);
    const uint64_t t2 = SDL_GetPerformanceCounter();
    // latency proxy: start of the frame (after the INPUT mark) -> swap returned. With vsync and a full
    // queue the swap blocks; Anti-Lag moves that wait before the frame instead.
    static uint64_t frame_start = 0;
    static double lat_sum = 0;
    static uint64_t lat_n = 0;
    if (frame_start) {
        lat_sum += (t2 - frame_start) * ns_per_tick / 1e6;
        if (++lat_n % 1800 == 0)
            LOGI("gl", "latency proxy (frame start -> swap returned): %.2f ms avg over 1800 frames, anti-lag %s",
                 lat_sum / 1800, antilag ? "on" : "off"), lat_sum = 0;
    }
    PerfAdd(kPfPresentNs, (t1 - t0) * ns_per_tick);
    PerfAdd(kPfSwapNs, (t2 - t1) * ns_per_tick);
    // Frame cap (--fps / fps= in sims3port.ini / env S3E_FPS; default 60 like the phones' vsync;
    // 0 = uncapped, i.e. vsync). Above ~125 FPS the game's screen fade used to stall (dt/8 truncated
    // to 0); fixed by the screen-fade-dt patch (hle/game_patches.cpp, NOTES.md "Meta 144 FPS").
    {
        if (g_fps_cap < 0) {
            const char* e = SDL_getenv("S3E_FPS");
            g_fps_cap = std::max(0, e ? std::atoi(e) : Config().fps);
        }
        const int cap = g_fps_cap;
        static uint64_t next = 0;
        if (cap > 0) {
            const uint64_t freq = SDL_GetPerformanceFrequency(), period = freq / static_cast<uint64_t>(cap);
            uint64_t now = SDL_GetPerformanceCounter();
            if (next > now) {
                uint64_t wait_ms = (next - now) * 1000 / freq;
                if (wait_ms > 1) SDL_Delay(static_cast<uint32_t>(wait_ms - 1));
                while (SDL_GetPerformanceCounter() < next) {}
                now = SDL_GetPerformanceCounter();
            }
            next = (next && now - next < period) ? next + period : now + period;
        }
        PerfAdd(kPfCapNs, (SDL_GetPerformanceCounter() - t2) * ns_per_tick);
    }
    if (antilag) AntiLagMark(false);
    frame_start = SDL_GetPerformanceCounter();
    AaEndFrame();
    MvEndFrame();
    FsrEndFrame(g_frames + 1);
    P<PFNGLBINDFRAMEBUFFERPROC>("glBindFramebuffer")(GL_FRAMEBUFFER, MapFb(g_game_fb));
    if (g_aa == AaKind::kSsaa) AaApplyViewport(), AaApplyScissor();
    ++g_frames;
    if (g_frames % 600 == 0) LOGD("gl", "frame %llu", static_cast<unsigned long long>(g_frames));
}

// Modal text entry (s3eOSReadString): shows the last game frame with a prompt box and blocks the game
// thread like the phone's OS keyboard dialog did. Returns false when cancelled (Esc / window closed).
bool HostReadString(const std::string& title, const std::string& def, std::string* out) {
    if (const char* e = SDL_getenv("S3E_OSREADSTRING")) {  // tests: answer without a dialog
        *out = e;
        LOGI("input", "s3eOSReadString \"%s\" -> \"%s\" (S3E_OSREADSTRING)", title.c_str(), e);
        return true;
    }
    std::string text = def;
    bool ok = false, done = false;
    SDL_StartTextInput();
    while (!done) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT) {
                HostRequestQuit();
                done = true;
            } else if (ev.type == SDL_TEXTINPUT) {
                if (text.size() < 64) text += ev.text.text;
            } else if (ev.type == SDL_KEYDOWN) {
                SDL_Keycode k = ev.key.keysym.sym;
                if (k == SDLK_RETURN || k == SDLK_KP_ENTER) ok = done = true;
                else if (k == SDLK_ESCAPE) done = true;
                else if (k == SDLK_BACKSPACE && !text.empty()) {
                    size_t n = text.size() - 1;
                    while (n > 0 && (static_cast<unsigned char>(text[n]) & 0xC0) == 0x80) --n;  // whole UTF-8 char
                    text.erase(n);
                }
            }
        }
        if (!g_window) break;
        PresentSurface();
        int dw = 0, dh = 0;
        SDL_GL_GetDrawableSize(g_window, &dw, &dh);
        OverlayDrawPrompt(title, text, dw, dh);
        SDL_GL_SwapWindow(g_window);
        SDL_Delay(16);
    }
    SDL_StopTextInput();
    P<PFNGLBINDFRAMEBUFFERPROC>("glBindFramebuffer")(GL_FRAMEBUFFER, MapFb(g_game_fb));
    LOGI("input", "s3eOSReadString \"%s\" -> %s\"%s\"", title.c_str(), ok ? "" : "cancelled ", text.c_str());
    if (ok) *out = text;
    return ok;
}

// Port settings screen: same modal shape as HostReadString (last game frame + the screen on top; the
// game thread waits here).
void HostSettingsMenu() {
    if (!g_window) return;
    SettingsBegin();
    for (bool open = true; open;) {
        SDL_Event ev;
        while (open && SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT) {
                HostRequestQuit();
                open = false;
            } else if (!SettingsEvent(ev)) {
                open = false;
            }
        }
        std::string shot;
        if (open && !SettingsScriptStep(&shot)) open = false;
        PresentSurface();
        int dw = 0, dh = 0;
        SDL_GL_GetDrawableSize(g_window, &dw, &dh);
        if (open) SettingsDraw(dw, dh);
        if (!shot.empty()) {
            HostRequestShot(shot);
            MaybeScreenshot();
        }
        SDL_GL_SwapWindow(g_window);
        SDL_Delay(8);
    }
    SettingsEnd();
    P<PFNGLBINDFRAMEBUFFERPROC>("glBindFramebuffer")(GL_FRAMEBUFFER, MapFb(g_game_fb));
}

// ------------------------------------------------------------------------------------------- EGL
HLE(eglGetDisplay) { return kDisplay; }
HLE(eglInitialize) {
    if (c.u(1)) c.emu.W32(c.u(1), 1);
    if (c.u(2)) c.emu.W32(c.u(2), 4);
    return EGL_TRUE_;
}
HLE(eglTerminate) { return EGL_TRUE_; }
HLE(eglBindAPI) { return EGL_TRUE_; }
HLE(eglGetError) { return EGL_SUCCESS_; }

namespace {
// One config: RGBA8888, depth 24, stencil 8, window+pbuffer, ES1/ES2/ES3 renderable.
bool ConfigAttrib(uint32_t attr, int32_t* v) {
    switch (attr) {
        case 0x3020: *v = 32; return true;        // EGL_BUFFER_SIZE
        case 0x3021: *v = 8; return true;         // ALPHA
        case 0x3022: case 0x3023: case 0x3024: *v = 8; return true;  // B G R
        case 0x3025: *v = 24; return true;        // DEPTH
        case 0x3026: *v = 8; return true;         // STENCIL
        case 0x3027: *v = 0x3038; return true;    // CONFIG_CAVEAT = EGL_NONE
        case 0x3028: *v = 1; return true;         // CONFIG_ID
        case 0x3029: *v = 0; return true;         // LEVEL
        case 0x302A: case 0x302B: *v = 4096; return true;  // MAX_PBUFFER_HEIGHT/WIDTH
        case 0x302C: *v = 4096 * 4096; return true;
        case 0x302D: *v = 1; return true;         // NATIVE_RENDERABLE
        case 0x302E: *v = 1; return true;         // NATIVE_VISUAL_ID
        case 0x302F: *v = 0; return true;
        case 0x3031: *v = 0; return true;         // SAMPLES
        case 0x3032: *v = 0; return true;         // SAMPLE_BUFFERS
        case 0x3033: *v = 0x4 | 0x1; return true; // SURFACE_TYPE: WINDOW | PBUFFER
        case 0x3034: *v = 0x3038; return true;    // TRANSPARENT_TYPE
        case 0x3039: case 0x303A: *v = 0; return true;
        case 0x303B: *v = 0; return true;         // MIN_SWAP_INTERVAL
        case 0x303C: *v = 1; return true;
        case 0x303D: *v = 0; return true;         // LUMINANCE_SIZE
        case 0x303E: *v = 0; return true;
        case 0x303F: *v = 0x308E; return true;    // COLOR_BUFFER_TYPE = EGL_RGB_BUFFER
        case 0x3040: case 0x3042: *v = 0x1 | 0x4 | 0x40; return true;  // RENDERABLE/CONFORMANT: ES|ES2|ES3
        default: return false;
    }
}
}  // namespace

HLE(eglGetConfigs) {
    if (c.u(3)) c.emu.W32(c.u(3), 1);
    if (c.u(1) && c.i(2) > 0) c.emu.W32(c.u(1), 1);
    return EGL_TRUE_;
}

HLE(eglGetConfigAttrib) {
    int32_t v = 0;
    bool ok = ConfigAttrib(c.u(2), &v);
    if (!ok) LOGW("egl", "eglGetConfigAttrib(0x%x) unknown", c.u(2));
    if (c.u(3)) c.emu.W32(c.u(3), static_cast<uint32_t>(v));
    return ok ? EGL_TRUE_ : 0;
}

HLE(eglCreateContext) {
    uint32_t attribs = c.u(3);
    for (int i = 0; attribs && i < 32; i += 2) {
        uint32_t k = c.emu.R32(attribs + 4 * i);
        if (k == 0x3038) break;
        if (k == 0x3098) g_client_version = static_cast<int>(c.emu.R32(attribs + 4 * i + 4));  // CLIENT_VERSION
    }
    LOGI("egl", "eglCreateContext: client version %d", g_client_version);
    std::string err;
    if (!HostCreateGLWindow(&err)) {
        LOGE("egl", "%s", err.c_str());
        return 0;
    }
    return kContext;
}

HLE(eglCreateWindowSurface) {
    std::string err;
    if (!HostCreateGLWindow(&err)) {
        LOGE("egl", "%s", err.c_str());
        return 0;
    }
    return kSurface;
}

HLE(eglMakeCurrent) {
    if (!g_window) return EGL_TRUE_;
    if (c.u(3)) {
        SDL_GL_MakeCurrent(g_window, g_ctx);
        g_current = true;
    } else {
        g_current = false;  // keep the host context current: nothing else uses it
    }
    return EGL_TRUE_;
}

// ---- video on the TV (hle/tv_video.cpp) ----
GLuint g_tv_tex = 0;        // the game's texture holding texture_fx_tv_screen.m3g
uint32_t g_tv_drawn = 0;    // SDL ticks of the last draw with it bound
int g_tv_side = 0;          // size of what we uploaded (0 = still the game's 256x256 atlas)

void TvVideoBeforeDraw() {
    if (g_tv_tex && static_cast<GLuint>(GetInt(GL_TEXTURE_BINDING_2D)) == g_tv_tex) g_tv_drawn = SDL_GetTicks();
}

void TvVideoUpload() {
    if (!g_tv_tex) return;
    const bool visible = SDL_GetTicks() - g_tv_drawn < 400;
    int side = 0;
    const uint8_t* px = TvVideoTick(visible, &side);
    if (!px) return;
    static auto bind = reinterpret_cast<void(GL_APIENTRY*)(GLenum, GLuint)>(GlProc("glBindTexture"));
    static auto image = reinterpret_cast<void(GL_APIENTRY*)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*)>(GlProc("glTexImage2D"));
    static auto sub = reinterpret_cast<void(GL_APIENTRY*)(GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const void*)>(GlProc("glTexSubImage2D"));
    static auto param = reinterpret_cast<void(GL_APIENTRY*)(GLenum, GLenum, GLint)>(GlProc("glTexParameteri"));
    static auto store = reinterpret_cast<void(GL_APIENTRY*)(GLenum, GLint)>(GlProc("glPixelStorei"));
    const GLint prev = GetInt(GL_TEXTURE_BINDING_2D), align = GetInt(GL_UNPACK_ALIGNMENT);
    bind(GL_TEXTURE_2D, g_tv_tex);
    store(GL_UNPACK_ALIGNMENT, 1);
    if (g_tv_side != side) {
        image(GL_TEXTURE_2D, 0, GL_RGB, side, side, 0, GL_RGB, GL_UNSIGNED_BYTE, px);
        param(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);  // the bigger level 0 has no mipmaps
        param(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        g_tv_side = side;
        LOGI("tv", "texture %u now %dx%d", g_tv_tex, side, side);
    } else {
        sub(GL_TEXTURE_2D, 0, 0, 0, side, side, GL_RGB, GL_UNSIGNED_BYTE, px);
    }
    store(GL_UNPACK_ALIGNMENT, align);
    if (SDL_getenv("S3E_TV_DEBUG")) {  // research: one converted frame and the screen, ~4 s into the video
        static int n = 0;
        if (++n == 100) {
            if (FILE* fp = std::fopen("tv_frame.rgb", "wb")) std::fwrite(px, 3, static_cast<size_t>(side) * side, fp), std::fclose(fp);
            HostRequestShot("tv_screen");
            LOGI("tv", "debug: tv_frame.rgb (%dx%d RGB, bottom-up) and screenshot written", side, side);
        }
    }
    bind(GL_TEXTURE_2D, static_cast<GLuint>(prev));
    GlCheck("tv video upload");
}

// glTexImage2D: generated thunk moved here (tools/gen_gl.py MANUAL) to spot the TV atlas.
HLE(glTexImage2D) {
    static auto fn = reinterpret_cast<void(GL_APIENTRY*)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*)>(GlProc("glTexImage2D"));
    const void* data = GuestPtr(c.u(8));
    if (TvVideoEnabled() && c.i(1) == 0) {
        const GLuint bound = static_cast<GLuint>(GetInt(GL_TEXTURE_BINDING_2D));
        if (TvVideoIsAtlas(c.i(3), c.i(4), c.u(6), c.u(7), data)) {
            g_tv_tex = bound, g_tv_side = 0;
            LOGI("tv", "TV atlas uploaded to texture %u", bound);
        } else if (SDL_getenv("S3E_TV_DEBUG")) {
            const uint8_t* b = static_cast<const uint8_t*>(data);
            LOGI("tv", "upload %dx%d fmt 0x%x type 0x%x tex %u: %02x %02x %02x %02x", c.i(3), c.i(4), c.u(6), c.u(7), bound,
                 b ? b[0] : 0, b ? b[1] : 0, b ? b[2] : 0, b ? b[3] : 0);
            if (bound == g_tv_tex) g_tv_tex = 0;
            if (b && c.u(7) == 0x8363) {
                char fn2[64];
                std::snprintf(fn2, sizeof fn2, "tex%u_%dx%d.565", bound, c.i(3), c.i(4));
                if (FILE* fp = std::fopen(fn2, "wb")) std::fwrite(b, 2, static_cast<size_t>(c.i(3)) * c.i(4), fp), std::fclose(fp);
            }
        } else if (bound == g_tv_tex) {
            g_tv_tex = 0;  // the name was reused for something else
        }
    }
    fn(c.u(0), c.i(1), c.i(2), c.i(3), c.i(4), c.i(5), c.u(6), c.u(7), data);
    GlCheck("glTexImage2D");
    return 0;
}

HLE(eglSwapBuffers) {
    TvVideoUpload();
    HostSwap();
    HostPump();  // the loading loop swaps without yielding: keep the window responsive
    return EGL_TRUE_;
}

HLE(eglDestroySurface) { return EGL_TRUE_; }
HLE(eglDestroyContext) { return EGL_TRUE_; }
HLE(eglGetCurrentContext) { return g_current ? kContext : 0; }
HLE(eglGetCurrentDisplay) { return g_current ? kDisplay : 0; }
HLE(eglGetCurrentSurface) { return g_current ? kSurface : 0; }

HLE(eglQueryContext) {
    int32_t v = 0;
    switch (c.u(2)) {
        case 0x3098: v = g_client_version; break;  // EGL_CONTEXT_CLIENT_VERSION
        case 0x3028: v = 1; break;                 // EGL_CONFIG_ID
        case 0x3097: v = 0x30A0; break;            // EGL_CONTEXT_CLIENT_TYPE = EGL_OPENGL_ES_API
        case 0x3086: v = 0x3084; break;            // EGL_RENDER_BUFFER = EGL_BACK_BUFFER
        default: LOGW("egl", "eglQueryContext(0x%x)", c.u(2));
    }
    if (c.u(3)) c.emu.W32(c.u(3), static_cast<uint32_t>(v));
    return EGL_TRUE_;
}

HLE(eglQueryString) {
    switch (c.u(1)) {
        case 0x3053: return c.emu.StaticString("Sims3Port");
        case 0x3054: return c.emu.StaticString("1.4 Sims3Port");
        case 0x3055: return c.emu.StaticString("");
        case 0x308D: return c.emu.StaticString("OpenGL_ES");
        default: return 0;
    }
}

// Entry points the game asks for at runtime: hand back our trampoline when it is an import.
HLE(eglGetProcAddress) {
    std::string name = c.emu.Str(c.u(0));
    const auto& imps = c.emu.Imports();
    std::string core = name;
    for (const char* suffix : {"OES", "EXT", "ARB", "KHR"}) {
        size_t n = std::strlen(suffix);
        if (core.size() > n && core.compare(core.size() - n, n, suffix) == 0) core.resize(core.size() - n);
    }
    for (const std::string& want : {name, core})
        for (uint32_t i = 0; i < imps.size(); ++i)
            if (imps[i].name == want) {
                LOGD("egl", "eglGetProcAddress(\"%s\") -> import %s", name.c_str(), want.c_str());
                return gmap::kThunkBase + i * 8;
            }
    LOGW("egl", "eglGetProcAddress(\"%s\") -> NULL", name.c_str());
    return 0;
}

// ------------------------------------------------------------------------------------------- s3eGL
HLE(s3eGLGetNativeWindow) { return 1; }
HLE(s3eGLGetInt) {
    switch (c.u(0)) {
        case 0: return 0x200;   // S3E_GL_VERSION (GLES 2.0)
        case 1: return 0x104;   // S3E_EGL_VERSION (1.4)
        case 2: return 0;       // S3E_GL_MUST_SUSPEND
        default: return static_cast<uint32_t>(-1);
    }
}
HLE(s3eGLRegister) {
    CallbackRegister("GL", c.u(0), c.u(1), c.u(2));
    return 0;
}
HLE(s3eGLUnRegister) {
    CallbackUnregister("GL", c.u(0), c.u(1));
    return 0;
}

// --------------------------------------------------------------------------------------- s3eSurface
HLE(s3eSurfaceGetInt) {
    switch (c.u(0)) {
        case 0x00: case 0x10: return static_cast<uint32_t>(SurfaceWidth());   // WIDTH / DEVICE_WIDTH
        case 0x01: case 0x11: return static_cast<uint32_t>(SurfaceHeight());  // HEIGHT / DEVICE_HEIGHT
        case 0x02: return static_cast<uint32_t>(SurfaceWidth() * 2);           // PITCH (RGB565)
        // DEVICE_WIDTH/HEIGHT: runtime so:0xa0f90 reads separate globals for 4/5; key names per
        // docs/kb/api/s3eSurface.md (community: boz-vita, OlhaGatito port, shadowfight2-vita).
        case 0x04: return static_cast<uint32_t>(SurfaceWidth());
        case 0x05: return static_cast<uint32_t>(SurfaceHeight());
        case 0x09: return 0;
        case 0x0a: return 1;
        default:
            LOGD("surface", "s3eSurfaceGetInt(0x%x) -> 0", c.u(0));
            return 0;
    }
}

HLE(s3eSurfacePtr) {
    if (!g_soft_surface) g_soft_surface = c.emu.Alloc(static_cast<uint32_t>(SurfaceWidth() * SurfaceHeight() * 2));
    return g_soft_surface;
}
HLE(s3eSurfaceShow) { return 0; }
HLE(s3eSurfaceSetup) { return 0; }
HLE(s3eSurfaceRegister) {
    CallbackRegister("Surface", c.u(0), c.u(1), c.u(2));
    return 0;
}
HLE(s3eSurfaceUnRegister) {
    CallbackUnregister("Surface", c.u(0), c.u(1));
    return 0;
}

// --------------------------------------------------------------------------------- GL (hand-written)
HLE(glGetError) {
    static auto fn = reinterpret_cast<GLenum(GL_APIENTRY*)()>(GlProc("glGetError"));
    return fn ? fn() : 0;
}

namespace {
// Extensions the game may see: only ones without entry points (or whose entry points map onto imported
// core functions), like a mid-2010s Android GLES2 device. Everything else (KHR_debug, timer queries,
// mapbuffer...) is hidden, because IwGL fetches and calls extension entry points blindly.
const char* const kExtWhitelist[] = {
    "GL_OES_depth24", "GL_OES_depth32", "GL_OES_depth_texture", "GL_OES_packed_depth_stencil",
    "GL_OES_rgb8_rgba8", "GL_OES_element_index_uint", "GL_OES_texture_npot", "GL_OES_standard_derivatives",
    "GL_OES_vertex_half_float", "GL_OES_texture_half_float", "GL_OES_texture_float",
    "GL_OES_texture_half_float_linear", "GL_OES_texture_float_linear", "GL_OES_vertex_array_object",
    "GL_EXT_texture_format_BGRA8888", "GL_EXT_texture_compression_dxt1", "GL_EXT_texture_compression_s3tc",
    "GL_EXT_texture_filter_anisotropic", "GL_EXT_read_format_bgra", "GL_OES_fbo_render_mipmap",
    "GL_OES_compressed_ETC1_RGB8_texture",
};

std::string FilteredExtensions(const char* host) {
    std::set<std::string> have;
    std::string h = host ? host : "";
    size_t pos = 0;
    while (pos < h.size()) {
        size_t e = h.find(' ', pos);
        if (e == std::string::npos) e = h.size();
        if (e > pos) have.insert(h.substr(pos, e - pos));
        pos = e + 1;
    }
    std::string out;
    for (const char* x : kExtWhitelist) {
        // ETC1 is decoded by any ES3 driver as ETC2 (glCompressedTexImage2D remaps the format).
        if (have.count(x) || std::strcmp(x, "GL_OES_compressed_ETC1_RGB8_texture") == 0) {
            if (!out.empty()) out += ' ';
            out += x;
        }
    }
    return out;
}
}  // namespace

HLE(glGetString) {
    static auto fn = reinterpret_cast<const GLubyte*(GL_APIENTRY*)(GLenum)>(GlProc("glGetString"));
    const char* s = fn ? reinterpret_cast<const char*>(fn(c.u(0))) : nullptr;
    if (!s) return 0;
    std::string str = c.u(0) == GL_EXTENSIONS ? FilteredExtensions(s) : std::string(s);
    LOGI("gl", "glGetString(0x%x) -> %.200s", c.u(0), str.c_str());
    return c.emu.StaticString(str);
}

HLE(glShaderSource) {
    static auto fn = reinterpret_cast<void(GL_APIENTRY*)(GLuint, GLsizei, const GLchar* const*, const GLint*)>(
        GlProc("glShaderSource"));
    GLsizei n = c.i(1);
    std::vector<const GLchar*> ptrs(static_cast<size_t>(n > 0 ? n : 0));
    for (GLsizei i = 0; i < n; ++i)
        ptrs[static_cast<size_t>(i)] = static_cast<const GLchar*>(GuestPtr(c.emu.R32(c.u(2) + 4 * i)));
    const GLint* lens = static_cast<const GLint*>(GuestPtr(c.u(3)));
    std::string src;
    for (GLsizei i = 0; i < n; ++i) {
        const GLchar* p = ptrs[static_cast<size_t>(i)];
        if (!p) continue;
        if (lens && lens[i] >= 0) src.append(p, static_cast<size_t>(lens[i]));
        else src += p;
    }
    // Alpha-tested shader -> alpha-to-coverage under MSAA. IwGx's default fragment shader carries the
    // `discard` text in every variant; it only alpha-tests when ALPHA_TEST is defined.
    const bool iwgx = src.find("performAlphaTest") != std::string::npos;
    g_sh_discard[c.u(0)] = iwgx ? src.find("#define ALPHA_TEST") != std::string::npos
                                : src.find("discard") != std::string::npos;
    if (SDL_getenv("S3E_DUMP_SHADERS")) {  // debugging: shader<N>.glsl in the run directory
        if (FILE* f = std::fopen(("shader" + std::to_string(c.u(0)) + ".glsl").c_str(), "wb")) {
            std::fwrite(src.data(), 1, src.size(), f);
            std::fclose(f);
        }
    }
    if (g_aa == AaKind::kMsaa && g_sh_discard[c.u(0)])
        LOGI("gl", "MSAA: shader %u has discard (alpha-to-coverage when drawn without blending)", c.u(0));
    if (g_mv) {
        auto ty = g_shader_type.find(c.u(0));
        const std::string mv = ty == g_shader_type.end() ? std::string() : MvInject(src, ty->second);
        if (!mv.empty()) {
            const GLchar* one = mv.c_str();
            fn(c.u(0), 1, &one, nullptr);
            GlCheck("glShaderSource");
            return 0;
        }
        LOGW("gl", "motion vectors: shader %u left as is", c.u(0));
    }
    fn(c.u(0), n, ptrs.data(), lens);
    GlCheck("glShaderSource");
    return 0;
}

HLE(glTransformFeedbackVaryings) {
    static auto fn = reinterpret_cast<void(GL_APIENTRY*)(GLuint, GLsizei, const GLchar* const*, GLenum)>(
        GlProc("glTransformFeedbackVaryings"));
    GLsizei n = c.i(1);
    std::vector<const GLchar*> ptrs(static_cast<size_t>(n > 0 ? n : 0));
    for (GLsizei i = 0; i < n; ++i)
        ptrs[static_cast<size_t>(i)] = static_cast<const GLchar*>(GuestPtr(c.emu.R32(c.u(2) + 4 * i)));
    fn(c.u(0), n, ptrs.data(), c.u(3));
    return 0;
}

// Pointer args that are buffer offsets while a buffer object is bound.
HLE(glVertexAttribPointer) {
    static auto fn = reinterpret_cast<void(GL_APIENTRY*)(GLuint, GLint, GLenum, GLboolean, GLsizei, const void*)>(
        GlProc("glVertexAttribPointer"));
    uint32_t p = c.u(5);
    if (c.u(0) < 8) {
        ClientAttr& ca = g_client_attr[c.u(0)];
        ca.guest = GetInt(GL_ARRAY_BUFFER_BINDING) ? 0 : p;
        ca.size = c.i(1), ca.type = c.u(2), ca.stride = c.i(4);
    }
    const void* ptr = GetInt(GL_ARRAY_BUFFER_BINDING) ? reinterpret_cast<const void*>(static_cast<uintptr_t>(p)) : GuestPtr(p);
    fn(c.u(0), c.i(1), c.u(2), static_cast<GLboolean>(c.u(3)), c.i(4), ptr);
    GlCheck("glVertexAttribPointer");
    return 0;
}

HLE(glVertexAttribIPointer) {
    static auto fn = reinterpret_cast<void(GL_APIENTRY*)(GLuint, GLint, GLenum, GLsizei, const void*)>(
        GlProc("glVertexAttribIPointer"));
    uint32_t p = c.u(4);
    const void* ptr = GetInt(GL_ARRAY_BUFFER_BINDING) ? reinterpret_cast<const void*>(static_cast<uintptr_t>(p)) : GuestPtr(p);
    fn(c.u(0), c.i(1), c.u(2), c.i(3), ptr);
    return 0;
}

HLE(glDrawElements) {
    static auto fn = reinterpret_cast<void(GL_APIENTRY*)(GLenum, GLsizei, GLenum, const void*)>(GlProc("glDrawElements"));
    uint32_t p = c.u(3);
    const void* ptr =
        GetInt(GL_ELEMENT_ARRAY_BUFFER_BINDING) ? reinterpret_cast<const void*>(static_cast<uintptr_t>(p)) : GuestPtr(p);
    AaBeforeDraw();
    FsrBeforeDraw();
    MvBeforeDraw(c.u(0), c.i(1), p);
    TvVideoBeforeDraw();
    DrawLog(c.u(0), c.i(1), c.u(2), p, true);
    fn(c.u(0), c.i(1), c.u(2), ptr);
    PerfAdd(kPfIndices, c.i(1));
    GlCheck("glDrawElements");
    return 0;
}

// Framebuffer 0 is the surface FBO (see PresentSurface).
HLE(glBindFramebuffer) {
    static auto fn = P<PFNGLBINDFRAMEBUFFERPROC>("glBindFramebuffer");
    GLenum target = c.u(0);
    GLuint fb = c.u(1);
    if (target == GL_FRAMEBUFFER || target == GL_DRAW_FRAMEBUFFER) g_game_fb = fb;
    fn(target, MapFb(fb));
    return 0;
}

HLE(glIsFramebuffer) {
    static auto fn = P<PFNGLISFRAMEBUFFERPROC>("glIsFramebuffer");
    return c.u(0) == g_fbo || (g_res_fbo && c.u(0) == g_res_fbo) ? 0 : fn(c.u(0));
}

// ---- anti-aliasing state tracking (see AaBeforeDraw) ----
HLE(glEnable) {
    static auto fn = P<PFNGLENABLEPROC>("glEnable");
    const GLenum cap = c.u(0);
    if (cap == GL_BLEND) g_blend = true;
    else if (cap == GL_DEPTH_TEST) g_depth_test = true;
    fn(cap);
    return 0;
}
HLE(glDisable) {
    static auto fn = P<PFNGLDISABLEPROC>("glDisable");
    const GLenum cap = c.u(0);
    if (cap == GL_BLEND) g_blend = false;
    else if (cap == GL_DEPTH_TEST) g_depth_test = false;
    fn(cap);
    return 0;
}
HLE(glViewport) {
    g_vp[0] = c.i(0), g_vp[1] = c.i(1), g_vp[2] = c.i(2), g_vp[3] = c.i(3);
    AaApplyViewport();
    return 0;
}
HLE(glScissor) {
    g_sc[0] = c.i(0), g_sc[1] = c.i(1), g_sc[2] = c.i(2), g_sc[3] = c.i(3);
    AaApplyScissor();
    return 0;
}
HLE(glAttachShader) {
    static auto fn = P<PFNGLATTACHSHADERPROC>("glAttachShader");
    if (g_sh_discard[c.u(1)]) g_prog_discard[c.u(0)] = true;
    fn(c.u(0), c.u(1));
    GlCheck("glAttachShader");
    return 0;
}
HLE(glCreateShader) {
    static auto fn = P<PFNGLCREATESHADERPROC>("glCreateShader");
    const GLuint sh = fn(c.u(0));
    g_shader_type[sh] = c.u(0);
    return sh;
}
HLE(glLinkProgram) {
    static auto fn = P<PFNGLLINKPROGRAMPROC>("glLinkProgram");
    static auto loc = P<PFNGLGETUNIFORMLOCATIONPROC>("glGetUniformLocation");
    fn(c.u(0));
    GlCheck("glLinkProgram");
    if (g_mv) {
        MvProg pi;
        pi.pmv = loc(c.u(0), "inPMVMat");
        if (pi.pmv < 0) pi.pmv = loc(c.u(0), "g_WorldViewProjection");
        pi.reproj = loc(c.u(0), "s3e_reproj");
        pi.jitter = loc(c.u(0), "s3e_jitter");
        g_mv_prog[c.u(0)] = pi;
    }
    return 0;
}
HLE(glUniformMatrix4fv) {
    static auto fn = P<PFNGLUNIFORMMATRIX4FVPROC>("glUniformMatrix4fv");
    const GLfloat* v = static_cast<const GLfloat*>(GuestPtr(c.u(3)));
    if (g_mv && v && c.i(1) >= 1) {
        auto it = g_mv_prog.find(g_cur_prog);
        if (it != g_mv_prog.end() && it->second.pmv >= 0 && it->second.pmv == c.i(0))
            std::copy(v, v + 16, it->second.pmv_val);  // the game never sets transpose (GLES 2 forbids it)
    }
    fn(c.i(0), c.i(1), static_cast<GLboolean>(c.u(2)), v);
    GlCheck("glUniformMatrix4fv");
    return 0;
}
HLE(glUseProgram) {
    static auto fn = P<PFNGLUSEPROGRAMPROC>("glUseProgram");
    g_cur_prog = c.u(0);
    auto it = g_prog_discard.find(c.u(0));
    g_cur_discard = it != g_prog_discard.end() && it->second;
    fn(c.u(0));
    GlCheck("glUseProgram");
    return 0;
}
HLE(glDrawArrays) {
    static auto fn = P<PFNGLDRAWARRAYSPROC>("glDrawArrays");
    if (c.i(2) == 4) FishingArrowScan(c.emu, c.i(1));
    AaBeforeDraw();
    FsrBeforeDraw();
    MvBeforeDraw(c.u(0), c.i(2), 0x100000000ull + c.u(1));
    TvVideoBeforeDraw();
    DrawLog(c.u(0), c.i(2), 0, c.u(1), false);
    fn(c.u(0), c.i(1), c.i(2));
    GlCheck("glDrawArrays");
    return 0;
}

HLE(glGetIntegerv) {
    static auto fn = P<PFNGLGETINTEGERVPROC>("glGetIntegerv");
    GLenum pname = c.u(0);
    GLint* out = static_cast<GLint*>(GuestPtr(c.u(1)));
    if (!out) return 0;
    fn(pname, out);
    if ((pname == GL_FRAMEBUFFER_BINDING || pname == GL_READ_FRAMEBUFFER_BINDING) &&
        (static_cast<GLuint>(*out) == g_fbo || (g_res_fbo && static_cast<GLuint>(*out) == g_res_fbo)))
        *out = 0;
    if (pname == GL_VIEWPORT) std::copy(g_vp, g_vp + 4, out);       // unscaled, as the game set them
    if (pname == GL_SCISSOR_BOX) std::copy(g_sc, g_sc + 4, out);
    return 0;
}

#include "generated/gl_thunks.inc"

}  // namespace s3e
