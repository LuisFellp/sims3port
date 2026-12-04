// SPDX-License-Identifier: GPL-2.0-or-later
// Build without the FidelityFX SDK: --fsr is unavailable (see CMakeLists.txt).
#include "hle/fsr.h"

namespace s3e {
bool FsrInit(int, int, const unsigned[4], std::string* err) {
    *err = "this build has no FSR (FidelityFX SDK not found at build time)";
    return false;
}
bool FsrActive() { return false; }
void FsrJitter(uint64_t, float* x, float* y) { *x = *y = 0; }
bool FsrDispatch(float, bool) { return false; }
uint64_t FsrDispatchCount() { return 0; }
bool AntiLagInit(std::string* err) {
    *err = "this build has no FidelityFX/Vulkan support";
    return false;
}
void AntiLagMark(bool) {}
}  // namespace s3e
