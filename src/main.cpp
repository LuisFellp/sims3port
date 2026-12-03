// SPDX-License-Identifier: GPL-2.0-or-later
// sims3port: runs the Marmalade "The Sims 3.s3e" (ARM) on Windows x64 via Unicorn + S3E HLE.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "emu.h"
#include "host.h"
#include "loader.h"
#include "log.h"

using namespace s3e;

static void Usage() {
    std::fprintf(stderr,
                 "usage: sims3port [--game DIR] [--s3e FILE] [--log LEVEL] [--stats]\n"
                 "  --game DIR   folder with the extracted game: DIR/apk/assets and DIR/obbx/assets\n"
                 "               (default: current directory)\n"
                 "  --s3e FILE   the .s3e (default: DIR/apk/assets/The Sims 3.s3e)\n"
                 "  --log LEVEL  error|warn|info|debug|trace (default info; env S3E_LOG)\n"
                 "  --stats      print import call counts at exit\n");
}

static LogLevel ParseLevel(const char* s) {
    if (!std::strcmp(s, "error")) return LogLevel::Error;
    if (!std::strcmp(s, "warn")) return LogLevel::Warn;
    if (!std::strcmp(s, "debug")) return LogLevel::Debug;
    if (!std::strcmp(s, "trace")) return LogLevel::Trace;
    return LogLevel::Info;
}

int main(int argc, char** argv) {
    HostConfig cfg;
    cfg.game_dir = ".";
    std::string s3e_path;
    bool stats = false;
    if (const char* e = std::getenv("S3E_LOG")) SetLogLevel(ParseLevel(e));
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--game" && i + 1 < argc) cfg.game_dir = argv[++i];
        else if (a == "--s3e" && i + 1 < argc) s3e_path = argv[++i];
        else if (a == "--log" && i + 1 < argc) SetLogLevel(ParseLevel(argv[++i]));
        else if (a == "--stats") stats = true;
        else { Usage(); return 2; }
    }
    if (s3e_path.empty()) s3e_path = cfg.game_dir + "/apk/assets/The Sims 3.s3e";

    S3EImage img;
    std::string err;
    if (!LoadS3E(s3e_path, &img, &err)) {
        LOGE("main", "%s: %s", s3e_path.c_str(), err.c_str());
        return 1;
    }
    Emu emu;
    if (!emu.Init(&err)) {
        LOGE("main", "emulator init: %s", err.c_str());
        return 1;
    }
    std::vector<uint32_t> thunks = emu.SetupImports(img.symbols);
    if (!MapS3E(emu, &img, thunks, &err)) {
        LOGE("main", "map: %s", err.c_str());
        return 1;
    }
    size_t implemented = 0;
    for (const auto& i : emu.Imports()) implemented += i.fn != nullptr;
    LOGI("main", "imports: %zu, HLE implemented: %zu, stubbed: %zu", emu.Imports().size(), implemented,
         emu.Imports().size() - implemented);

    if (!HostInit(emu, cfg, &err)) {
        LOGE("main", "host init: %s", err.c_str());
        return 1;
    }
    int rc = emu.Run(img.entry);
    if (stats) emu.DumpStats();
    HostShutdown();
    LOGI("main", "exit code %d", rc);
    return rc;
}
