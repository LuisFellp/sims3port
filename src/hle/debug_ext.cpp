// SPDX-License-Identifier: GPL-2.0-or-later
// s3eDebug*, s3eExtGetHash.
#include <string>

#include "emu.h"
#include "log.h"

namespace s3e {

namespace {
constexpr uint32_t S3E_RESULT_SUCCESS = 0;
constexpr uint32_t S3E_RESULT_ERROR = 1;

std::string Trim(std::string s) {
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
    return s;
}
}  // namespace

HLE(s3eDebugTraceLine) {
    LOGI("game", "%s", Trim(c.emu.Str(c.u(0))).c_str());
    return 0;
}

HLE(s3eDebugOutputString) {
    LOGI("game", "%s", Trim(c.emu.Str(c.u(0))).c_str());
    return 0;
}

HLE(s3eDebugPrint) {
    LOGD("game", "print(%d,%d): %s", c.i(0), c.i(1), c.emu.Str(c.u(2)).c_str());
    return 0;
}

// s3eDebugErrorShow(type, string): returns s3eErrorShowResult (0 = CONTINUE, 1 = STOP, 2 = IGNORE).
HLE(s3eDebugErrorShow) {
    LOGW("game", "ERROR SHOW (%u): %s", c.u(0), Trim(c.emu.Str(c.u(1))).c_str());
    return 2;
}

HLE(s3eDebugAssertShow) {
    LOGW("game", "ASSERT (%u): %s", c.u(0), Trim(c.emu.Str(c.u(1))).c_str());
    return 2;
}

HLE(s3eDebugIsDebuggerPresent) { return 0; }

HLE(s3eDebugGetInt) {
    LOGD("game", "s3eDebugGetInt(%u)", c.u(0));
    return 0;
}

// Extensions (EDK): EA license server, ads, billing, etc. are not provided -> the game falls back.
bool ExtProvide(Emu& emu, uint32_t hash, uint32_t table, uint32_t size);  // hle/ext_thread.cpp

// s3eResult s3eExtGetHash(uint32 hash, void* table, uint32 size)
HLE(s3eExtGetHash) {
    if (ExtProvide(c.emu, c.u(0), c.u(1), c.u(2))) return S3E_RESULT_SUCCESS;
    LOGI("ext", "s3eExtGetHash(0x%08x, size %d) -> unavailable", c.u(0), c.i(2));
    return S3E_RESULT_ERROR;
}

}  // namespace s3e
