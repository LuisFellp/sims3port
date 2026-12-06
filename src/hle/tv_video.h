// SPDX-License-Identifier: GPL-2.0-or-later
// Video on the TV (mods: host.json "tv", docs/MODDING.md). The TV picture is the atlas of
// texture_fx_tv_screen.m3g (one RGB Image2D, 4 x 8 cells of 64x32, one row per channel); the game
// uploads it once. Here every cell gets the current video frame (4x the resolution), so any channel
// shows the video, and its sound plays while the TV screen is being drawn.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace s3e {

void TvVideoSetPlaylist(const std::vector<std::string>& files, bool filter = true);  // mods.cpp; empty = off
bool TvVideoEnabled();

// file.cpp: the M3G file was read; remembers the atlas pixels to recognise the upload.
void TvVideoFileLoaded(const std::string& rel, const std::vector<uint8_t>& m3g);

// egl_gl.cpp: is this glTexImage2D the TV atlas?
bool TvVideoIsAtlas(int w, int h, uint32_t format, uint32_t type, const void* data);

// egl_gl.cpp, once per swap. visible = the atlas texture was drawn in the last frames. Returns a new
// frame (RGB, *side x *side, rows bottom-up like the atlas) to upload, or nullptr.
const uint8_t* TvVideoTick(bool visible, int* side);

int TvVideoSelfTest(const std::string& path);  // research (S3E_TV_SELFTEST)

}  // namespace s3e
