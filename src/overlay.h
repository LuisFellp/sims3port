// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

namespace s3e {

class Emu;

// Draws the performance overlay on the default framebuffer (call right before the swap).
void OverlayDraw(Emu& emu, int drawable_w, int drawable_h);
void OverlayToggle();

}  // namespace s3e
