// SPDX-License-Identifier: GPL-2.0-or-later
// FSR upscaler on ANGLE's Vulkan device (fsr_vk.cpp). Stubs when built without the FidelityFX SDK.
#pragma once
#include <cstdint>
#include <string>

namespace s3e {
// tex: GL textures {scene colour RGBA8, depth DEPTH24_STENCIL8, motion vectors RG16F, output RGBA8}, all w x h.
bool FsrInit(int w, int h, const unsigned tex[4], std::string* err);
bool FsrActive();
// Jitter for this frame as a GL clip-space offset (multiplied by w in the vertex shader).
void FsrJitter(uint64_t frame, float* ndc_x, float* ndc_y);
// colour + depth + MVs -> output. Called with no GL draw pending on those textures.
bool FsrDispatch(float dt_ms, bool reset);
uint64_t FsrDispatchCount();
// Anti-Lag 2 (VK_AMD_anti_lag): INPUT mark at the start of a frame (may sleep), PRESENT mark before the swap.
bool AntiLagInit(std::string* err);
void AntiLagMark(bool present);
}  // namespace s3e
