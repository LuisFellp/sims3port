// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <string>

namespace s3e {

class Emu;

// Draws the performance overlay on the default framebuffer (call right before the swap).
void OverlayDraw(Emu& emu, int drawable_w, int drawable_h);
void OverlayToggle();
// Centred text-entry box (s3eOSReadString), drawn like the overlay.
void OverlayDrawPrompt(const std::string& title, const std::string& text, int drawable_w, int drawable_h);

}  // namespace s3e
