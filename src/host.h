// SPDX-License-Identifier: GPL-2.0-or-later
// Host-side state shared by the HLE modules (paths, window, input, audio, callbacks).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

struct SDL_Window;

namespace s3e {

// s3eOSReadString dialog (hle/egl_gl.cpp). false = cancelled.
bool HostReadString(const std::string& title, const std::string& def, std::string* out);

class Emu;

struct HostConfig {
    std::string game_dir;   // contains apk/assets and obbx/assets
    std::string save_dir;   // ram:// (default %APPDATA%\Sims3Port)
    int width = 1280;       // surface size reported to the game (landscape)
    int height = 720;
    int window_scale = 1;   // initial window size = surface * scale (shrunk to fit the display)
    bool native_size = false;  // --size native: surface = desktop resolution (resolved in HostInit)
    bool fullscreen = false;   // start in borderless fullscreen (F11 / Alt+Enter toggle)
    int fps = 60;              // frame cap; 0 = uncapped (env S3E_FPS overrides)
    bool antilag = false;  // --antilag: AMD Anti-Lag 2 (VK_AMD_anti_lag; needs renderer vulkan)
    bool fsr4 = false;  // --fsr4 / "fsr = 4": FSR 4 (ML, RDNA 4) instead of the default FSR 3.1
    bool fsr = false;  // --fsr: AMD FSR NativeAA (needs renderer vulkan; implies motion vectors, aa off)
    std::string renderer = "gl";  // gl (driver GLES), vulkan / d3d11 (ANGLE: libEGL+libGLESv2 next to the exe)
    std::string aa = "off";    // anti-aliasing: off, msaa2/4/8, ssaa2/4 (env S3E_AA overrides)
    bool ptbr = false;         // --ptbr 1: app.icf [Game] Language=latam (English, Español, Português/BR)
    bool pawnshop = false;     // --pawnshop 1: Pawn Shop / criminal career open (game patch, NOTES.md)
    std::string ini_path;      // sims3port.ini next to the exe (the settings screen writes it)
    std::string mods_dir;      // --mods DIR / "mods = DIR" (default: mods next to the exe), docs/MODDING.md
    struct AutoTap {
        uint32_t ms;
        int x = -1, y = -1;  // surface coordinates; -1 = centre
        bool back = false;   // "T@back": press Esc (s3eKeyBack) instead of tapping
        bool stall = false;  // "T@stall": block the host loop 3 s (simulates a window drag)
        int resize_w = 0, resize_h = 0;  // "T@resizeWxH": resize the window
        bool drag = false;   // "T@drag X1,Y1,X2,Y2": press at X1,Y1, move for 450 ms, release at X2,Y2
        int x2 = -1, y2 = -1;
        bool shot = false;   // "T@shot": screenshot only, no input
        bool memdump = false;  // "T@memdump": write every mapped guest region to mem<T>_<addr>.bin
        int fps = -1;        // "T@fpsN": change the frame cap at run time (0 = uncapped)
        std::string key;     // "T@keyNAME,MS": hold the key (SDL name: a, d, space...) for MS ms
        uint32_t key_ms = 0;
        int raw = 0;         // "T@pdown X,Y" / "T@pmove X,Y" / "T@pup X,Y": one pointer event, no screenshots
    };
    std::vector<AutoTap> autotap;  // test aid: synthetic taps (ms since start)
};

bool HostInit(Emu& emu, const HostConfig& cfg, std::string* err);
void HostToggleFullscreen();
uint64_t HostFrameCount();  // hle/egl_gl.cpp: frames presented
void HostSetFpsCap(int fps);  // hle/egl_gl.cpp
int HostFpsCap();             // current frame cap (0 = uncapped)
bool HostIsFullscreen();
// Port settings screen (F10 / "Port settings" in the game's Options): modal like HostReadString; the game is frozen.
void HostSettingsMenu();
void HostShutdown();
const HostConfig& Config();
Emu& TheEmu();

// ---- window / GL (hle/egl_gl.cpp) ---------------------------------------------------------------
SDL_Window* HostWindow();
bool HostCreateGLWindow(std::string* err);   // window + GLES context, idempotent
void HostSwap();
// Save the next presented frame as <name>.bmp (test aid).
void HostRequestShot(const std::string& name);
int SurfaceWidth();
int SurfaceHeight();
void SurfaceSetSize(int w, int h);
void HostWindowToSurface(int wx, int wy, int* sx, int* sy);  // mouse mapping through the letterbox

// ---- events (host.cpp) ----------------------------------------------------------------------------
// Pumps SDL events, updates input state, fires due timers and queued guest callbacks.
void HostPump();
bool HostQuitRequested();
bool HostMinimized();
void HostDeliverSystem(Emu& emu);  // queued Device/Surface callbacks, from s3eDeviceYield
void HostRequestQuit();

// ---- guest callbacks --------------------------------------------------------------------------------
// Registered by the game with s3e*Register(id, fn, userdata). Device = "Device", "Pointer"...
struct GuestCallback {
    uint32_t fn;
    uint32_t user;
};
// Fishing minigame: where the game drew its left / right arrow button this frame (hle/input.cpp).
void FishingArrowDrawn(bool right, int x, int y);

void CallbackRegister(const char* device, uint32_t id, uint32_t fn, uint32_t user);
void CallbackUnregister(const char* device, uint32_t id, uint32_t fn);
// Calls every callback for (device, id) with systemData (guest pointer, may be 0).
void CallbackFire(const char* device, uint32_t id, uint32_t system_data);
bool CallbackAny(const char* device, uint32_t id);

// ---- input state (filled by HostPump, read by hle/input.cpp) ------------------------------------
struct PointerState {
    int x = 0, y = 0;
    bool down = false;
    bool pressed = false, released = false;  // edge flags since the last s3ePointerUpdate
};
PointerState& Pointer();
uint8_t* KeyStates();     // s3eKey -> S3E_KEY_STATE_* bits (current), 256 entries

// ---- timers ---------------------------------------------------------------------------------------
uint64_t HostMs();        // monotonic ms since start
void TimerSet(uint32_t ms, uint32_t fn, uint32_t user);
void TimerCancel(uint32_t fn, uint32_t user);

}  // namespace s3e
