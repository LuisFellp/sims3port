// SPDX-License-Identifier: GPL-2.0-or-later
// sims3port: runs the Marmalade "The Sims 3.s3e" (ARM) on Windows x64 via Unicorn + S3E HLE.
#define SDL_MAIN_HANDLED  // only for SDL_ShowSimpleMessageBox; keep our own main()
#include <SDL.h>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <vector>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <atomic>
#include <chrono>
#include <string>
#include <thread>

#include "emu.h"
#include "host.h"
#include "loader.h"
#include "log.h"
#include "mods.h"
#include "hle/tv_video.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

using namespace s3e;
namespace s3e {
void SoftFloatPatch(Emu& emu, bool interp);  // hle/softfloat.cpp
void ApplyGamePatches(Emu& emu, bool pawnshop);             // hle/game_patches.cpp
void InstallCrashHandler(Emu* emu);          // crash.cpp
int RunCpuTests();                            // cputest.cpp (dynarmic builds)
}  // hle/softfloat.cpp

static void Usage() {
    std::fprintf(stderr,
                 "usage: sims3port [--game DIR] [--s3e FILE] [--log LEVEL] [--stats] [--interp] [--size WxH] [--scale N]\n"
                 "  --game DIR   folder with the extracted game: DIR/apk/assets and DIR/obbx/assets\n"
                 "               (default: current directory)\n"
                 "  --s3e FILE   the .s3e (default: DIR/apk/assets/The Sims 3.s3e)\n"
                 "  --log LEVEL  error|warn|info|debug|trace (default info; env S3E_LOG)\n"
                 "  --stats      print import call counts at exit\n"
                 "  --interp     run all guest code in Unicorn (no dynarmic, soft-float HLE or recompiled code)\n"
                 "  --size WxH   surface size reported to the game (default 1280x720);\n"
                 "               --size native = desktop resolution\n"
                 "  --scale N    initial window scale (default 1)\n"
                 "  --fullscreen start in borderless fullscreen (F11 or Alt+Enter toggles)\n"
                 "  --fps N      frame cap (default 60; 0 = uncapped, follows the monitor via vsync)\n"
                 "  --aa MODE    anti-aliasing: off (default), msaa2, msaa4, msaa8, ssaa2, ssaa4\n"
                 "  --renderer R gl (default: the driver's GLES), vulkan or d3d11 (ANGLE DLLs)\n"
                 "  --fsr        AMD FSR anti-aliasing (NativeAA); needs --renderer vulkan\n"
                 "  --fsr4       the same with FSR 4 (ML; RDNA 4 GPUs) instead of FSR 3.1\n"
                 "  --antilag    AMD Anti-Lag 2 (input latency); needs --renderer vulkan\n"
                 "  --ptbr 1     Portuguese (Brazil) in the Language menu (with English and Spanish)\n"
                 "  --pawnshop 1 Pawn Shop and criminal career open (the game needs all 73 goals)\n"
                 "  --save DIR   ram:// save folder (default %%APPDATA%%\\Sims3Port)\n"
                 "  --mods DIR   mods folder (default: mods next to the exe; docs/MODDING.md)\n"
                 "  --autotap T[@X,Y|@back];...  test aid: tap at ms T (surface coords, default\n"
                 "               centre) or press Back (Esc);\n"
                 "               saves tap<T>_before/after.bmp; T@shot = screenshot only;\n"
                 "               T@drag X1,Y1,X2,Y2; T@keyNAME,MS hold a key;\n"
                 "               T@pdown X,Y / T@pmove X,Y / T@pup X,Y one pointer event; QUIET=1 no shots\n"
                 "  --autotap-file F  same spec from a file (one entry per line)\n"
                 "Options can also be set in sims3port.ini next to the exe (key = value, e.g.\n"
                 "game = D:\\Sims3, fullscreen = 1, fps = 60, size = native); the command line wins.\n");
}

static LogLevel ParseLevel(const char* s) {
    if (!std::strcmp(s, "error")) return LogLevel::Error;
    if (!std::strcmp(s, "warn")) return LogLevel::Warn;
    if (!std::strcmp(s, "debug")) return LogLevel::Debug;
    if (!std::strcmp(s, "trace")) return LogLevel::Trace;
    return LogLevel::Info;
}

// Folder of sims3port.exe.
static std::filesystem::path ExeDir() {
    wchar_t buf[MAX_PATH];
    DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    return n ? std::filesystem::path(std::wstring(buf, n)).parent_path() : std::filesystem::current_path();
}

// sims3port.ini next to the exe: "key = value" lines become "--key value" (booleans: "--key" when the
// value is 1/true/yes/on). Relative game/save paths are relative to the exe folder. '#'/';' comments.
static std::vector<std::string> IniArgs(const std::filesystem::path& dir) {
    std::vector<std::string> out;
    FILE* f = _wfopen((dir / "sims3port.ini").c_str(), L"rb");
    if (!f) return out;
    auto trim = [](const std::string& x) {
        const char* ws = " \t\r\n";
        size_t a = x.find_first_not_of(ws), b = x.find_last_not_of(ws);
        return a == std::string::npos ? std::string() : x.substr(a, b - a + 1);
    };
    char line[1024];
    while (std::fgets(line, sizeof line, f)) {
        std::string l = trim(line);
        if (l.empty() || l[0] == '#' || l[0] == ';' || l[0] == '[') continue;
        size_t eq = l.find('=');
        std::string k = trim(l.substr(0, eq)), v = eq == std::string::npos ? "1" : trim(l.substr(eq + 1));
        if (v.size() >= 2 && v.front() == '"' && v.back() == '"') v = v.substr(1, v.size() - 2);
        for (char& c : k) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (k == "gear") continue;  // removed in 0.3 (the game's Options menu has a "Port settings" row)
        if (k == "fsr" && v == "4") {  // fsr = 0 / 1 (FSR 3.1) / 4 (FSR 4)
            out.push_back("--fsr4");
            continue;
        }
        if (k == "fullscreen" || k == "interp" || k == "stats" || k == "fsr" || k == "antilag") {
            if (v == "1" || v == "true" || v == "yes" || v == "on") out.push_back("--" + k);
            continue;
        }
        if ((k == "game" || k == "save" || k == "mods") && std::filesystem::path(v).is_relative())
            v = (dir / std::filesystem::path(v)).string();
        out.push_back("--" + k);
        out.push_back(v);
    }
    std::fclose(f);
    return out;
}

int main(int argc_in, char** argv_in) {
    const std::filesystem::path exe_dir = ExeDir();
    std::vector<std::string> args_s = {argv_in[0]};
    for (auto& x : IniArgs(exe_dir)) args_s.push_back(x);
    for (int i = 1; i < argc_in; ++i) args_s.push_back(argv_in[i]);
    std::vector<char*> args;
    for (auto& x : args_s) args.push_back(x.data());
    const int argc = static_cast<int>(args.size());
    char** argv = args.data();
    HostConfig cfg;
    cfg.ini_path = (exe_dir / "sims3port.ini").string();
    cfg.game_dir = "";
    std::string s3e_path;
    bool stats = false;
    bool interp = false;  // --interp: guest code only in Unicorn (no soft-float HLE, no recompiled code)
    if (const char* e = std::getenv("S3E_LOG")) SetLogLevel(ParseLevel(e));
    if (const char* e = std::getenv("S3E_TV_SELFTEST")) return s3e::TvVideoSelfTest(e);
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--game" && i + 1 < argc) cfg.game_dir = argv[++i];
        else if (a == "--s3e" && i + 1 < argc) s3e_path = argv[++i];
        else if (a == "--log" && i + 1 < argc) SetLogLevel(ParseLevel(argv[++i]));
        else if (a == "--stats") stats = true;
        else if (a == "--interp") interp = true;
        else if (a == "--cputest") {
#ifdef S3E_HAVE_DYNARMIC
            return RunCpuTests();
#else
            std::fprintf(stderr, "--cputest needs a build with dynarmic\n");
            return 2;
#endif
        }
        else if (a == "--size" && i + 1 < argc) {
            if (std::strcmp(argv[i + 1], "native") == 0) { cfg.native_size = true; ++i; }
            else if (std::sscanf(argv[++i], "%dx%d", &cfg.width, &cfg.height) != 2) { Usage(); return 2; }
            else cfg.native_size = false;
        }
        else if (a == "--fullscreen") cfg.fullscreen = true;
        else if (a == "--windowed") cfg.fullscreen = false;
        else if (a == "--fps" && i + 1 < argc) cfg.fps = std::max(0, std::atoi(argv[++i]));
        else if (a == "--aa" && i + 1 < argc) cfg.aa = argv[++i];
        else if (a == "--renderer" && i + 1 < argc) cfg.renderer = argv[++i];
        else if (a == "--fsr") cfg.fsr = true;
        else if (a == "--fsr4") cfg.fsr = cfg.fsr4 = true;
        else if (a == "--antilag") cfg.antilag = true;
        else if (a == "--ptbr" && i + 1 < argc) cfg.ptbr = std::atoi(argv[++i]) != 0;
        else if (a == "--pawnshop" && i + 1 < argc) cfg.pawnshop = std::atoi(argv[++i]) != 0;
        else if (a == "--scale" && i + 1 < argc) cfg.window_scale = std::atoi(argv[++i]);
        else if (a == "--save" && i + 1 < argc) cfg.save_dir = argv[++i];
        else if (a == "--mods" && i + 1 < argc) cfg.mods_dir = argv[++i];
        else if ((a == "--autotap" && i + 1 < argc) || a.rfind("--autotap=", 0) == 0 ||
                 (a == "--autotap-file" && i + 1 < argc)) {
            // T[@X,Y] separated by ';' or ',' : "3000@240,160;6000" or "3000,6000".
            // --autotap-file F: the same spec read from a file (newlines count as ';').
            std::string spec;
            if (a == "--autotap-file") {
                FILE* f = std::fopen(argv[++i], "rb");
                if (!f) { std::fprintf(stderr, "cannot open %s\n", argv[i]); return 2; }
                for (int ch; (ch = std::fgetc(f)) != EOF;) {
                    if (ch == '\n') { if (!spec.empty() && spec.back() != ';') spec += ';'; }
                    else if (ch != '\r') spec += static_cast<char>(ch);
                }
                std::fclose(f);
                while (!spec.empty() && spec.back() == ';') spec.pop_back();
            } else {
                spec = a == "--autotap" ? argv[++i] : a.substr(10);
            }
            const char* p = spec.c_str();
            while (*p) {
                char* end;
                HostConfig::AutoTap t;
                t.ms = static_cast<uint32_t>(std::strtoul(p, &end, 10));
                if (end == p) { Usage(); return 2; }
                p = end;
                if (std::strncmp(p, "@resize", 7) == 0) {
                    t.resize_w = static_cast<int>(std::strtol(p + 7, &end, 10));
                    if (*end != 'x') { Usage(); return 2; }
                    t.resize_h = static_cast<int>(std::strtol(end + 1, &end, 10));
                    p = end;
                } else if (std::strncmp(p, "@drag", 5) == 0) {
                    t.drag = true;
                    if (std::sscanf(p + 5, "%d,%d,%d,%d", &t.x, &t.y, &t.x2, &t.y2) != 4) { Usage(); return 2; }
                    p += 5;
                    for (int commas = 0; *p && (std::isdigit(static_cast<unsigned char>(*p)) || (*p == ',' && commas < 3) || *p == '-'); ++p)
                        commas += *p == ',';
                } else if (std::strncmp(p, "@memdump", 8) == 0) {
                    t.memdump = true;
                    p += 8;
                } else if (std::strncmp(p, "@fps", 4) == 0) {
                    t.fps = static_cast<int>(std::strtol(p + 4, &end, 10));
                    p = end;
                } else if (std::strncmp(p, "@key", 4) == 0) {
                    p += 4;
                    while (*p && *p != ',') t.key += *p++;
                    if (*p != ',' || t.key.empty()) { Usage(); return 2; }
                    t.key_ms = static_cast<uint32_t>(std::strtoul(p + 1, &end, 10));
                    p = end;
                } else if (std::strncmp(p, "@pdown", 6) == 0 || std::strncmp(p, "@pmove", 6) == 0 ||
                           std::strncmp(p, "@pup", 4) == 0) {
                    t.raw = p[2] == 'd' ? 1 : p[2] == 'm' ? 4 : 2;
                    p += t.raw == 2 ? 4 : 6;
                    t.x = static_cast<int>(std::strtol(p, &end, 10));
                    if (*end != ',') { Usage(); return 2; }
                    t.y = static_cast<int>(std::strtol(end + 1, &end, 10));
                    p = end;
                } else if (std::strncmp(p, "@shot", 5) == 0) {
                    t.shot = true;
                    p += 5;
                } else if (std::strncmp(p, "@stall", 6) == 0) {
                    t.stall = true;
                    p += 6;
                } else if (std::strncmp(p, "@back", 5) == 0) {
                    t.back = true;
                    p += 5;
                } else if (*p == '@') {
                    t.x = static_cast<int>(std::strtol(p + 1, &end, 10));
                    if (*end != ',') { Usage(); return 2; }
                    t.y = static_cast<int>(std::strtol(end + 1, &end, 10));
                    p = end;
                }
                cfg.autotap.push_back(t);
                if (*p == ',' || *p == ';') ++p; else break;
            }
        }
        else { Usage(); return 2; }
    }
    if (cfg.game_dir.empty()) {
        // Default: the current folder if it holds the game, else the exe's folder.
        cfg.game_dir = ".";
        if (!std::filesystem::exists("apk/assets/The Sims 3.s3e") &&
            std::filesystem::exists(exe_dir / "apk/assets/The Sims 3.s3e"))
            cfg.game_dir = exe_dir.string();
    }
    if (s3e_path.empty()) s3e_path = cfg.game_dir + "/apk/assets/The Sims 3.s3e";
    if (!std::filesystem::exists(std::filesystem::path(s3e_path))) {
        std::string msg = "Game files not found:\n" + s3e_path +
                          "\n\nPut the extracted apk/ and obbx/ folders next to sims3port.exe, or set\n"
                          "game = <folder> in sims3port.ini (see LEIA-ME.txt).";
        LOGE("main", "%s", msg.c_str());
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "The Sims 3 port", msg.c_str(), nullptr);
        return 1;
    }

    S3EImage img;
    std::string err;
    if (!LoadS3E(s3e_path, &img, &err)) {
        LOGE("main", "%s: %s", s3e_path.c_str(), err.c_str());
        return 1;
    }
    Emu emu;
    if (!emu.Init(&err, interp)) {
        LOGE("main", "emulator init: %s", err.c_str());
        return 1;
    }
    InstallCrashHandler(&emu);
    std::vector<uint32_t> thunks = emu.SetupImports(img.symbols);
    if (!MapS3E(emu, &img, thunks, &err)) {
        LOGE("main", "map: %s", err.c_str());
        return 1;
    }
    SoftFloatPatch(emu, interp);
    if (cfg.mods_dir.empty()) cfg.mods_dir = (exe_dir / "mods").string();
    ModsInit(cfg.mods_dir);
    ApplyGamePatches(emu, cfg.pawnshop);  // registers the port's built-in mods (game patches)
    ModsApplyCode(emu);
    size_t implemented = 0;
    for (const auto& i : emu.Imports()) implemented += i.fn != nullptr;
    LOGI("main", "imports: %zu, HLE implemented: %zu, stubbed: %zu", emu.Imports().size(), implemented,
         emu.Imports().size() - implemented);

    if (!HostInit(emu, cfg, &err)) {
        LOGE("main", "host init: %s", err.c_str());
        return 1;
    }
    // Debugging: S3E_RUN_MS=N stops the emulation after N ms (stats/state are still dumped).
    std::atomic<bool> done{false};
    std::thread watchdog;
    if (const char* e = std::getenv("S3E_RUN_MS")) {
        uint64_t ms = std::strtoull(e, nullptr, 10);
        watchdog = std::thread([&emu, &done, ms] {
            auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
            while (!done && std::chrono::steady_clock::now() < until)
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
            if (!done) {
                LOGI("main", "S3E_RUN_MS reached: stopping emulation");
                emu.Stop(0);
            }
        });
    }
    int rc = emu.Run(img.entry);
    done = true;
    if (watchdog.joinable()) watchdog.join();
    emu.DumpState("exit");
    emu.WriteProfile();
    if (stats) emu.DumpStats();
    HostShutdown();
    LOGI("main", "exit code %d", rc);
    return rc;
}
