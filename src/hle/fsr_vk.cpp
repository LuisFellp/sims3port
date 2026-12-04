// SPDX-License-Identifier: GPL-2.0-or-later
// AMD FSR upscaler (FidelityFX SDK 2.4 API) on ANGLE's own Vulkan device (--renderer vulkan --fsr).
// NOTES.md "Plano da fase futura" phase E; inputs in docs/kb/fsr-sdk-inputs.md section 10.
//
// The scene colour, depth, motion vectors (S3E_MV shaders) and the FSR output are GL textures; each is
// exported as a VkImage through EGL_ANGLE_vulkan_image. FSR is recorded into our own command buffer
// and submitted on ANGLE's queue (EGL_ANGLE_device_vulkan) between glReleaseTexturesANGLE and
// glAcquireTexturesANGLE, which hand the images and their layouts back and forth. ANGLE stores GL
// textures bottom row first, so FSR sees the image upside down; colour, depth and motion vectors are all
// flipped the same way, so the GL-convention motion vectors (+y up) need no sign change.
#include "fsr.h"

#include <windows.h>

#include <SDL.h>
#define GL_GLES_PROTOTYPES 0
#include <GLES3/gl32.h>

#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>

#include <ffx_api.h>
#include <ffx_api_types.h>
#include <ffx_upscale.h>
#include <vk/ffx_api_vk.h>

#include <cmath>
#include <cstring>
#include <filesystem>
#include <string>

#include "log.h"
#include "host.h"

namespace s3e {
namespace {

// ---- EGL (declared here: the port does not otherwise use EGL headers) ----
using EGLDisplay = void*;
using EGLContext = void*;
using EGLImage = void*;
using EGLDeviceEXT = void*;
using EGLAttrib = intptr_t;
using EGLint = int32_t;
using EGLBoolean = unsigned;
constexpr EGLint kEglNone = 0x3038, kEglExtensions = 0x3055, kEglGlTexture2D = 0x30B1;
constexpr EGLint kEglDevice = 0x322C;
constexpr EGLint kEglVkInstance = 0x34A9, kEglVkPhysicalDevice = 0x34AB, kEglVkDevice = 0x34AC,
                 kEglVkQueue = 0x34AF, kEglVkQueueFamily = 0x34D0, kEglVkGetInstanceProcAddr = 0x34D1;
using PfnGetProc = void*(__stdcall*)(const char*);
using PfnGetCurrentDisplay = EGLDisplay(__stdcall*)();
using PfnGetCurrentContext = EGLContext(__stdcall*)();
using PfnQueryString = const char*(__stdcall*)(EGLDisplay, EGLint);
using PfnQueryDisplayAttrib = EGLBoolean(__stdcall*)(EGLDisplay, EGLint, EGLAttrib*);
using PfnQueryDeviceAttrib = EGLBoolean(__stdcall*)(EGLDeviceEXT, EGLint, EGLAttrib*);
using PfnQueryDeviceString = const char*(__stdcall*)(EGLDeviceEXT, EGLint);
using PfnCreateImage = EGLImage(__stdcall*)(EGLDisplay, EGLContext, unsigned, void*, const EGLint*);
using PfnExportVkImage = EGLBoolean(__stdcall*)(EGLDisplay, EGLImage, void*, void*);
using PfnLockQueue = void(__stdcall*)(EGLDisplay);
using PfnAcquireTextures = void(GL_APIENTRY*)(GLuint, const GLuint*, const GLenum*);
using PfnReleaseTextures = void(GL_APIENTRY*)(GLuint, const GLuint*, GLenum*);

// GL_EXT_semaphore layout enums <-> VkImageLayout
constexpr GLenum kGlLayoutGeneral = 0x958D, kGlLayoutColorAttachment = 0x958E,
                 kGlLayoutDepthStencilAttachment = 0x958F, kGlLayoutDepthStencilReadOnly = 0x9590,
                 kGlLayoutShaderReadOnly = 0x9591, kGlLayoutTransferSrc = 0x9592, kGlLayoutTransferDst = 0x9593,
                 kGlLayoutDepthReadOnlyStencilAttachment = 0x9530,
                 kGlLayoutDepthAttachmentStencilReadOnly = 0x9531;
VkImageLayout VkLayout(GLenum l) {
    switch (l) {
        case kGlLayoutGeneral: return VK_IMAGE_LAYOUT_GENERAL;
        case kGlLayoutColorAttachment: return VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        case kGlLayoutDepthStencilAttachment: return VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        case kGlLayoutDepthStencilReadOnly: return VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
        case kGlLayoutShaderReadOnly: return VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        case kGlLayoutTransferSrc: return VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        case kGlLayoutTransferDst: return VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        case kGlLayoutDepthReadOnlyStencilAttachment: return VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_STENCIL_ATTACHMENT_OPTIMAL;
        case kGlLayoutDepthAttachmentStencilReadOnly: return VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_STENCIL_READ_ONLY_OPTIMAL;
        default: return VK_IMAGE_LAYOUT_UNDEFINED;
    }
}

struct Img {
    GLuint tex = 0;
    VkImage image = VK_NULL_HANDLE;
    VkImageCreateInfo info{};
    VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT;
};
enum { kColor, kDepth, kMv, kOut, kImgs };

struct State {
    bool ok = false;
    EGLDisplay dpy = nullptr;
    PfnLockQueue lock = nullptr, unlock = nullptr;
    PfnAcquireTextures acquire = nullptr;
    PfnReleaseTextures release = nullptr;
    VkDevice dev = VK_NULL_HANDLE;
    VkQueue queue = VK_NULL_HANDLE;
    uint32_t family = 0;
    PFN_vkCreateCommandPool vkCreateCommandPool = nullptr;
    PFN_vkAllocateCommandBuffers vkAllocateCommandBuffers = nullptr;
    PFN_vkBeginCommandBuffer vkBeginCommandBuffer = nullptr;
    PFN_vkEndCommandBuffer vkEndCommandBuffer = nullptr;
    PFN_vkCmdPipelineBarrier vkCmdPipelineBarrier = nullptr;
    PFN_vkQueueSubmit vkQueueSubmit = nullptr;
    PFN_vkCreateFence vkCreateFence = nullptr;
    PFN_vkWaitForFences vkWaitForFences = nullptr;
    PFN_vkResetFences vkResetFences = nullptr;
    PFN_vkResetCommandBuffer vkResetCommandBuffer = nullptr;
    VkCommandPool pool = VK_NULL_HANDLE;
    static constexpr int kRing = 3;
    VkCommandBuffer cmd[kRing] = {};
    VkFence fence[kRing] = {};
    bool fence_used[kRing] = {};
    int ring = 0;
    PfnFfxCreateContext ffxCreateContext = nullptr;
    PfnFfxDestroyContext ffxDestroyContext = nullptr;
    PfnFfxDispatch ffxDispatch = nullptr;
    PfnFfxQuery ffxQuery = nullptr;
    ffxContext ctx = nullptr;
    Img img[kImgs];
    int w = 0, h = 0;
    int32_t phases = 8;
    float jx = 0, jy = 0;  // this frame's jitter, pixels
    uint64_t dispatches = 0, failures = 0;
    bool sharpen = false;
    float sharpness = 0.f;
} g;

void FfxMessage(uint32_t type, const wchar_t* msg) {
    char buf[512];
    WideCharToMultiByte(CP_UTF8, 0, msg, -1, buf, sizeof buf, nullptr, nullptr);
    LOGW("fsr", "FFX %s: %s", type == FFX_API_MESSAGE_TYPE_ERROR ? "error" : "warning", buf);
}

bool Fail(std::string* err, const std::string& why) {
    *err = why;
    return false;
}

}  // namespace

bool FsrActive() { return g.ok; }

bool FsrInit(int w, int h, const unsigned tex[4], std::string* err) {
    // EGL / ANGLE
    HMODULE egl = GetModuleHandleA("libEGL.dll");
    if (!egl) return Fail(err, "libEGL.dll (ANGLE) not loaded: --fsr needs --renderer vulkan");
    auto get_proc = reinterpret_cast<PfnGetProc>(GetProcAddress(egl, "eglGetProcAddress"));
    auto cur_dpy = reinterpret_cast<PfnGetCurrentDisplay>(GetProcAddress(egl, "eglGetCurrentDisplay"));
    auto cur_ctx = reinterpret_cast<PfnGetCurrentContext>(GetProcAddress(egl, "eglGetCurrentContext"));
    auto query_string = reinterpret_cast<PfnQueryString>(GetProcAddress(egl, "eglQueryString"));
    if (!get_proc || !cur_dpy || !cur_ctx || !query_string) return Fail(err, "libEGL.dll without core entry points");
    g.dpy = cur_dpy();
    const char* ext = query_string(g.dpy, kEglExtensions);
    if (!ext || !std::strstr(ext, "EGL_ANGLE_vulkan_image"))
        return Fail(err, "EGL_ANGLE_vulkan_image missing (not the ANGLE Vulkan backend?)");
    auto query_display = reinterpret_cast<PfnQueryDisplayAttrib>(get_proc("eglQueryDisplayAttribEXT"));
    auto query_device = reinterpret_cast<PfnQueryDeviceAttrib>(get_proc("eglQueryDeviceAttribEXT"));
    auto create_image = reinterpret_cast<PfnCreateImage>(get_proc("eglCreateImageKHR"));
    auto export_image = reinterpret_cast<PfnExportVkImage>(get_proc("eglExportVkImageANGLE"));
    g.lock = reinterpret_cast<PfnLockQueue>(get_proc("eglLockVulkanQueueANGLE"));
    g.unlock = reinterpret_cast<PfnLockQueue>(get_proc("eglUnlockVulkanQueueANGLE"));
    g.acquire = reinterpret_cast<PfnAcquireTextures>(SDL_GL_GetProcAddress("glAcquireTexturesANGLE"));
    g.release = reinterpret_cast<PfnReleaseTextures>(SDL_GL_GetProcAddress("glReleaseTexturesANGLE"));
    if (!query_display || !query_device || !create_image || !export_image || !g.lock || !g.unlock || !g.acquire ||
        !g.release)
        return Fail(err, "ANGLE interop entry points missing (EGL_ANGLE_device_vulkan / GL_ANGLE_vulkan_image)");
    EGLAttrib device = 0, a = 0;
    if (!query_display(g.dpy, kEglDevice, &device) || !device) return Fail(err, "no EGL device");
    auto dev_attr = [&](EGLint name) {
        EGLAttrib v = 0;
        return query_device(reinterpret_cast<EGLDeviceEXT>(device), name, &v) ? v : 0;
    };
    VkInstance inst = reinterpret_cast<VkInstance>(dev_attr(kEglVkInstance));
    VkPhysicalDevice phys = reinterpret_cast<VkPhysicalDevice>(dev_attr(kEglVkPhysicalDevice));
    g.dev = reinterpret_cast<VkDevice>(dev_attr(kEglVkDevice));
    g.queue = reinterpret_cast<VkQueue>(dev_attr(kEglVkQueue));
    g.family = static_cast<uint32_t>(dev_attr(kEglVkQueueFamily));
    auto gipa = reinterpret_cast<PFN_vkGetInstanceProcAddr>(dev_attr(kEglVkGetInstanceProcAddr));
    (void)a;
    if (!inst || !phys || !g.dev || !g.queue || !gipa) return Fail(err, "EGL_ANGLE_device_vulkan gave no device");
    auto gdpa = reinterpret_cast<PFN_vkGetDeviceProcAddr>(gipa(inst, "vkGetDeviceProcAddr"));
#define LOADVK(n) g.n = reinterpret_cast<PFN_##n>(gdpa(g.dev, #n)); if (!g.n) return Fail(err, #n " missing")
    LOADVK(vkCreateCommandPool);
    LOADVK(vkAllocateCommandBuffers);
    LOADVK(vkBeginCommandBuffer);
    LOADVK(vkEndCommandBuffer);
    LOADVK(vkCmdPipelineBarrier);
    LOADVK(vkQueueSubmit);
    LOADVK(vkCreateFence);
    LOADVK(vkWaitForFences);
    LOADVK(vkResetFences);
    LOADVK(vkResetCommandBuffer);
#undef LOADVK

    // textures -> VkImages. The output must be a storage image: binding it as a GL image once makes ANGLE
    // create it with VK_IMAGE_USAGE_STORAGE_BIT (TextureVk::respecifyImageStorageIfNecessary).
    auto bind_image = reinterpret_cast<void(GL_APIENTRY*)(GLuint, GLuint, GLint, GLboolean, GLint, GLenum, GLenum)>(
        SDL_GL_GetProcAddress("glBindImageTexture"));
    auto bind_tex = reinterpret_cast<void(GL_APIENTRY*)(GLenum, GLuint)>(SDL_GL_GetProcAddress("glBindTexture"));
    auto tex_param = reinterpret_cast<void(GL_APIENTRY*)(GLenum, GLenum, GLint)>(SDL_GL_GetProcAddress("glTexParameteri"));
    if (!bind_image) return Fail(err, "glBindImageTexture missing (GLES 3.1)");
    // Binding alone only marks the texture; ANGLE recreates the image at the next use as an image, so
    // one tiny compute dispatch writes to it before the export.
    {
        auto gp = [](const char* n) { return SDL_GL_GetProcAddress(n); };
        auto create_shader = reinterpret_cast<GLuint(GL_APIENTRY*)(GLenum)>(gp("glCreateShader"));
        auto shader_source = reinterpret_cast<void(GL_APIENTRY*)(GLuint, GLsizei, const GLchar* const*, const GLint*)>(
            gp("glShaderSource"));
        auto compile = reinterpret_cast<void(GL_APIENTRY*)(GLuint)>(gp("glCompileShader"));
        auto create_program = reinterpret_cast<GLuint(GL_APIENTRY*)()>(gp("glCreateProgram"));
        auto attach = reinterpret_cast<void(GL_APIENTRY*)(GLuint, GLuint)>(gp("glAttachShader"));
        auto link = reinterpret_cast<void(GL_APIENTRY*)(GLuint)>(gp("glLinkProgram"));
        auto use = reinterpret_cast<void(GL_APIENTRY*)(GLuint)>(gp("glUseProgram"));
        auto get_iv = reinterpret_cast<void(GL_APIENTRY*)(GLenum, GLint*)>(gp("glGetIntegerv"));
        auto dispatch = reinterpret_cast<void(GL_APIENTRY*)(GLuint, GLuint, GLuint)>(gp("glDispatchCompute"));
        auto barrier = reinterpret_cast<void(GL_APIENTRY*)(GLbitfield)>(gp("glMemoryBarrier"));
        auto finish = reinterpret_cast<void(GL_APIENTRY*)()>(gp("glFinish"));
        if (!dispatch) return Fail(err, "glDispatchCompute missing (GLES 3.1)");
        const char* cs = "#version 310 es\nlayout(local_size_x = 1) in;\n"
                         "layout(rgba8, binding = 0) writeonly uniform highp image2D o;\n"
                         "void main() { imageStore(o, ivec2(0), vec4(0.0)); }\n";
        GLuint sh = create_shader(GL_COMPUTE_SHADER);
        shader_source(sh, 1, &cs, nullptr);
        compile(sh);
        GLuint prog = create_program();
        attach(prog, sh);
        link(prog);
        GLint prev = 0;
        get_iv(GL_CURRENT_PROGRAM, &prev);
        use(prog);
        bind_image(0, tex[kOut], 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA8);
        dispatch(1, 1, 1);
        barrier(GL_ALL_BARRIER_BITS);
        bind_image(0, 0, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA8);
        use(static_cast<GLuint>(prev));
        finish();
    }
    for (int i = 0; i < kImgs; ++i) {  // EGLImage sources must be complete: no mipmaps
        bind_tex(GL_TEXTURE_2D, tex[i]);
        tex_param(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        tex_param(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    }
    bind_tex(GL_TEXTURE_2D, 0);
    for (int i = 0; i < kImgs; ++i) {
        Img& im = g.img[i];
        im.tex = tex[i];
        const EGLint attrs[] = {kEglNone};
        EGLImage ei = create_image(g.dpy, cur_ctx(), kEglGlTexture2D,
                                   reinterpret_cast<void*>(static_cast<uintptr_t>(tex[i])), attrs);
        if (!ei || !export_image(g.dpy, ei, &im.image, &im.info) || !im.image)
            return Fail(err, "eglExportVkImageANGLE failed for texture " + std::to_string(i));
        if (i == kDepth) im.aspect = VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
        LOGI("fsr", "image %d: VkFormat %d %ux%u usage 0x%x flags 0x%x", i, im.info.format, im.info.extent.width,
             im.info.extent.height, im.info.usage, im.info.flags);
    }
    if (!(g.img[kOut].info.usage & VK_IMAGE_USAGE_STORAGE_BIT)) return Fail(err, "output image is not a storage image");

    // command buffers
    VkCommandPoolCreateInfo pci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    pci.queueFamilyIndex = g.family;
    if (g.vkCreateCommandPool(g.dev, &pci, nullptr, &g.pool) != VK_SUCCESS) return Fail(err, "vkCreateCommandPool");
    VkCommandBufferAllocateInfo cai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    cai.commandPool = g.pool;
    cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    cai.commandBufferCount = State::kRing;
    if (g.vkAllocateCommandBuffers(g.dev, &cai, g.cmd) != VK_SUCCESS) return Fail(err, "vkAllocateCommandBuffers");
    for (auto& f : g.fence) {
        VkFenceCreateInfo fci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        if (g.vkCreateFence(g.dev, &fci, nullptr, &f) != VK_SUCCESS) return Fail(err, "vkCreateFence");
    }

    // FidelityFX loader (signed AMD DLLs next to the exe)
    char exe[MAX_PATH] = {};
    GetModuleFileNameA(nullptr, exe, MAX_PATH);
    const std::string dll = (std::filesystem::path(exe).parent_path() / "amd_fidelityfx_loader_vk.dll").string();
    HMODULE ffx = LoadLibraryA(dll.c_str());
    if (!ffx) return Fail(err, "amd_fidelityfx_loader_vk.dll not found next to the exe");
    g.ffxCreateContext = reinterpret_cast<PfnFfxCreateContext>(GetProcAddress(ffx, "ffxCreateContext"));
    g.ffxDestroyContext = reinterpret_cast<PfnFfxDestroyContext>(GetProcAddress(ffx, "ffxDestroyContext"));
    g.ffxDispatch = reinterpret_cast<PfnFfxDispatch>(GetProcAddress(ffx, "ffxDispatch"));
    g.ffxQuery = reinterpret_cast<PfnFfxQuery>(GetProcAddress(ffx, "ffxQuery"));
    if (!g.ffxCreateContext || !g.ffxDispatch || !g.ffxQuery) return Fail(err, "FFX loader without entry points");

    ffxCreateBackendVKDesc be{};
    be.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_VK;
    be.deviceContext.vkDevice = g.dev;
    be.deviceContext.vkPhysicalDevice = phys;
    be.deviceContext.vkDeviceProcAddr = gdpa;
    ffxCreateContextDescUpscale up{};
    up.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
    up.header.pNext = &be.header;
    up.flags = 0;
    if (const char* e = SDL_getenv("S3E_FSR_DEBUG"); e && *e == '1')
        up.flags |= FFX_UPSCALE_ENABLE_DEBUG_CHECKING;
    up.maxRenderSize = {static_cast<uint32_t>(w), static_cast<uint32_t>(h)};
    up.maxUpscaleSize = {static_cast<uint32_t>(w), static_cast<uint32_t>(h)};
    up.fpMessage = FfxMessage;
    // available upscaler versions; S3E_FSR_VERSION=<name prefix> (e.g. 4) picks one
    ffxOverrideVersion ov{};
    {
        uint64_t n = 16, ids[16] = {};
        const char* names[16] = {};
        VkDeviceContext dc{g.dev, phys, gdpa};
        ffxQueryDescGetVersions gv{};
        gv.header.type = FFX_API_QUERY_DESC_TYPE_GET_VERSIONS;
        gv.createDescType = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
        gv.device = &dc;
        gv.outputCount = &n;
        gv.versionIds = ids;
        gv.versionNames = names;
        g.ffxQuery(nullptr, &gv.header);
        // Default 3.1: FSR 4 (4.1.2, ML) adds ~500 MB to the process against ~45 MB for 3.1.6, for a
        // small gain on this game's 720p image (NOTES.md "Fase futura"). "fsr = 4" (--fsr4) selects it;
        // S3E_FSR_VERSION=<name prefix> overrides both.
        const char* want = SDL_getenv("S3E_FSR_VERSION");
        if (!want) want = Config().fsr4 ? "4" : "3.1";
        std::string list;
        for (uint64_t i = 0; i < n && i < 16; ++i) {
            list += std::string(i ? ", " : "") + (names[i] ? names[i] : "?");
            if (want && names[i] && !ov.versionId && std::strncmp(names[i], want, std::strlen(want)) == 0)
                ov.versionId = ids[i];
        }
        LOGI("fsr", "upscaler versions: %s", list.c_str());
        if (want && !ov.versionId) LOGW("fsr", "S3E_FSR_VERSION=%s not available: newest used", want);
        if (ov.versionId) {
            ov.header.type = FFX_API_DESC_TYPE_OVERRIDE_VERSION;
            be.header.pNext = &ov.header;
        }
    }
    g.lock(g.dpy);
    const ffxReturnCode_t rc = g.ffxCreateContext(&g.ctx, &up.header, nullptr);
    g.unlock(g.dpy);
    if (rc != FFX_API_RETURN_OK) return Fail(err, "ffxCreateContext(upscale) failed: " + std::to_string(rc));
    ffxQueryGetProviderVersion ver{};
    ver.header.type = FFX_API_QUERY_DESC_TYPE_GET_PROVIDER_VERSION;
    g.ffxQuery(&g.ctx, &ver.header);
    ffxQueryDescUpscaleGetJitterPhaseCount pc{};
    pc.header.type = FFX_API_QUERY_DESC_TYPE_UPSCALE_GETJITTERPHASECOUNT;
    pc.renderWidth = static_cast<uint32_t>(w);
    pc.displayWidth = static_cast<uint32_t>(w);
    pc.pOutPhaseCount = &g.phases;
    g.ffxQuery(&g.ctx, &pc.header);
    if (const char* e = SDL_getenv("S3E_FSR_SHARPNESS")) {
        g.sharpness = static_cast<float>(std::atof(e));
        g.sharpen = g.sharpness > 0.f;
    }
    g.w = w, g.h = h;
    g.ok = true;
    LOGI("fsr", "FSR upscaler ready: %s (provider 0x%llx), NativeAA %dx%d, jitter phases %d, sharpness %.2f",
         ver.versionName ? ver.versionName : "?", static_cast<unsigned long long>(ver.versionId), w, h, g.phases,
         g.sharpness);
    return true;
}

void FsrJitter(uint64_t frame, float* ndc_x, float* ndc_y) {
    if (!g.ok) {
        *ndc_x = *ndc_y = 0;
        return;
    }
    ffxQueryDescUpscaleGetJitterOffset jo{};
    jo.header.type = FFX_API_QUERY_DESC_TYPE_UPSCALE_GETJITTEROFFSET;
    jo.index = static_cast<int32_t>(frame % static_cast<uint64_t>(std::max(g.phases, 1)));
    jo.phaseCount = g.phases;
    jo.pOutX = &g.jx;
    jo.pOutY = &g.jy;
    g.ffxQuery(&g.ctx, &jo.header);
    // pixels -> GL clip-space offset. FSR's +y (image rows) is GL's +y here (see the top of the file).
    *ndc_x = 2.f * g.jx / static_cast<float>(g.w);
    *ndc_y = 2.f * g.jy / static_cast<float>(g.h);
}

bool FsrDispatch(float dt_ms, bool reset) {
    if (!g.ok) return false;
    GLuint texs[kImgs];
    GLenum gl_layouts[kImgs];
    for (int i = 0; i < kImgs; ++i) texs[i] = g.img[i].tex;
    const uint64_t q0 = SDL_GetPerformanceCounter();
    g.release(kImgs, texs, gl_layouts);  // flushes GL; returns the layout each image is in
    const uint64_t q1 = SDL_GetPerformanceCounter();

    const int slot = g.ring;
    g.ring = (g.ring + 1) % State::kRing;
    if (g.fence_used[slot]) {
        g.vkWaitForFences(g.dev, 1, &g.fence[slot], VK_TRUE, UINT64_MAX);
        g.vkResetFences(g.dev, 1, &g.fence[slot]);
    }
    const uint64_t q2 = SDL_GetPerformanceCounter();
    VkCommandBuffer cb = g.cmd[slot];
    g.vkResetCommandBuffer(cb, 0);
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    g.vkBeginCommandBuffer(cb, &bi);

    VkImageLayout want[kImgs] = {VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                                 VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL};
    VkImageMemoryBarrier bar[kImgs];
    for (int i = 0; i < kImgs; ++i) {
        VkImageMemoryBarrier& b = bar[i];
        b = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        b.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
        b.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
        b.oldLayout = i == kOut ? VK_IMAGE_LAYOUT_UNDEFINED : VkLayout(gl_layouts[i]);  // output fully overwritten
        b.newLayout = want[i];
        b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.image = g.img[i].image;
        b.subresourceRange = {g.img[i].aspect, 0, 1, 0, 1};
    }
    g.vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr,
                           0, nullptr, kImgs, bar);

    auto res = [&](int i, uint32_t state) {
        VkImageCreateInfo info = g.img[i].info;
        static const bool srgb_view = [] { const char* e = SDL_getenv("S3E_FSR_SRGBVIEW"); return e && *e == '1'; }();
        if (!srgb_view) info.flags &= ~VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT;  // ANGLE's sRGB-view flag; data is UNORM
        return ffxApiGetResourceVK(reinterpret_cast<void*>(g.img[i].image),
                                   ffxApiGetImageResourceDescriptionVK(g.img[i].image, info, 0), state);
    };
    ffxDispatchDescUpscale d{};
    d.header.type = FFX_API_DISPATCH_DESC_TYPE_UPSCALE;
    d.commandList = cb;
    d.color = res(kColor, FFX_API_RESOURCE_STATE_PIXEL_COMPUTE_READ);
    d.depth = res(kDepth, FFX_API_RESOURCE_STATE_PIXEL_COMPUTE_READ);
    d.motionVectors = res(kMv, FFX_API_RESOURCE_STATE_PIXEL_COMPUTE_READ);
    d.output = res(kOut, FFX_API_RESOURCE_STATE_UNORDERED_ACCESS);
    d.jitterOffset = {g.jx, g.jy};
    d.motionVectorScale = {static_cast<float>(g.w), static_cast<float>(g.h)};
    d.renderSize = {static_cast<uint32_t>(g.w), static_cast<uint32_t>(g.h)};
    d.upscaleSize = d.renderSize;
    d.enableSharpening = g.sharpen;
    d.sharpness = g.sharpness;
    d.frameTimeDelta = dt_ms;
    d.preExposure = 1.f;
    d.reset = reset;
    d.cameraNear = 0.1f;  // the game's projection is not decoded; FSR uses these for depth-based weights
    d.cameraFar = 1000.f;
    d.cameraFovAngleVertical = 0.8f;
    d.viewSpaceToMetersFactor = 1.f;
    static const bool nonlinear = [] { const char* e = SDL_getenv("S3E_FSR_NONLINEAR"); return e && *e == '1'; }();  // the game's colours behave as linear input (measured)
    d.flags = nonlinear ? FFX_UPSCALE_FLAG_NON_LINEAR_COLOR_SRGB : 0;
    if (const char* e = SDL_getenv("S3E_FSR_DEBUG_VIEW"); e && *e == '1') d.flags |= FFX_UPSCALE_FLAG_DRAW_DEBUG_VIEW;
    const ffxReturnCode_t rc = g.ffxDispatch(&g.ctx, &d.header);
    if (rc != FFX_API_RETURN_OK && g.failures++ < 5) LOGW("fsr", "ffxDispatch failed: %u", rc);

    // hand everything back in the layouts GL is told about below
    for (int i = 0; i < kImgs; ++i) {
        bar[i].oldLayout = want[i];
        bar[i].newLayout = want[i];
    }
    g.vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr,
                           0, nullptr, kImgs, bar);
    g.vkEndCommandBuffer(cb);
    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cb;
    g.lock(g.dpy);
    const VkResult vr = g.vkQueueSubmit(g.queue, 1, &si, g.fence[slot]);
    g.unlock(g.dpy);
    g.fence_used[slot] = vr == VK_SUCCESS;
    if (vr != VK_SUCCESS && g.failures++ < 5) LOGW("fsr", "vkQueueSubmit failed: %d", vr);

    const GLenum back[kImgs] = {kGlLayoutShaderReadOnly, kGlLayoutShaderReadOnly, kGlLayoutShaderReadOnly,
                                kGlLayoutGeneral};
    const uint64_t q3 = SDL_GetPerformanceCounter();
    g.acquire(kImgs, texs, back);
    const uint64_t q4 = SDL_GetPerformanceCounter();
    static double t_rel = 0, t_wait = 0, t_rec = 0, t_acq = 0;
    const double ms = 1000.0 / static_cast<double>(SDL_GetPerformanceFrequency());
    t_rel += (q1 - q0) * ms, t_wait += (q2 - q1) * ms, t_rec += (q3 - q2) * ms, t_acq += (q4 - q3) * ms;
    ++g.dispatches;
    if (g.dispatches % 1800 == 0) {
        LOGI("fsr", "per dispatch (ms): release %.3f, fence wait %.3f, record+submit %.3f, acquire %.3f",
             t_rel / 1800, t_wait / 1800, t_rec / 1800, t_acq / 1800);
        t_rel = t_wait = t_rec = t_acq = 0;
    }
    return rc == FFX_API_RETURN_OK && vr == VK_SUCCESS;
}

uint64_t FsrDispatchCount() { return g.dispatches; }

// ---- Anti-Lag 2 (--antilag): VK_AMD_anti_lag on ANGLE's device (enabled by tools/build_angle.ps1's patch) ----
namespace {
PFN_vkAntiLagUpdateAMD g_antilag = nullptr;
VkDevice g_antilag_dev = VK_NULL_HANDLE;
uint64_t g_antilag_frame = 0;
}  // namespace

bool AntiLagInit(std::string* err) {
    HMODULE egl = GetModuleHandleA("libEGL.dll");
    if (!egl) return Fail(err, "needs --renderer vulkan (ANGLE)");
    auto get_proc = reinterpret_cast<PfnGetProc>(GetProcAddress(egl, "eglGetProcAddress"));
    auto cur_dpy = reinterpret_cast<PfnGetCurrentDisplay>(GetProcAddress(egl, "eglGetCurrentDisplay"));
    auto query_display = reinterpret_cast<PfnQueryDisplayAttrib>(get_proc("eglQueryDisplayAttribEXT"));
    auto query_device = reinterpret_cast<PfnQueryDeviceAttrib>(get_proc("eglQueryDeviceAttribEXT"));
    auto query_device_string = reinterpret_cast<PfnQueryDeviceString>(get_proc("eglQueryDeviceStringEXT"));
    EGLAttrib device = 0;
    if (!query_display || !query_device || !query_display(cur_dpy(), kEglDevice, &device) || !device)
        return Fail(err, "no EGL device (not the ANGLE Vulkan backend?)");
    auto attr = [&](EGLint name) {
        EGLAttrib v = 0;
        return query_device(reinterpret_cast<EGLDeviceEXT>(device), name, &v) ? v : 0;
    };
    constexpr EGLint kEglVkDeviceExtensions = 0x34AD;
    (void)query_device_string;
    bool found = false;  // a null-terminated array of the extension names enabled on ANGLE's VkDevice
    if (auto list = reinterpret_cast<const char* const*>(attr(kEglVkDeviceExtensions)))
        for (; *list; ++list) found = found || std::strcmp(*list, "VK_AMD_anti_lag") == 0;
    if (!found)
        return Fail(err, "VK_AMD_anti_lag not enabled on ANGLE's device (driver or ANGLE build without the patch)");
    VkInstance inst = reinterpret_cast<VkInstance>(attr(kEglVkInstance));
    g_antilag_dev = reinterpret_cast<VkDevice>(attr(kEglVkDevice));
    auto gipa = reinterpret_cast<PFN_vkGetInstanceProcAddr>(attr(kEglVkGetInstanceProcAddr));
    if (!inst || !g_antilag_dev || !gipa) return Fail(err, "EGL_ANGLE_device_vulkan gave no device");
    auto gdpa = reinterpret_cast<PFN_vkGetDeviceProcAddr>(gipa(inst, "vkGetDeviceProcAddr"));
    g_antilag = reinterpret_cast<PFN_vkAntiLagUpdateAMD>(gdpa(g_antilag_dev, "vkAntiLagUpdateAMD"));
    if (!g_antilag) return Fail(err, "vkAntiLagUpdateAMD missing");
    LOGI("fsr", "Anti-Lag 2 (VK_AMD_anti_lag) on");
    return true;
}

void AntiLagMark(bool present) {
    if (!g_antilag) return;
    if (!present) ++g_antilag_frame;
    VkAntiLagPresentationInfoAMD pi{VK_STRUCTURE_TYPE_ANTI_LAG_PRESENTATION_INFO_AMD};
    pi.stage = present ? VK_ANTI_LAG_STAGE_PRESENT_AMD : VK_ANTI_LAG_STAGE_INPUT_AMD;
    pi.frameIndex = g_antilag_frame;
    VkAntiLagDataAMD d{VK_STRUCTURE_TYPE_ANTI_LAG_DATA_AMD};
    d.mode = VK_ANTI_LAG_MODE_ON_AMD;
    d.maxFPS = 0;
    d.pPresentationInfo = &pi;
    g_antilag(g_antilag_dev, &d);  // the INPUT call sleeps as needed to cut queued latency
}

}  // namespace s3e
