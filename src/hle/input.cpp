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

void MapMouse(int wx, int wy, int* sx, int* sy) {
    int ww = 1, wh = 1;
    if (HostWindow()) SDL_GetWindowSize(HostWindow(), &ww, &wh);
    *sx = ww > 0 ? wx * SurfaceWidth() / ww : wx;
    *sy = wh > 0 ? wy * SurfaceHeight() / wh : wy;
}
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
HLE(s3eKeyboardSetInt) { return 0; }
HLE(s3eKeyboardRegister) {
    CallbackRegister("Keyboard", c.u(0), c.u(1), c.u(2));
    return 0;
}

// No accelerometer on a PC: Start fails (S3E_RESULT_ERROR), readings are 0.
HLE(s3eAccelerometerStart) { return 1; }
HLE(s3eAccelerometerStop) { return 0; }
HLE(s3eAccelerometerGetX) { return 0; }
HLE(s3eAccelerometerGetY) { return 0; }
HLE(s3eAccelerometerGetZ) { return 0; }
HLE(s3eAccelerometerGetInt) { return 0; }

}  // namespace s3e
