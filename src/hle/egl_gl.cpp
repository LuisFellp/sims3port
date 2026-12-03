// SPDX-License-Identifier: GPL-2.0-or-later
// EGL (emulated on SDL2), s3eSurface, s3eGL and the GLES 2/3 passthrough.
// Host context: OpenGL ES via SDL (WGL_EXT_create_context_es2_profile on desktop drivers).
#include <SDL.h>

#define GL_GLES_PROTOTYPES 0
#include <GLES3/gl32.h>

#include <cstring>
#include <set>
#include <string>
#include <vector>

#include "emu.h"
#include "host.h"
#include "log.h"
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
int SurfaceWidth() { return Config().width; }
int SurfaceHeight() { return Config().height; }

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
    int w = Config().width * Config().window_scale, h = Config().height * Config().window_scale;
    g_window = SDL_CreateWindow("The Sims 3", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, w, h, SDL_WINDOW_OPENGL);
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
    SDL_GL_SetSwapInterval(1);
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

void HostSwap() {
    if (!g_window) return;
    static const bool shot_overlay = SDL_getenv("S3E_SHOT_OVERLAY") != nullptr;
    if (!shot_overlay) MaybeScreenshot();  // captures are overlay-free unless S3E_SHOT_OVERLAY is set
    int dw = 0, dh = 0;
    SDL_GL_GetDrawableSize(g_window, &dw, &dh);
    OverlayDraw(TheEmu(), dw, dh);
    if (shot_overlay) MaybeScreenshot();
    SDL_GL_SwapWindow(g_window);
    ++g_frames;
    if (g_frames % 600 == 0) LOGD("gl", "frame %llu", static_cast<unsigned long long>(g_frames));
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
    fn(c.u(0), n, ptrs.data(), static_cast<const GLint*>(GuestPtr(c.u(3))));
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
    fn(c.u(0), c.i(1), c.u(2), ptr);
    GlCheck("glDrawElements");
    return 0;
}

#include "generated/gl_thunks.inc"

}  // namespace s3e
