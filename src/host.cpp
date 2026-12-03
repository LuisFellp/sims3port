// SPDX-License-Identifier: GPL-2.0-or-later
#include "host.h"

#include "emu.h"
#include "log.h"

namespace s3e {

namespace {
HostConfig g_cfg;
Emu* g_emu = nullptr;
}  // namespace

const HostConfig& Config() { return g_cfg; }
Emu& TheEmu() { return *g_emu; }

bool HostInit(Emu& emu, const HostConfig& cfg, std::string* err) {
    (void)err;
    g_emu = &emu;
    g_cfg = cfg;
    return true;
}

void HostShutdown() {}

}  // namespace s3e
