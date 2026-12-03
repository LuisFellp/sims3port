// SPDX-License-Identifier: GPL-2.0-or-later
// Host-side state shared by the HLE modules (paths, window, input, audio).
#pragma once

#include <string>

namespace s3e {

class Emu;

struct HostConfig {
    std::string game_dir;   // contains apk/assets and obbx/assets
};

bool HostInit(Emu& emu, const HostConfig& cfg, std::string* err);
void HostShutdown();
const HostConfig& Config();
Emu& TheEmu();

}  // namespace s3e
