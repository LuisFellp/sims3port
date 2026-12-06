// SPDX-License-Identifier: GPL-2.0-or-later
#include "host.h"

#include <SDL.h>
#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>

#include "emu.h"
#include "log.h"
#include "mods.h"
#include "perf.h"
#include "overlay.h"
#include "settings_menu.h"

namespace s3e {

void InputHandleEvent(const SDL_Event& ev);   // hle/input.cpp
void InputFrameBegin();                       // hle/input.cpp
void InputInjectTouch(bool down, int x, int y);  // hle/input.cpp
void InputInjectBack(bool down);                 // hle/input.cpp
void InputInjectMove(int x, int y);              // hle/input.cpp

namespace {
HostConfig g_cfg;
Emu* g_emu = nullptr;
bool g_quit = false;
std::chrono::steady_clock::time_point g_start;
std::map<std::pair<std::string, uint32_t>, std::vector<GuestCallback>> g_callbacks;
PointerState g_pointer;
uint8_t g_keys[256];

struct Timer {
    uint64_t due;
    uint32_t fn, user;
};
std::vector<Timer> g_timers;
}  // namespace

const HostConfig& Config() { return g_cfg; }
Emu& TheEmu() { return *g_emu; }
PointerState& Pointer() { return g_pointer; }
uint8_t* KeyStates() { return g_keys; }

uint64_t HostMs() {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - g_start).count());
}

bool HostInit(Emu& emu, const HostConfig& cfg, std::string* err) {
    g_emu = &emu;
    g_cfg = cfg;
    g_start = std::chrono::steady_clock::now();
    if (g_cfg.save_dir.empty()) {
        const char* appdata = std::getenv("APPDATA");
        g_cfg.save_dir = std::string(appdata ? appdata : ".") + "\\Sims3Port";
    }
    std::error_code ec;
    std::filesystem::create_directories(g_cfg.save_dir, ec);
    LOGI("host", "game dir: %s, saves (ram://): %s", g_cfg.game_dir.c_str(), g_cfg.save_dir.c_str());
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");
    // --renderer vulkan|d3d11: GLES through ANGLE (NOTES.md "Plano da fase futura", phase A). SDL loads
    // libEGL.dll / libGLESv2.dll from the exe folder and asks for an ANGLE display; ANGLE picks its backend
    // from ANGLE_DEFAULT_PLATFORM. env S3E_RENDERER overrides.
    if (const char* r = SDL_getenv("S3E_RENDERER")) g_cfg.renderer = r;
    if (g_cfg.renderer != "gl") {
        if (g_cfg.renderer != "vulkan" && g_cfg.renderer != "d3d11") {
            *err = "--renderer must be gl, vulkan or d3d11";
            return false;
        }
        char exe[MAX_PATH] = {};
        GetModuleFileNameA(nullptr, exe, MAX_PATH);
        const std::filesystem::path dir = std::filesystem::path(exe).parent_path();
        const std::string egl = (dir / "libEGL.dll").string(), gles = (dir / "libGLESv2.dll").string();
        if (!std::filesystem::exists(egl) || !std::filesystem::exists(gles)) {
            *err = "--renderer " + g_cfg.renderer + ": libEGL.dll / libGLESv2.dll (ANGLE) not found next to the exe";
            return false;
        }
        SetEnvironmentVariableA("ANGLE_DEFAULT_PLATFORM", g_cfg.renderer.c_str());
        SDL_SetHint(SDL_HINT_OPENGL_ES_DRIVER, "1");
        SDL_setenv("SDL_VIDEO_EGL_DRIVER", egl.c_str(), 1);  // SDL2: EGL / GLES library paths
        SDL_setenv("SDL_VIDEO_GL_DRIVER", gles.c_str(), 1);
        LOGI("host", "renderer: ANGLE (%s backend)", g_cfg.renderer.c_str());
    }
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_TIMER | SDL_INIT_EVENTS | SDL_INIT_GAMECONTROLLER) != 0) {
        *err = std::string("SDL_Init: ") + SDL_GetError();
        return false;
    }
    if (g_cfg.native_size) {
        SDL_DisplayMode m{};
        if (SDL_GetDesktopDisplayMode(0, &m) == 0 && m.w > 0 && m.h > 0) {
            g_cfg.width = std::max(m.w, m.h);  // the game is landscape-only
            g_cfg.height = std::min(m.w, m.h);
        }
        LOGI("host", "--size native: surface %dx%d", g_cfg.width, g_cfg.height);
    }
    return true;
}

void HostShutdown() { SDL_Quit(); }

namespace {
// System callbacks are queued by the SDL pump and delivered from s3eDeviceYield (HostDeliverSystem),
// never from inside another HLE call such as eglSwapBuffers.
struct SysEvent {
    const char* device;
    uint32_t id;
    int w, h;  // SCREENSIZE only
};
std::vector<SysEvent> g_sys_events;
bool g_minimized = false;
}  // namespace

bool HostMinimized() { return g_minimized; }

void HostDeliverSystem(Emu& emu) {
    if (g_sys_events.empty()) return;
    std::vector<SysEvent> evs;
    evs.swap(g_sys_events);
    for (const auto& e : evs) {
        if (std::string(e.device) == "Surface") {
            // s3eSurfaceOrientation (inferred layout): { int32 m_Width; int32 m_Height;
            //   s3eSurfaceBlitDirection m_DeviceBlitDirection; s3eBool m_OrientationChanged; }
            static uint32_t buf = emu.Alloc(16);
            emu.W32(buf, static_cast<uint32_t>(e.w));
            emu.W32(buf + 4, static_cast<uint32_t>(e.h));
            emu.W32(buf + 8, 0);
            emu.W32(buf + 12, 0);
            LOGI("host", "S3E_SURFACE_SCREENSIZE %dx%d -> %s", e.w, e.h,
                 CallbackAny("Surface", 1) ? "delivered" : "no handler");
            CallbackFire("Surface", e.id, buf);
        } else {
            LOGI("host", "S3E_DEVICE_%s -> %s", e.id == 0 ? "PAUSE" : "UNPAUSE",
                 CallbackAny("Device", e.id) ? "delivered" : "no handler");
            CallbackFire("Device", e.id, 0);
        }
    }
}

void AudioSetPaused(bool paused);  // hle/audio.cpp

bool HostQuitRequested() { return g_quit; }
void HostRequestQuit() { g_quit = true; }

void HostPump() {
    InputFrameBegin();
    // --autotap: shot 200 ms before, press, release 100 ms later, shot 1.5 s after.
    {
        struct Step { uint64_t at; int kind; uint32_t tap; int x, y; bool back, stall; int rw, rh; int fps = -1; SDL_Keycode key = 0; };  // 0 shot-before 1 down 2 up 3 shot-after 4 move 6/7 key down/up
        static std::vector<Step> steps = [] {
            std::vector<Step> v;
            // S3E_AUTOTAP_QUIET=1: no before/after screenshots per tap (long soak runs); "T@shot" still shoots.
            const char* q = SDL_getenv("S3E_AUTOTAP_QUIET");
            const bool quiet = q && *q && *q != '0';
            for (const auto& a : g_cfg.autotap) {
                uint32_t t = a.ms;
                if (a.fps >= 0) {
                    Step s{t, 1, t, 0, 0, false, false, 0, 0};
                    s.fps = a.fps;
                    v.push_back(s);
                    continue;
                }
                if (!a.key.empty()) {
                    const SDL_Keycode k = SDL_GetKeyFromName(a.key.c_str());
                    if (k == SDLK_UNKNOWN) { LOGW("host", "autotap: unknown key \"%s\"", a.key.c_str()); continue; }
                    Step d{t, 6, t, 0, 0, false, false, 0, 0};
                    d.key = k;
                    Step u = d;
                    u.at = t + a.key_ms, u.kind = 7;
                    v.push_back(d), v.push_back(u);
                    continue;
                }
                if (a.raw) {
                    v.push_back({t, a.raw, t, a.x, a.y, false, false, 0, 0});
                    continue;
                }
                if (a.memdump) {
                    v.push_back({t, 5, t, 0, 0, false, false, 0, 0});
                    continue;
                }
                if (a.shot) {
                    v.push_back({t, 3, t, 0, 0, false, false, 0, 0});
                    continue;
                }
                if (quiet) {
                    if (a.drag) {
                        v.push_back({t, 1, t, a.x, a.y, false, false, 0, 0});
                        for (int i = 1; i <= 9; ++i)
                            v.push_back({t + 50ull * i, 4, t, a.x + (a.x2 - a.x) * i / 9,
                                         a.y + (a.y2 - a.y) * i / 9, false, false, 0, 0});
                        v.push_back({t + 500ull, 2, t, a.x2, a.y2, false, false, 0, 0});
                    } else {
                        v.push_back({t, 1, t, a.x, a.y, a.back, a.stall, a.resize_w, a.resize_h});
                        v.push_back({t + 100ull, 2, t, a.x, a.y, a.back, a.stall, a.resize_w, a.resize_h});
                    }
                    continue;
                }
                if (a.drag) {
                    v.push_back({t > 200 ? t - 200 : 0, 0, t, a.x, a.y, false, false, 0, 0});
                    v.push_back({t, 1, t, a.x, a.y, false, false, 0, 0});
                    for (int i = 1; i <= 9; ++i)
                        v.push_back({t + 50ull * i, 4, t, a.x + (a.x2 - a.x) * i / 9, a.y + (a.y2 - a.y) * i / 9,
                                     false, false, 0, 0});
                    v.push_back({t + 500ull, 2, t, a.x2, a.y2, false, false, 0, 0});
                    v.push_back({t + 1500ull, 3, t, 0, 0, false, false, 0, 0});
                    continue;
                }
                v.push_back({t > 200 ? t - 200 : 0, 0, t, a.x, a.y, a.back, a.stall, a.resize_w, a.resize_h});
                v.push_back({t, 1, t, a.x, a.y, a.back, a.stall, a.resize_w, a.resize_h});
                v.push_back({t + 100ull, 2, t, a.x, a.y, a.back, a.stall, a.resize_w, a.resize_h});
                v.push_back({t + 1500ull, 3, t, a.x, a.y, a.back, a.stall, a.resize_w, a.resize_h});
            }
            return v;
        }();
        uint64_t now = HostMs();
        for (auto it = steps.begin(); it != steps.end();) {
            if (it->at > now) { ++it; continue; }
            switch (it->kind) {
                case 0: HostRequestShot("tap" + std::to_string(it->tap) + "_before"); break;
                case 1:
                    if (it->fps >= 0) {
                        HostSetFpsCap(it->fps);
                        break;
                    }
                    if (it->rw) {
                        LOGI("host", "autotap resize %dx%d", it->rw, it->rh);
                        if (HostWindow()) SDL_SetWindowSize(HostWindow(), it->rw, it->rh);
                        break;
                    }
                    if (it->stall) {
                        LOGI("host", "autotap stall 3 s");
                        SDL_Delay(3000);
                        break;
                    }
                    it->back ? InputInjectBack(true) : InputInjectTouch(true, it->x, it->y); break;
                case 2:
                    if (it->stall || it->rw) break;
                    it->back ? InputInjectBack(false) : InputInjectTouch(false, it->x, it->y); break;
                case 4: InputInjectMove(it->x, it->y); break;
                case 6:
                case 7: {  // synthetic key event through the normal SDL path
                    SDL_Event e{};
                    e.type = it->kind == 6 ? SDL_KEYDOWN : SDL_KEYUP;
                    e.key.state = it->kind == 6 ? SDL_PRESSED : SDL_RELEASED;
                    e.key.keysym.sym = it->key;
                    e.key.keysym.scancode = SDL_GetScancodeFromKey(it->key);
                    SDL_PushEvent(&e);
                    LOGI("host", "autotap key %s %s", SDL_GetKeyName(it->key), it->kind == 6 ? "down" : "up");
                    break;
                }
                case 5:
                    for (const auto& [ra, rn] : g_emu->Regions()) {
                        char fn[64];
                        std::snprintf(fn, sizeof fn, "mem%u_%08x.bin", it->tap, ra);
                        if (FILE* f = std::fopen(fn, "wb")) {
                            std::fwrite(g_emu->Host(ra), 1, rn, f);
                            std::fclose(f);
                        }
                    }
                    LOGI("host", "autotap memdump %u frame %llu ticks %u", it->tap,
                         static_cast<unsigned long long>(HostFrameCount()), SDL_GetTicks());
                    break;
                default: HostRequestShot("tap" + std::to_string(it->tap) + "_after"); break;
            }
            it = steps.erase(it);
        }
    }
    SDL_Event ev;
    while (SDL_PollEvent(&ev)) {
        if (ev.type == SDL_QUIT) {
            LOGI("host", "window closed: quit requested");
            g_quit = true;
        }
        if (ev.type == SDL_WINDOWEVENT) {
            switch (ev.window.event) {
                case SDL_WINDOWEVENT_MINIMIZED:
                    if (!g_minimized) {
                        g_minimized = true;
                        AudioSetPaused(true);
                        g_sys_events.push_back({"Device", 0, 0, 0});  // S3E_DEVICE_PAUSE
                    }
                    break;
                case SDL_WINDOWEVENT_RESTORED:
                    if (g_minimized) {
                        g_minimized = false;
                        AudioSetPaused(false);
                        g_sys_events.push_back({"Device", 1, 0, 0});  // S3E_DEVICE_UNPAUSE
                    }
                    break;
                case SDL_WINDOWEVENT_SIZE_CHANGED:
                    // The surface keeps its start-up size; the window shows it scaled (letterbox).
                    LOGD("host", "window resized to %dx%d", ev.window.data1, ev.window.data2);
                    break;
                default:
                    break;
            }
        }
        if (SettingsKeyEvent(ev)) continue;  // F10
        if (ev.type == SDL_KEYDOWN && ev.key.keysym.sym == SDLK_F3 && !ev.key.repeat) {
            OverlayToggle();
            continue;
        }
        if (ev.type == SDL_KEYDOWN && !ev.key.repeat &&
            (ev.key.keysym.sym == SDLK_F11 ||
             (ev.key.keysym.sym == SDLK_RETURN && (ev.key.keysym.mod & KMOD_ALT)))) {
            HostToggleFullscreen();
            continue;
        }
        if ((ev.type == SDL_KEYDOWN || ev.type == SDL_KEYUP)) ev.key.keysym.sym = ModsRemapKey(ev.key.keysym.sym);
        InputHandleEvent(ev);
    }
    if (SettingsOpenRequested() && !g_minimized) {
        AudioSetPaused(true);
        HostSettingsMenu();
        AudioSetPaused(false);
    }
    // Timers: fire everything that is due (callbacks may re-arm).
    uint64_t now = HostMs();
    for (size_t i = 0; i < g_timers.size();) {
        if (g_timers[i].due <= now) {
            Timer t = g_timers[i];
            g_timers.erase(g_timers.begin() + static_cast<long>(i));
            PerfAdd(kPfTimersFired);
            g_emu->CallGuest(t.fn, {0, t.user});
            i = 0;
            now = HostMs();
            continue;
        }
        ++i;
    }
}

void TimerSet(uint32_t ms, uint32_t fn, uint32_t user) { g_timers.push_back({HostMs() + ms, fn, user}); }

void TimerCancel(uint32_t fn, uint32_t user) {
    g_timers.erase(std::remove_if(g_timers.begin(), g_timers.end(),
                                  [&](const Timer& t) { return t.fn == fn && (user == 0 || t.user == user); }),
                   g_timers.end());
}

void CallbackRegister(const char* device, uint32_t id, uint32_t fn, uint32_t user) {
    auto& v = g_callbacks[{device, id}];
    for (auto& cb : v)
        if (cb.fn == fn) {
            cb.user = user;
            return;
        }
    v.push_back({fn, user});
    LOGD("host", "%s callback %u registered: fn=0x%08x user=0x%08x", device, id, fn, user);
}

void CallbackUnregister(const char* device, uint32_t id, uint32_t fn) {
    auto it = g_callbacks.find({device, id});
    if (it == g_callbacks.end()) return;
    auto& v = it->second;
    v.erase(std::remove_if(v.begin(), v.end(), [&](const GuestCallback& cb) { return cb.fn == fn; }), v.end());
}

bool CallbackAny(const char* device, uint32_t id) {
    auto it = g_callbacks.find({device, id});
    return it != g_callbacks.end() && !it->second.empty();
}

void CallbackFire(const char* device, uint32_t id, uint32_t system_data) {
    auto it = g_callbacks.find({device, id});
    if (it == g_callbacks.end()) return;
    std::vector<GuestCallback> copy = it->second;  // callbacks may (un)register
    for (const auto& cb : copy) g_emu->CallGuest(cb.fn, {system_data, cb.user});
}

}  // namespace s3e
