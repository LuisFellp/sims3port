// SPDX-License-Identifier: GPL-2.0-or-later
// Port settings screen (settings_menu.cpp). HostPump feeds events to SettingsKeyEvent; the modal loop
// (HostSettingsMenu in hle/egl_gl.cpp) runs Begin / Event / Draw / End.
#pragma once

#include <string>

union SDL_Event;

namespace s3e {

bool SettingsKeyEvent(const SDL_Event& ev);   // true = consumed (F10)
void SettingsRequestOpen();                   // open at the next HostPump (game menu row)
bool SettingsOpenRequested();                 // consumes the request

void SettingsBegin();
bool SettingsEvent(const SDL_Event& ev);  // false = close
bool SettingsScriptStep(std::string* shot);  // S3E_SETTINGS_SCRIPT (tests); false = close
void SettingsDraw(int drawable_w, int drawable_h);
void SettingsEnd();  // writes the changed keys to sims3port.ini

}  // namespace s3e
