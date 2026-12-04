// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace s3e {

class Emu;

// Draws the performance overlay on the default framebuffer (call right before the swap).
void OverlayDraw(Emu& emu, int drawable_w, int drawable_h);
void OverlayToggle();
// Centred text-entry box (s3eOSReadString), drawn like the overlay.
void OverlayDrawPrompt(const std::string& title, const std::string& text, int drawable_w, int drawable_h);
// Draws an RGBA image (straight alpha, top row first) 1:1 at window pixel (x, y). *tex is created on first
// use; img = nullptr reuses what was uploaded last time.
void OverlayDrawImage(unsigned* tex, const std::vector<uint8_t>* img, int w, int h, int x, int y, int drawable_w,
                      int drawable_h);

}  // namespace s3e
