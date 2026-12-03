// SPDX-License-Identifier: GPL-2.0-or-later
// s3eDevice + s3eTimer. Property values follow libs3e_android.so (s3eDeviceGetInt so:0x7a4a0,
// s3eDeviceGetString so:0x7ac14, platform helpers so:0x5ac24/so:0x5b008) for an ARMv7 Android phone.
#include <SDL.h>

#include <chrono>
#include <cstdlib>
#include <ctime>
#include <set>
#include <thread>

#include "emu.h"
#include "host.h"
#include "log.h"
#include "perf.h"

namespace s3e {

void InputDeliverCallbacks(Emu& emu);  // hle/input.cpp
void InputKeyboardYield(Emu& emu);     // hle/input.cpp

namespace {
// s3eDeviceGetString keys (values as the Android runtime reports them)
std::string DeviceString(uint32_t key) {
    switch (key) {
        case 0x00: return "ANDROID";              // OS name
        case 0x01: return "ANDROID_EMBED";        // device class
        case 0x02: return "Sims3Port";            // device id (Build.MODEL)
        case 0x03: return "Sims3Port PC";         // device name / manufacturer string from Java
        case 0x08: return "ARMv7-A";              // architecture (table so:0x7ad8c, index 12)
        case 0x09: return "4.40.0";               // loader version
        case 0x0d: return "ANDROID 19";           // "ANDROID %d" with the API level
        case 0x0e: return "armv7l";               // uname machine
        case 0x13: return "8.6.1 [20170301135425]";  // SDK version
        case 0x14: return "4.4.2";                // OS version (Build.VERSION.RELEASE)
        case 0x15: return "localhost";            // hostname
        case 0x1f: return "en_US";                // locale
        case 0x24: return "en";                   // language (copied to a 10-byte buffer by the game)
        case 0x25: return "US";                   // country
        case 0x26: return "ART";                  // Java VM
        default: return "";
    }
}

uint32_t Djb2Lower(const std::string& s) {
    uint32_t h = 5381;
    for (char ch : s) {
        int c = static_cast<unsigned char>(ch);
        if (c >= 'A' && c <= 'Z') c += 32;
        h = h * 33 + static_cast<uint32_t>(c);
    }
    return h;
}

int32_t DeviceInt(uint32_t key, bool* known) {
    *known = true;
    switch (key) {
        case 0x00: return 0x12;                       // S3E_OS_ID_ANDROID
        case 0x01: return 16000;                      // device class id (runtime constant)
        case 0x02: return static_cast<int32_t>(Djb2Lower(DeviceString(0x02)));
        case 0x05: return 2;                          // (runtime global) - number of CPU cores
        case 0x08: return 12;                         // architecture index: ARMv7-A
        case 0x09: return 0x00042800;                 // loader version 4.40.0
        case 0x0d: return 19 << 16;                   // OS version (API level << 16)
        case 0x13: return 0x00080601;                 // SDK 8.6.1
        case 0x16: return 0;
        case 0x21: return 1234;                       // pid
        case 0x22: return 1;
        case 0x26: return 2;                          // ART
        case 0x2a: return 1;
        default: *known = false; return 0;
    }
}

std::set<uint32_t> g_logged_int, g_logged_str;
}  // namespace

HLE(s3eDeviceGetInt) {
    bool known;
    int32_t v = DeviceInt(c.u(0), &known);
    if (g_logged_int.insert(c.u(0)).second)
        LOGI("device", "s3eDeviceGetInt(0x%x) -> %d%s", c.u(0), v, known ? "" : " (unknown key)");
    return static_cast<uint32_t>(v);
}

HLE(s3eDeviceGetString) {
    std::string s = DeviceString(c.u(0));
    if (g_logged_str.insert(c.u(0)).second) LOGI("device", "s3eDeviceGetString(0x%x) -> \"%s\"", c.u(0), s.c_str());
    return c.emu.StaticString(s);
}

HLE(s3eDeviceSetInt) {
    LOGD("device", "s3eDeviceSetInt(0x%x, %d)", c.u(0), c.i(1));
    return 0;
}

HLE(s3eDeviceYield) {
    HostPump();
    HostDeliverSystem(c.emu);
    InputDeliverCallbacks(c.emu);
    InputKeyboardYield(c.emu);
    while (HostMinimized() && !HostQuitRequested()) {  // paused app: idle until restored
        SDL_Delay(50);
        HostPump();
        HostDeliverSystem(c.emu);
    }
    int32_t ms = c.i(0);
    PerfAdd(kPfYields);
    if (ms > 0) {
        PerfAdd(kPfYieldMsReq, ms);
        SDL_Delay(static_cast<uint32_t>(ms));
    } else {
        PerfAdd(kPfYieldZero);
    }
    return 0;
}

HLE(s3eDeviceYieldUntilEvent) {
    HostPump();
    int32_t ms = c.i(0);
    SDL_WaitEventTimeout(nullptr, ms < 0 ? 100 : ms);
    HostPump();
    HostDeliverSystem(c.emu);
    InputDeliverCallbacks(c.emu);
    InputKeyboardYield(c.emu);
    return 0;
}

HLE(s3eDeviceCheckQuitRequest) { return HostQuitRequested() ? 1 : 0; }

HLE(s3eDeviceRequestQuit) {
    HostRequestQuit();
    return 0;
}

HLE(s3eDeviceRegister) {
    CallbackRegister("Device", c.u(0), c.u(1), c.u(2));
    return 0;
}

HLE(s3eDeviceUnRegister) {
    CallbackUnregister("Device", c.u(0), c.u(1));
    return 0;
}

HLE(s3eDeviceExit) {
    LOGI("device", "s3eDeviceExit(%d)", c.i(0));
    c.emu.Stop(c.i(0));
    return 0;
}

HLE(s3eDeviceAbort) {
    LOGE("device", "s3eDeviceAbort() called by the game (lr=0x%08x)", c.emu.Reg(14));
    c.emu.DumpState("abort");
    c.emu.Stop(1);
    return 0;
}

// ------------------------------------------------------------------------------------------- timer
HLE(s3eTimerGetMs) { return HostMs(); }

HLE(s3eTimerGetUTC) {
    using namespace std::chrono;
    return static_cast<uint64_t>(duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count());
}

// int64 s3eTimerGetLocaltimeOffset(const int64* utc_ms): local - UTC in ms.
HLE(s3eTimerGetLocaltimeOffset) {
    std::time_t now = std::time(nullptr);
    std::tm local{}, utc{};
    localtime_s(&local, &now);
    gmtime_s(&utc, &now);
    local.tm_isdst = 0;
    utc.tm_isdst = 0;
    int64_t diff = static_cast<int64_t>(std::difftime(std::mktime(&local), std::mktime(&utc)));
    return static_cast<uint64_t>(diff * 1000);
}

// s3eResult s3eTimerCancelTimer(s3eCallback fn, void* userData)
HLE(s3eTimerCancelTimer) {
    TimerCancel(c.u(0), c.u(1));
    return 0;
}

// s3eResult s3eTimerSetTimer(uint32 ms, s3eCallback fn, void* userData)
HLE(s3eTimerSetTimer) {
    TimerSet(c.u(0), c.u(1), c.u(2));
    return 0;
}

}  // namespace s3e
