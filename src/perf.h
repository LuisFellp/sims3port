// SPDX-License-Identifier: GPL-2.0-or-later
// Cumulative performance counters fed by HLE code and read by the overlay / S3E_PERF_LOG.
// Single-threaded use (emulation thread), except the audio gauges which are plain snapshots.
#pragma once

#include <cstdint>

namespace s3e {

enum PerfKey {
    kPfYields,         // s3eDeviceYield calls
    kPfYieldMsReq,     // sum of the ms argument the game passed to s3eDeviceYield
    kPfYieldZero,      // yields with ms <= 0
    kPfFileReads,      // s3eFileRead calls
    kPfFileBytes,      // bytes returned by s3eFileRead
    kPfFileOpens,      // s3eFileOpen calls
    kPfGuestCalls,     // host -> guest calls (callbacks, timers): CallGuest
    kPfTimersFired,    // s3eTimer callbacks fired
    kPfIndices,        // glDrawElements index count
    kPfVertices,       // glDrawArrays vertex count
    kPfPresentNs,      // eglSwapBuffers: surface blit + overlay (ns)
    kPfSwapNs,         // eglSwapBuffers: SDL_GL_SwapWindow, i.e. driver/GPU sync (ns)
    kPfCapNs,          // eglSwapBuffers: frame-cap sleep (ns)
    kPfCount
};

extern double g_perf[kPfCount];
inline void PerfAdd(PerfKey k, double v = 1.0) { g_perf[k] += v; }

// Gauges (current state).
extern int g_perf_sound_channels;  // s3eSound channels playing
extern int g_perf_music;           // 0 off, 1 decoding, 2 playing
extern int g_perf_audio_peak;      // last mixer block peak (0..32767)

}  // namespace s3e
