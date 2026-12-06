// SPDX-License-Identifier: GPL-2.0-or-later
// Mod loader (docs/MODDING.md): mods/<id>/mod.json, file overlay, partial data patches, declarative code
// patches, C++ hook DLLs and host overrides. Built-in mods (the port's own game patches) go through the
// same declarative code-patch path.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "emu.h"

namespace s3e {

struct ModInfo {
    std::string id, name, version, author, description, dir;
    double order = 0;
    std::vector<std::string> depends;
    bool builtin = false;
    bool enabled = true;      // wanted state (mods/mods.json; built-ins may follow an ini key)
    bool active = false;      // loaded in this session
    std::string ini_key;      // built-in mod switched by a sims3port.ini key (pawnshop)
    std::string patches_json; // built-in: patch list text
    std::string hooks_dll;    // mod.json "hooks"
    std::vector<std::string> errors, conflicts;
};

// Order: ModsInit, then ModsRegister* (game_patches.cpp), then ModsApplyCode.
void ModsInit(const std::string& mods_dir);
void ModsRegisterHostFn(const std::string& name, HleFn slow, Emu::FastSvc fast);
void ModsRegisterBuiltin(const std::string& id, const std::string& name, const std::string& description,
                         const std::string& patches_json, bool enabled, const std::string& ini_key = "");
void ModsApplyCode(Emu& emu);  // resolves load order, applies code patches, loads hook DLLs

// Files and data (hle/file.cpp).
std::string ModsFindFile(const std::string& rel);  // host path of the winning overlay file, or ""
void ModsPatchData(const std::string& rel, std::vector<uint8_t>* data);
bool ModsTouches(const std::string& rel);          // overlay or data patch for this path
std::vector<std::string> ModsExtraStrings();       // appended to strings_generic.bin after the port's row

// Options rows added by hook DLLs (game_patches.cpp).
std::vector<uint32_t> ModsOptionIds();
bool ModsOptionTap(uint32_t id);

// Host overrides (audio.cpp, host.cpp).
// Music file to play instead of `name`: "" = none, "game:<rel>" = a game path, else a host path.
std::string ModsMusicOverride(const std::string& name);
int ModsRemapKey(int sdl_keycode);

// Mods page of the settings screen.
std::vector<ModInfo>& ModsList();   // load order
const std::string& ModsDir();
void ModsMove(int index, int dir);
bool ModsSaveState(std::string* err);  // mods/mods.json (+ ini keys of built-ins)

}  // namespace s3e
