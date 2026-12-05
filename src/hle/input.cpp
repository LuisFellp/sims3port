// SPDX-License-Identifier: GPL-2.0-or-later
// s3ePointer / s3eKeyboard / s3eAccelerometer. Mouse -> single touch; keyboard -> s3eKey.
#include <SDL.h>

#include <vector>

#include "emu.h"
#include "host.h"
#include "log.h"

namespace s3e {

namespace {
// s3ePointerState: S3E_POINTER_STATE_UP=0 DOWN=1 PRESSED=2 RELEASED=4 (bit flags, like keys)
constexpr int kStateDown = 1, kStatePressed = 2, kStateReleased = 4;

void MapMouse(int wx, int wy, int* sx, int* sy) { HostWindowToSurface(wx, wy, sx, sy); }
}  // namespace

namespace {
// Events queued by the SDL pump and delivered to registered guest callbacks from s3eDeviceYield,
// like the runtime does. Structs (docs/kb/api/s3ePointer.md, community/boz):
//   s3ePointerEvent       { uint32 m_Button; uint32 m_Pressed; int32 m_x; int32 m_y; int32 m_Pressure; }
//   s3ePointerMotionEvent { int32 m_x; int32 m_y; }
struct PendingEvent {
    uint32_t id;  // S3E_POINTER_BUTTON_EVENT=0, S3E_POINTER_MOTION_EVENT=1
    uint32_t button, pressed;
    int32_t x, y;
};
std::vector<PendingEvent> g_pending;
}  // namespace

// ---------------------------------------------------------------------------------------- keyboard
// s3eKey values: official Marmalade doxygen (refs/raw/marmalade-doxy-keyboardapigroup.html,
// docs/kb/api/s3eKeyboard.md). Esc -> s3eKeyBack (Android Back) plus s3eKeyAbsBSK, like boz-vita.
enum : uint32_t {
    kKeyEsc = 1, kKeyTab = 2, kKeyBackspace = 3, kKeyEnter = 4, kKeyLeftShift = 5, kKeyLeftControl = 6,
    kKeySpace = 8, kKeyLeft = 9, kKeyUp = 10, kKeyRight = 11, kKeyDown = 12, kKey0 = 13, kKeyA = 23,
    kKeyF1 = 49, kKeyBack = 126, kKeyMenu = 127, kKeyAbsOk = 208, kKeyAbsBSK = 210,
};
constexpr uint8_t kStDown = 1, kStPressed = 2, kStReleased = 4;  // S3E_KEY_STATE_*

namespace {
bool g_key_down[256];      // live state from SDL
bool g_key_edge_p[256];    // pressed since last yield
bool g_key_edge_r[256];    // released since last yield
struct PendingKey { uint32_t key; bool pressed; };
std::vector<PendingKey> g_pending_keys;

int MapKey(SDL_Keycode k, uint32_t out[2]) {
    if (k == SDLK_ESCAPE) { out[0] = kKeyBack; out[1] = kKeyAbsBSK; return 2; }
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER) { out[0] = kKeyEnter; out[1] = kKeyAbsOk; return 2; }
    if (k == SDLK_F1) { out[0] = kKeyMenu; return 1; }  // Android Menu key
    if (k >= SDLK_a && k <= SDLK_z) { out[0] = kKeyA + static_cast<uint32_t>(k - SDLK_a); return 1; }
    if (k >= SDLK_0 && k <= SDLK_9) { out[0] = kKey0 + static_cast<uint32_t>(k - SDLK_0); return 1; }
    switch (k) {
        case SDLK_TAB: out[0] = kKeyTab; return 1;
        case SDLK_BACKSPACE: out[0] = kKeyBackspace; return 1;
        case SDLK_LSHIFT: out[0] = kKeyLeftShift; return 1;
        case SDLK_LCTRL: out[0] = kKeyLeftControl; return 1;
        case SDLK_SPACE: out[0] = kKeySpace; return 1;
        case SDLK_LEFT: out[0] = kKeyLeft; return 1;
        case SDLK_UP: out[0] = kKeyUp; return 1;
        case SDLK_RIGHT: out[0] = kKeyRight; return 1;
        case SDLK_DOWN: out[0] = kKeyDown; return 1;
        default: return 0;
    }
}

void KeyChange(uint32_t key, bool down, bool event) {
    if (key >= 256 || g_key_down[key] == down) return;
    g_key_down[key] = down;
    (down ? g_key_edge_p : g_key_edge_r)[key] = true;
    if (event) g_pending_keys.push_back({key, down});
}
}  // namespace

namespace {
void FishingKey(SDL_Keycode k, bool down);  // below
}  // namespace

// Called once per s3eDeviceYield: publish states (with edge bits since the previous yield) and
// deliver S3E_KEYBOARD_KEY_EVENT callbacks (s3eKeyboardEvent { s3eKey m_Key; uint32 m_Pressed; }).
void InputKeyboardYield(Emu& emu) {
    uint8_t* st = KeyStates();
    for (int k = 0; k < 256; ++k) {
        st[k] = static_cast<uint8_t>((g_key_down[k] ? kStDown : 0) | (g_key_edge_p[k] ? kStPressed : 0) |
                                     (g_key_edge_r[k] ? kStReleased : 0));
        g_key_edge_p[k] = g_key_edge_r[k] = false;
    }
    if (g_pending_keys.empty()) return;
    static uint32_t buf = emu.Alloc(16);
    std::vector<PendingKey> evs;
    evs.swap(g_pending_keys);
    for (const auto& e : evs) {
        LOGD("input", "key %u %s", e.key, e.pressed ? "down" : "up");
        if (!CallbackAny("Keyboard", 0)) continue;
        emu.W32(buf, e.key);
        emu.W32(buf + 4, e.pressed ? 1 : 0);
        CallbackFire("Keyboard", 0, buf);
    }
}

void InputInjectBack(bool down) {
    KeyChange(kKeyBack, down, true);
    KeyChange(kKeyAbsBSK, down, false);
    LOGI("input", "autotap back %s", down ? "down" : "up");
}

void InputFrameBegin() {}

// Synthetic touch (surface coords, -1 = centre), through the same queue/callback path as the mouse.
void InputInjectTouch(bool down, int x, int y) {
    PointerState& p = Pointer();
    p.x = x >= 0 ? x : SurfaceWidth() / 2;
    p.y = y >= 0 ? y : SurfaceHeight() / 2;
    p.down = down;
    if (down) p.pressed = true; else p.released = true;
    g_pending.push_back({0, 0, down ? 1u : 0u, p.x, p.y});
    LOGI("input", "autotap %s at (%d,%d)", down ? "down" : "up", p.x, p.y);
}

// Synthetic drag step while touching (S3E_POINTER_MOTION_EVENT).
void InputInjectMove(int x, int y) {
    PointerState& p = Pointer();
    p.x = x;
    p.y = y;
    if (!g_pending.empty() && g_pending.back().id == 1) g_pending.pop_back();
    g_pending.push_back({1, 0, 0, p.x, p.y});
}

void InputDeliverCallbacks(Emu& emu) {
    if (g_pending.empty()) return;
    static uint32_t buf = emu.Alloc(32);
    std::vector<PendingEvent> evs;
    evs.swap(g_pending);
    for (const auto& e : evs) {
        if (!CallbackAny("Pointer", e.id)) continue;
        if (e.id == 0) {
            emu.W32(buf, e.button);
            emu.W32(buf + 4, e.pressed);
            emu.W32(buf + 8, static_cast<uint32_t>(e.x));
            emu.W32(buf + 12, static_cast<uint32_t>(e.y));
            emu.W32(buf + 16, e.pressed ? 1 : 0);
        } else {
            emu.W32(buf, static_cast<uint32_t>(e.x));
            emu.W32(buf + 4, static_cast<uint32_t>(e.y));
        }
        LOGD("input", "pointer callback %u (%d,%d) pressed=%u", e.id, e.x, e.y, e.pressed);
        CallbackFire("Pointer", e.id, buf);
    }
}

void InputHandleEvent(const SDL_Event& ev) {
    PointerState& p = Pointer();
    switch (ev.type) {
        case SDL_MOUSEMOTION:
            // Touch semantics: a touchscreen has no hover, so motion only exists while touching.
            // (Hover motion, e.g. while dragging the window over the game, used to reach the game.)
            if (!(ev.motion.state & SDL_BUTTON_LMASK) || !p.down) break;
            MapMouse(ev.motion.x, ev.motion.y, &p.x, &p.y);
            if (!g_pending.empty() && g_pending.back().id == 1) g_pending.pop_back();  // coalesce motion
            g_pending.push_back({1, 0, 0, p.x, p.y});
            break;
        case SDL_MOUSEBUTTONDOWN:
            if (ev.button.button == SDL_BUTTON_LEFT) {
                MapMouse(ev.button.x, ev.button.y, &p.x, &p.y);
                p.down = true;
                p.pressed = true;
                g_pending.push_back({0, 0, 1, p.x, p.y});  // S3E_POINTER_BUTTON_SELECT = 0
            }
            break;
        case SDL_MOUSEBUTTONUP:
            if (ev.button.button == SDL_BUTTON_LEFT) {
                MapMouse(ev.button.x, ev.button.y, &p.x, &p.y);
                p.down = false;
                p.released = true;
                g_pending.push_back({0, 0, 0, p.x, p.y});
            }
            break;
        case SDL_KEYDOWN:
        case SDL_KEYUP: {
            if (ev.key.repeat) break;
            FishingKey(ev.key.keysym.sym, ev.type == SDL_KEYDOWN);
            uint32_t keys[2];
            int n = MapKey(ev.key.keysym.sym, keys);
            for (int i = 0; i < n; ++i) KeyChange(keys[i], ev.type == SDL_KEYDOWN, i == 0);
            if (n && ev.type == SDL_KEYDOWN) LOGI("input", "key %u (SDL %s)", keys[0], SDL_GetKeyName(ev.key.keysym.sym));
            break;
        }
        default:
            break;
    }
}

HLE(s3ePointerUpdate) {
    Pointer().pressed = Pointer().released = false;
    HostPump();
    return 0;
}
HLE(s3ePointerGetX) { return static_cast<uint32_t>(Pointer().x); }
HLE(s3ePointerGetY) { return static_cast<uint32_t>(Pointer().y); }
HLE(s3ePointerRegister) {
    CallbackRegister("Pointer", c.u(0), c.u(1), c.u(2));
    return 0;
}
HLE(s3ePointerSetInt) {
    LOGD("input", "s3ePointerSetInt(%u, %d)", c.u(0), c.i(1));
    return 0;
}

HLE(s3eKeyboardGetState) { return c.u(0) < 256 ? KeyStates()[c.u(0)] : 0; }
HLE(s3eKeyboardSetInt) {
    LOGI("input", "s3eKeyboardSetInt(%u, %d)", c.u(0), c.i(1));
    return 0;
}
HLE(s3eKeyboardRegister) {
    CallbackRegister("Keyboard", c.u(0), c.u(1), c.u(2));
    return 0;
}

// ------------------------------------------------------------------------------- fishing keys
// The fishing minigame on a device without a sensor (what we report) shows two arrow buttons to angle
// the rod and expects an upward swipe from the flashing hook icon to hook the fish; a plain tap does
// nothing. The game also reads the accelerometer every frame (X, Y, Z / 1000.0 in the main loop at
// 0x4a1216f0..0x4a121724) and a short spike hooks the fish even in the touch mode (tested: Y +1500 for
// 150 ms). So, while the fishing buttons are on screen: A / D hold the left / right arrow (positions from
// where the game draws them, see egl_gl.cpp FishingArrowScan; the right one may be off screen) and Space
// sends that spike.
namespace {
struct Arrow { int x = 0, y = 0; uint64_t seen = 0; };
Arrow g_arrow[2];           // 0 = left, 1 = right
int g_arrow_held = -1;      // arrow we are pressing for a held A / D
uint64_t g_jerk_until = 0;  // accelerometer spike end (ms)

bool FishingUi(uint64_t now) {  // both arrows drawn in the last 300 ms
    return g_arrow[0].seen + 300 > now && g_arrow[1].seen + 300 > now;
}

// A / D / Space while fishing (the key still goes to the game as well).
void FishingKey(SDL_Keycode k, bool down) {
    const uint64_t now = SDL_GetTicks64();
    if (k == SDLK_SPACE) {
        if (down && FishingUi(now)) {
            g_jerk_until = now + 150;
            LOGI("input", "fishing: space -> hook (accelerometer spike)");
        }
        return;
    }
    const int side = k == SDLK_a ? 0 : k == SDLK_d ? 1 : -1;
    if (side < 0) return;
    if (!down) {
        if (g_arrow_held == side) {
            InputInjectTouch(false, Pointer().x, Pointer().y);
            g_arrow_held = -1;
        }
        return;
    }
    if (!FishingUi(now)) {
        LOGD("input", "fishing: %c ignored (arrows seen %llu / %llu ms ago)", side ? 'D' : 'A',
             static_cast<unsigned long long>(now - g_arrow[0].seen), static_cast<unsigned long long>(now - g_arrow[1].seen));
        return;
    }
    const Arrow& a = g_arrow[side];
    if (g_arrow_held >= 0) InputInjectTouch(false, Pointer().x, Pointer().y);
    LOGI("input", "fishing: %s -> %s arrow at (%d,%d)", side ? "D" : "A", side ? "right" : "left", a.x, a.y);
    InputInjectTouch(true, a.x, a.y);
    g_arrow_held = side;
}
}  // namespace

void FishingArrowDrawn(bool right, int x, int y) {
    Arrow& a = g_arrow[right ? 1 : 0];
    const uint64_t now = SDL_GetTicks64();
    if (a.seen + 300 < now || std::abs(a.x - x) > 4 || std::abs(a.y - y) > 4)
        LOGD("input", "fishing: %s arrow drawn at (%d,%d)", right ? "right" : "left", x, y);
    a.x = x, a.y = y, a.seen = now;
}

// No sensor: Start fails (S3E_RESULT_ERROR) so the game keeps its touch controls; the readings are 0
// except for the Space spike above.
HLE(s3eAccelerometerStart) { return 1; }
HLE(s3eAccelerometerStop) { return 0; }
HLE(s3eAccelerometerGetX) { return 0; }
HLE(s3eAccelerometerGetY) { return SDL_GetTicks64() < g_jerk_until ? 1500u : 0u; }
HLE(s3eAccelerometerGetZ) { return 0; }
HLE(s3eAccelerometerGetInt) { return 0; }

}  // namespace s3e
