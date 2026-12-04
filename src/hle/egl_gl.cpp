// SPDX-License-Identifier: GPL-2.0-or-later
// EGL (emulated on SDL2), s3eSurface, s3eGL and the GLES 2/3 passthrough.
// Host context: OpenGL ES via SDL (WGL_EXT_create_context_es2_profile on desktop drivers).
#include <SDL.h>

#define GL_GLES_PROTOTYPES 0
#include <GLES3/gl32.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <vector>

#include "emu.h"
#include "host.h"
#include "log.h"
#include "perf.h"
#include "overlay.h"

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
    LOGI("gl", "surface FBO %dx%d (render %dx%d, %s%s): %s", w, h, g_int_w, g_int_h,
         g_aa == AaKind::kMsaa ? "MSAA x" : g_aa == AaKind::kSsaa ? "SSAA x" : "no AA",
         g_aa == AaKind::kOff ? "" : std::to_string(g_aa == AaKind::kMsaa ? samples : g_aa_n).c_str(),
         ok ? "complete" : "INCOMPLETE");
    g_vp[2] = g_sc[2] = w;
    g_vp[3] = g_sc[3] = h;
    return ok;
}

// Scale the surface FBO into the window (aspect preserved, black bars).
void PresentSurface() {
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
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, g_client_version >= 3 ? 3 : 2);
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

void HostSetFpsCap(int fps) {
    g_fps_cap = std::max(0, fps);
    LOGI("gl", "frame cap %d", g_fps_cap);
}

void HostSwap() {
    if (!g_window) return;
    const uint64_t t0 = SDL_GetPerformanceCounter();
    const double ns_per_tick = 1e9 / static_cast<double>(SDL_GetPerformanceFrequency());
    PresentSurface();
    static const bool shot_overlay = SDL_getenv("S3E_SHOT_OVERLAY") != nullptr;
    if (!shot_overlay) MaybeScreenshot();  // captures are overlay-free unless S3E_SHOT_OVERLAY is set
    int dw = 0, dh = 0;
    SDL_GL_GetDrawableSize(g_window, &dw, &dh);
    OverlayDraw(TheEmu(), dw, dh);
    if (shot_overlay) MaybeScreenshot();
    const uint64_t t1 = SDL_GetPerformanceCounter();
    SDL_GL_SwapWindow(g_window);
    const uint64_t t2 = SDL_GetPerformanceCounter();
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
    AaEndFrame();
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

HLE(eglSwapBuffers) {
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
HLE(glUseProgram) {
    static auto fn = P<PFNGLUSEPROGRAMPROC>("glUseProgram");
    auto it = g_prog_discard.find(c.u(0));
    g_cur_discard = it != g_prog_discard.end() && it->second;
    fn(c.u(0));
    GlCheck("glUseProgram");
    return 0;
}
HLE(glDrawArrays) {
    static auto fn = P<PFNGLDRAWARRAYSPROC>("glDrawArrays");
    AaBeforeDraw();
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
