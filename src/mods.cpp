// SPDX-License-Identifier: GPL-2.0-or-later
// Mod loader. Layout of one mod (docs/MODDING.md):
//   mods/<id>/mod.json     {"name", "version", "author", "description", "order", "depends": [...],
//                           "hooks": "x.dll"}
//   mods/<id>/files/...    served in place of the game file with the same path (res.dz member or a file
//                          under obbx/assets / apk/assets); new paths are added
//   mods/<id>/data.json    partial data patches merged when the file is loaded:
//                          {"strings": {"l10n/pt_BR/strings_generic.bin": {"1": "text", ...}},
//                           "bytes": [{"file": "bin/x.bin", "offset": 12, "expect": "c800", "data": "6400"}]}
//   mods/<id>/patches.json declarative code patches: {"patches": [{"name", "addr": "0x4a011894",
//                          "orig": ["e5d004b8", ...], "new": ["e3a00001", ...]}]}; a word may be
//                          "bl host:<fn>" / "b host:<fn>" (functions the port registers)
//   mods/<id>/host.json    host overrides: {"music": {"<game path>": ["file.mp3", ...]}, "keys": {"Q": "Escape"}}
// mods/mods.json keeps the load order and the disabled list (written by the Mods page of F10).
// Errors of a mod go to the port log and to mods/<id>/mod.log; changes apply on the next start.
#include "mods.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <SDL.h>
#include <windows.h>

#include <algorithm>
#include <cstring>
#include <cstdarg>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>

#include "host.h"
#include "json.h"
#include "log.h"
#include "s3e_mod_api.h"
#include "hle/tv_video.h"

namespace fs = std::filesystem;

namespace s3e {
bool SettingsIniSet(const std::string& path, const std::string& key, const std::string& value);  // settings_menu.cpp

namespace {

std::string g_dir;
std::vector<ModInfo> g_mods;
json::Value g_state;  // mods/mods.json
bool g_state_loaded = false;

struct HostFn {
    HleFn slow = nullptr;
    Emu::FastSvc fast = nullptr;
};
std::map<std::string, HostFn> g_host_fns;

std::string Lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
std::string NormRel(std::string s) {
    for (char& c : s)
        if (c == '\\') c = '/';
    while (!s.empty() && s[0] == '/') s.erase(0, 1);
    return Lower(s);
}
fs::path U8Path(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }
bool ReadText(const fs::path& p, std::string* out) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    std::ostringstream ss;
    ss << f.rdbuf();
    *out = ss.str();
    return true;
}

ModInfo* FindMod(const std::string& id) {
    for (auto& m : g_mods)
        if (m.id == id) return &m;
    return nullptr;
}

// Per-mod log file, truncated at start.
std::map<std::string, FILE*> g_logs;
void ModLog(ModInfo& m, bool error, const char* fmt, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (error) {
        LOGW("mods", "[%s] %s", m.id.c_str(), buf);
        m.errors.push_back(buf);
    } else {
        LOGI("mods", "[%s] %s", m.id.c_str(), buf);
    }
    if (m.builtin || m.dir.empty()) return;
    FILE*& f = g_logs[m.id];
    if (!f) f = _wfopen((fs::path(m.dir) / "mod.log").wstring().c_str(), L"w");
    if (f) {
        std::fprintf(f, "%s%s\n", error ? "ERRO: " : "", buf);
        std::fflush(f);
    }
}

bool ParseHexBytes(const std::string& s, std::vector<uint8_t>* out) {
    out->clear();
    std::string h;
    for (char c : s)
        if (!std::isspace(static_cast<unsigned char>(c))) h.push_back(c);
    if (h.size() % 2) return false;
    for (size_t i = 0; i < h.size(); i += 2) {
        char* end = nullptr;
        std::string b = h.substr(i, 2);
        long v = std::strtol(b.c_str(), &end, 16);
        if (*end) return false;
        out->push_back(static_cast<uint8_t>(v));
    }
    return true;
}
uint32_t ParseAddr(const json::Value* v) {
    if (!v) return 0;
    if (v->IsNumber()) return static_cast<uint32_t>(v->num);
    if (v->IsString()) return static_cast<uint32_t>(std::strtoul(v->str.c_str(), nullptr, 0));
    return 0;
}

// --------------------------------------------------------------------------------- active content
struct FileEntry {
    std::string host;
    std::string mod;
};
std::unordered_map<std::string, FileEntry> g_files;  // rel (lower) -> winning overlay

struct ByteEdit {
    std::string mod;
    size_t offset;
    std::vector<uint8_t> expect, data;
};
struct DataPatches {
    std::vector<ByteEdit> bytes;
    std::vector<std::pair<std::string, std::map<int, std::string>>> strings;  // (mod, index -> text)
};
std::unordered_map<std::string, DataPatches> g_data;  // rel (lower) -> patches in load order

std::unordered_map<std::string, std::vector<std::string>> g_music;  // game rel (lower) -> resolved files
// Position in each playlist, shared by every game track that maps to the same list: the radio's "next
// song" switches station (another bgm_stereo_*.mp3), so one folder for all stations walks through it.
std::map<std::vector<std::string>, size_t> g_music_next;
std::string g_tv_mod;  // mod that set the TV video
bool g_tv_mute = false;
std::unordered_map<int, int> g_keys;

std::vector<std::string> g_extra_strings;
struct OptionRow {
    uint32_t id;
    S3eOptionFn fn;
    void* user;
    const S3eModApi* api;
};
std::vector<OptionRow> g_options;
bool g_strings_frozen = false;  // set once the game has read strings_generic.bin
constexpr int kFirstModString = 1257;  // 1256 = the port's own "Port settings" row (hle/file.cpp)

// ------------------------------------------------------------------------------------ load mod dir
void LoadManifest(const fs::path& dir) {
    ModInfo m;
    m.id = dir.filename().string();
    m.dir = dir.string();
    m.name = m.id;
    std::string text, err;
    json::Value v;
    if (!ReadText(dir / "mod.json", &text)) return;  // not a mod folder
    if (!json::Parse(text, &v, &err) || !v.IsObject()) {
        g_mods.push_back(m);
        ModLog(g_mods.back(), true, "mod.json inválido: %s", err.c_str());
        g_mods.back().enabled = false;
        return;
    }
    m.name = v.Str("name", m.id);
    m.version = v.Str("version");
    m.author = v.Str("author");
    m.description = v.Str("description");
    m.order = v.Num("order", 0);
    m.hooks_dll = v.Str("hooks");
    const json::Value* d = v.Get("depends");
    if (!d) d = v.Get("dependencies");
    if (d && d->IsArray())
        for (const auto& x : d->arr)
            if (x.IsString()) m.depends.push_back(x.str);
    g_mods.push_back(m);
}

void LoadState() {
    g_state = json::Value();
    std::string text, err;
    if (!ReadText(fs::path(g_dir) / "mods.json", &text)) return;
    if (!json::Parse(text, &g_state, &err)) {
        LOGW("mods", "mods/mods.json invalid (%s): ignored", err.c_str());
        g_state = json::Value();
        return;
    }
    g_state_loaded = true;
}
bool StateDisabled(const std::string& id) {
    if (const json::Value* d = g_state.Get("disabled"); d && d->IsArray())
        for (const auto& x : d->arr)
            if (x.IsString() && x.str == id) return true;
    return false;
}
int StateOrder(const std::string& id) {
    if (const json::Value* o = g_state.Get("order"); o && o->IsArray())
        for (size_t i = 0; i < o->arr.size(); ++i)
            if (o->arr[i].IsString() && o->arr[i].str == id) return static_cast<int>(i);
    return -1;
}

void SortMods() {
    std::stable_sort(g_mods.begin(), g_mods.end(), [](const ModInfo& a, const ModInfo& b) {
        int oa = StateOrder(a.id), ob = StateOrder(b.id);
        if (oa >= 0 && ob >= 0) return oa < ob;
        if ((oa >= 0) != (ob >= 0)) {
            // listed mods keep their place; unlisted ones go by mod.json order, built-ins first
            if (a.builtin != b.builtin) return a.builtin;
            return oa >= 0;
        }
        if (a.builtin != b.builtin) return a.builtin;
        if (a.order != b.order) return a.order < b.order;
        return a.id < b.id;
    });
}

// ---------------------------------------------------------------------------------- content scan
void ScanFiles(ModInfo& m) {
    fs::path root = fs::path(m.dir) / "files";
    std::error_code ec;
    if (!fs::is_directory(root, ec)) return;
    for (auto it = fs::recursive_directory_iterator(root, ec); it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (ec || !it->is_regular_file(ec)) continue;
        std::string rel = NormRel(fs::relative(it->path(), root, ec).generic_string());
        if (auto prev = g_files.find(rel); prev != g_files.end()) {
            std::string msg = "arquivo " + rel + " também em " + prev->second.mod + " (vale o de " + m.id + ")";
            m.conflicts.push_back(msg);
            if (ModInfo* o = FindMod(prev->second.mod)) o->conflicts.push_back("arquivo " + rel + " substituido por " + m.id);
            ModLog(m, false, "conflito: %s", msg.c_str());
        }
        g_files[rel] = {it->path().string(), m.id};
    }
    ModLog(m, false, "%zu arquivo(s) em files/", static_cast<size_t>(std::count_if(
        g_files.begin(), g_files.end(), [&](const auto& kv) { return kv.second.mod == m.id; })));
}

void ScanData(ModInfo& m) {
    std::string text, err;
    if (!ReadText(fs::path(m.dir) / "data.json", &text)) return;
    json::Value v;
    if (!json::Parse(text, &v, &err) || !v.IsObject()) {
        ModLog(m, true, "data.json inválido: %s", err.c_str());
        return;
    }
    int n = 0;
    if (const json::Value* s = v.Get("strings"); s && s->IsObject()) {
        for (const auto& [file, table] : s->obj) {
            if (!table.IsObject()) continue;
            std::map<int, std::string> rows;
            for (const auto& [k, t] : table.obj)
                if (t.IsString()) rows[std::atoi(k.c_str())] = t.str;
            g_data[NormRel(file)].strings.emplace_back(m.id, rows);
            n += static_cast<int>(rows.size());
        }
    }
    if (const json::Value* b = v.Get("bytes"); b && b->IsArray()) {
        for (const auto& e : b->arr) {
            ByteEdit ed;
            ed.mod = m.id;
            ed.offset = static_cast<size_t>(e.Num("offset", -1));
            const std::string file = NormRel(e.Str("file"));
            if (file.empty() || !ParseHexBytes(e.Str("data"), &ed.data) || !ParseHexBytes(e.Str("expect"), &ed.expect) ||
                (!ed.expect.empty() && ed.expect.size() != ed.data.size())) {
                ModLog(m, true, "data.json: edicao de bytes inválida (file, offset, expect e data em hex do mesmo tamanho)");
                continue;
            }
            for (const ByteEdit& o : g_data[file].bytes) {
                if (o.mod != m.id && ed.offset < o.offset + o.data.size() && o.offset < ed.offset + ed.data.size()) {
                    std::string msg = file + " bytes " + std::to_string(ed.offset) + " também editados por " + o.mod;
                    m.conflicts.push_back(msg);
                    if (ModInfo* om = FindMod(o.mod)) om->conflicts.push_back(file + " bytes editados também por " + m.id);
                }
            }
            g_data[file].bytes.push_back(ed);
            ++n;
        }
    }
    ModLog(m, false, "data.json: %d edição(ões)", n);
}

void ScanHost(ModInfo& m) {
    std::string text, err;
    if (!ReadText(fs::path(m.dir) / "host.json", &text)) return;
    json::Value v;
    if (!json::Parse(text, &v, &err) || !v.IsObject()) {
        ModLog(m, true, "host.json inválido: %s", err.c_str());
        return;
    }
    if (const json::Value* mu = v.Get("music"); mu && mu->IsObject()) {
        for (const auto& [game, list] : mu->obj) {
            std::vector<std::string> files;
            auto add = [&](const std::string& f) {
                if (f.rfind("game:", 0) == 0) {
                    files.push_back(f);
                    return;
                }
                fs::path p = fs::path(m.dir) / U8Path(f);
                std::error_code ec;
                if (fs::is_directory(p, ec)) {
                    for (auto& e : fs::directory_iterator(p, ec))
                        if (Lower(e.path().extension().string()) == ".mp3") files.push_back(e.path().string());
                } else if (fs::is_regular_file(p, ec)) {
                    files.push_back(p.string());
                } else {
                    ModLog(m, true, "host.json: música %s não encontrada", f.c_str());
                }
            };
            if (list.IsString()) add(list.str);
            if (list.IsArray())
                for (const auto& x : list.arr)
                    if (x.IsString()) add(x.str);
            std::sort(files.begin(), files.end());
            if (files.empty()) continue;
            const std::string key = NormRel(game);
            if (g_music.count(key)) m.conflicts.push_back("música " + key + " também trocada por outro mod");
            g_music[key] = files;
            ModLog(m, false, "música %s -> %zu arquivo(s)", key.c_str(), files.size());
        }
    }
    if (const json::Value* k = v.Get("keys"); k && k->IsObject()) {
        for (const auto& [from, to] : k->obj) {
            SDL_Keycode a = SDL_GetKeyFromName(from.c_str());
            SDL_Keycode b = to.IsString() ? SDL_GetKeyFromName(to.str.c_str()) : SDLK_UNKNOWN;
            if (a == SDLK_UNKNOWN || b == SDLK_UNKNOWN) {
                ModLog(m, true, "host.json: tecla desconhecida %s -> %s", from.c_str(), to.IsString() ? to.str.c_str() : "?");
                continue;
            }
            if (g_keys.count(a)) m.conflicts.push_back("tecla " + from + " também remapeada por outro mod");
            g_keys[a] = b;
            ModLog(m, false, "tecla %s -> %s", from.c_str(), to.str.c_str());
        }
    }
    // "tv": video file(s) or folder for the TV screen (hle/tv_video.cpp); the game's TV sounds are
    // silenced unless "tv_game_sound": true.
    if (const json::Value* tv = v.Get("tv")) {
        std::vector<std::string> files;
        auto u8 = [](const fs::path& p) { const auto s = p.u8string(); return std::string(s.begin(), s.end()); };
        auto add = [&](const std::string& f) {
            fs::path p = fs::path(m.dir) / U8Path(f);
            std::error_code ec;
            if (fs::is_directory(p, ec)) {
                for (auto& e : fs::directory_iterator(p, ec)) {
                    const std::string x = Lower(e.path().extension().string());
                    if (x == ".mp4" || x == ".m4v" || x == ".mov" || x == ".wmv" || x == ".avi" || x == ".mkv")
                        files.push_back(u8(e.path()));
                }
            } else if (fs::is_regular_file(p, ec)) {
                files.push_back(u8(p));
            } else {
                ModLog(m, true, "host.json: vídeo %s não encontrado", f.c_str());
            }
        };
        if (tv->IsString()) add(tv->str);
        if (tv->IsArray())
            for (const auto& x : tv->arr)
                if (x.IsString()) add(x.str);
        std::sort(files.begin(), files.end());
        if (!files.empty()) {
            if (!g_tv_mod.empty()) m.conflicts.push_back("vídeo da TV também trocado por " + g_tv_mod);
            g_tv_mod = m.id;
            g_tv_mute = !v.Bool("tv_game_sound", false);
            TvVideoSetPlaylist(files, v.Bool("tv_filter", true));
            ModLog(m, false, "TV: %zu vídeo(s)%s", files.size(), g_tv_mute ? ", sons de TV do jogo mudos" : "");
        }
    }
}

// --------------------------------------------------------------------------------- code patches
struct Applied {
    uint32_t lo, hi;
    std::string mod;
};
std::vector<Applied> g_applied;

void ApplyPatches(Emu& emu, ModInfo& m, const std::string& text) {
    json::Value v;
    std::string err;
    if (!json::Parse(text, &v, &err) || !v.IsObject()) {
        ModLog(m, true, "patches.json inválido: %s", err.c_str());
        return;
    }
    const json::Value* list = v.Get("patches");
    if (!list || !list->IsArray()) {
        ModLog(m, true, "patches.json sem a lista \"patches\"");
        return;
    }
    for (const auto& p : list->arr) {
        const std::string name = p.Str("name", "?");
        const uint32_t addr = ParseAddr(p.Get("addr"));
        const json::Value* orig = p.Get("orig");
        const json::Value* repl = p.Get("new");
        if (!addr || (addr & 3) || !orig || !orig->IsArray() || !repl || !repl->IsArray() || repl->arr.empty()) {
            ModLog(m, true, "%s: addr/orig/new ausentes ou invalidos", name.c_str());
            continue;
        }
        const uint32_t span = 4u * static_cast<uint32_t>(std::max(orig->arr.size(), repl->arr.size()));
        if (!emu.Valid(addr, span)) {
            ModLog(m, true, "%s: 0x%08x fora da memoria do jogo", name.c_str(), addr);
            continue;
        }
        bool match = true;
        for (size_t i = 0; i < orig->arr.size(); ++i) {
            const uint32_t want = static_cast<uint32_t>(std::strtoul(orig->arr[i].str.c_str(), nullptr, 16));
            if (emu.R32(addr + 4 * static_cast<uint32_t>(i)) != want) match = false;
        }
        if (!match) {
            ModLog(m, true, "%s: o código em 0x%08x não é o esperado (outra versão do jogo?); patch recusado",
                   name.c_str(), addr);
            continue;
        }
        bool clash = false;
        for (const Applied& a : g_applied)
            if (addr < a.hi && a.lo < addr + span) {
                std::string msg = name + ": 0x" + [&] { char b[16]; std::snprintf(b, sizeof b, "%08x", addr); return std::string(b); }() +
                                  " já alterado por " + a.mod;
                m.conflicts.push_back(msg);
                if (ModInfo* o = FindMod(a.mod)) o->conflicts.push_back(name + " de " + m.id + " recusado (mesmo endereco)");
                ModLog(m, true, "%s; patch recusado", msg.c_str());
                clash = true;
                break;
            }
        if (clash) continue;
        // resolve the new words (host thunks first: a missing one cancels the patch)
        std::vector<uint32_t> words;
        bool ok = true;
        for (size_t i = 0; i < repl->arr.size() && ok; ++i) {
            const std::string w = repl->arr[i].str;
            const uint32_t at = addr + 4 * static_cast<uint32_t>(i);
            if (w.rfind("bl host:", 0) == 0 || w.rfind("b host:", 0) == 0) {
                const bool link = w[1] == 'l';
                const std::string fn = w.substr(w.find(':') + 1);
                auto it = g_host_fns.find(fn);
                uint32_t thunk = it == g_host_fns.end() ? 0 : emu.AddHostFunction(fn, "", it->second.slow);
                if (!thunk) {
                    ModLog(m, true, "%s: funcao do port \"%s\" indisponivel", name.c_str(), fn.c_str());
                    ok = false;
                    break;
                }
                if (it->second.fast && !std::getenv("S3E_DIFF"))
                    emu.SetFastSvc((thunk - gmap::kThunkBase) / 8, it->second.fast);
                words.push_back((link ? 0xEB000000u : 0xEA000000u) |
                                ((static_cast<int32_t>(thunk - (at + 8)) >> 2) & 0x00FFFFFFu));
            } else {
                char* end = nullptr;
                words.push_back(static_cast<uint32_t>(std::strtoul(w.c_str(), &end, 16)));
                if (w.empty() || *end) {
                    ModLog(m, true, "%s: palavra inválida \"%s\"", name.c_str(), w.c_str());
                    ok = false;
                }
            }
        }
        if (!ok) continue;
        for (size_t i = 0; i < words.size(); ++i) emu.W32(addr + 4 * static_cast<uint32_t>(i), words[i]);
        g_applied.push_back({addr, addr + span, m.id});
        ModLog(m, false, "%s aplicado em 0x%08x (%zu palavra(s))", name.c_str(), addr, words.size());
    }
}

// --------------------------------------------------------------------------------------- hook API
Emu* g_emu = nullptr;
struct ModRuntime {
    std::string id;  // g_mods may be reordered by the Mods page: look the info up by id
    S3eModApi api;
    HMODULE dll = nullptr;
};
std::vector<std::unique_ptr<ModRuntime>> g_rt;

ModRuntime* RtOf(const S3eModApi* api) {
    for (auto& r : g_rt)
        if (&r->api == api) return r.get();
    return nullptr;
}

struct HookRec {
    ModRuntime* rt;
    S3eHookFn fn;
    void* user;
};
std::unordered_map<uint32_t, HookRec> g_hooks;  // import index of the hook thunk -> hook

uint64_t HookSlow(Call& c) {
    auto it = g_hooks.find(c.index);
    if (it == g_hooks.end()) return c.emu.Reg(0);
    return it->second.fn(&it->second.rt->api, it->second.user);
}
uint64_t NopSlow(Call& c) { return c.emu.Reg(0); }

void ApiLog(const S3eModApi* api, const char* s) {
    if (ModRuntime* r = RtOf(api))
        if (ModInfo* m = FindMod(r->id)) ModLog(*m, false, "%s", s ? s : "");
}
uint32_t ApiRead32(uint32_t a) { return g_emu->Valid(a, 4) ? g_emu->R32(a) : 0; }
void ApiWrite32(uint32_t a, uint32_t v) {
    if (g_emu->Valid(a, 4)) g_emu->W32(a, v);
}
int ApiRead(uint32_t a, void* dst, uint32_t n) {
    if (!g_emu->Valid(a, n)) return 0;
    std::memcpy(dst, g_emu->Host(a), n);
    return 1;
}
int ApiWrite(uint32_t a, const void* src, uint32_t n) {
    if (!g_emu->Valid(a, n)) return 0;
    std::memcpy(g_emu->Host(a), src, n);
    return 1;
}
uint32_t ApiReg(int r) { return g_emu->Reg(r); }
void ApiSetReg(int r, uint32_t v) { g_emu->SetReg(r, v); }
uint32_t ApiCall(uint32_t addr, const uint32_t* args, int n) {
    std::vector<uint32_t> a(args, args + std::max(0, n));
    return g_emu->CallGuest(addr, a);
}

int ApiHook(const S3eModApi* api, uint32_t addr, S3eHookFn fn, void* user, uint32_t* original) {
    ModRuntime* rt = RtOf(api);
    ModInfo* mi = rt ? FindMod(rt->id) : nullptr;
    if (!mi || !fn || (addr & 3) || !g_emu->Valid(addr, 8)) return -1;
    ModInfo& m = *mi;
    for (const Applied& a : g_applied)
        if (addr < a.hi && a.lo < addr + 4) {
            char at[16];
            std::snprintf(at, sizeof at, "%08x", addr);
            m.conflicts.push_back(std::string("hook em 0x") + at + " sobre código já alterado por " + a.mod);
            ModLog(m, true, "hook em 0x%08x recusado: código já alterado por %s", addr, a.mod.c_str());
            return -2;
        }
    const uint32_t ins = g_emu->R32(addr);
    const bool branch = ((ins >> 25) & 7) == 5;
    const bool pcrel = ((ins >> 16) & 15) == 15 || (ins & 15) == 15 || ((ins >> 12) & 15) == 15;
    if (branch || pcrel || (ins >> 28) == 0xf) {
        ModLog(m, true, "hook em 0x%08x recusado: a 1a instrucao (0x%08x) usa pc ou desvia", addr, ins);
        return -3;
    }
    char name[48];
    std::snprintf(name, sizeof name, "hook_%s_%08x", m.id.c_str(), addr);
    const uint32_t entry = g_emu->AddHostFunction(name, "", HookSlow);
    std::snprintf(name, sizeof name, "hookorig_%s_%08x", m.id.c_str(), addr);
    const uint32_t tramp = g_emu->AddHostFunction(name, "", NopSlow);
    if (!entry || !tramp) {
        ModLog(m, true, "hook em 0x%08x: sem espaco para o trampolim", addr);
        return -4;
    }
    g_hooks[(entry - gmap::kThunkBase) / 8] = {rt, fn, user};
    // original: the moved first instruction, then back into the function
    g_emu->W32(tramp, ins);
    g_emu->W32(tramp + 4, 0xEA000000u | ((static_cast<int32_t>((addr + 4) - (tramp + 4 + 8)) >> 2) & 0x00FFFFFFu));
    g_emu->W32(addr, 0xEA000000u | ((static_cast<int32_t>(entry - (addr + 8)) >> 2) & 0x00FFFFFFu));
    g_applied.push_back({addr, addr + 4, m.id});
    if (original) *original = tramp;
    ModLog(m, false, "hook em 0x%08x (original em 0x%08x)", addr, tramp);
    return 0;
}

int ApiAddString(const S3eModApi* api, const char* s) {
    if (g_strings_frozen || !s) return -1;
    g_extra_strings.push_back(s);
    (void)api;
    return 0x800 + kFirstModString + static_cast<int>(g_extra_strings.size()) - 1;
}
int ApiAddOption(const S3eModApi* api, const char* label, S3eOptionFn fn, void* user) {
    const int id = ApiAddString(api, label);
    if (id < 0 || !fn) return -1;
    g_options.push_back({static_cast<uint32_t>(id), fn, user, api});
    if (ModRuntime* r = RtOf(api))
        if (ModInfo* m = FindMod(r->id)) ModLog(*m, false, "opção \"%s\" (id 0x%x)", label, id);
    return id;
}

void LoadDll(ModInfo& m) {
    fs::path p = fs::path(m.dir) / U8Path(m.hooks_dll);
    HMODULE h = LoadLibraryW(p.wstring().c_str());
    if (!h) {
        ModLog(m, true, "não abriu %s (erro %lu)", m.hooks_dll.c_str(), GetLastError());
        return;
    }
    auto init = reinterpret_cast<S3eModInitFn>(GetProcAddress(h, "S3eModInit"));
    if (!init) {
        ModLog(m, true, "%s não exporta S3eModInit", m.hooks_dll.c_str());
        FreeLibrary(h);
        return;
    }
    auto rt = std::make_unique<ModRuntime>();
    rt->id = m.id;
    rt->dll = h;
    S3eModApi& a = rt->api;
    a.version = S3E_MOD_API_VERSION;
    a.mod_id = m.id.c_str();
    a.log = ApiLog;
    a.read32 = ApiRead32;
    a.write32 = ApiWrite32;
    a.read = ApiRead;
    a.write = ApiWrite;
    a.reg = ApiReg;
    a.set_reg = ApiSetReg;
    a.call = ApiCall;
    a.hook = ApiHook;
    a.add_string = ApiAddString;
    a.add_option = ApiAddOption;
    ModRuntime* raw = rt.get();
    g_rt.push_back(std::move(rt));
    const int r = init(&raw->api);
    if (r != 0) ModLog(m, true, "S3eModInit devolveu %d", r);
    else ModLog(m, false, "%s carregado", m.hooks_dll.c_str());
}

}  // namespace

// ============================================================================================ API
void ModsInit(const std::string& mods_dir) {
    g_dir = mods_dir;
    g_mods.clear();
    LoadState();
    std::error_code ec;
    if (!g_dir.empty() && fs::is_directory(g_dir, ec)) {
        for (auto& e : fs::directory_iterator(g_dir, ec))
            if (e.is_directory(ec)) LoadManifest(e.path());
    }
    for (auto& m : g_mods) m.enabled = m.errors.empty() && !StateDisabled(m.id);
    LOGI("mods", "%zu mod(s) em %s", g_mods.size(), g_dir.c_str());
}

void ModsRegisterHostFn(const std::string& name, HleFn slow, Emu::FastSvc fast) { g_host_fns[name] = {slow, fast}; }

void ModsRegisterBuiltin(const std::string& id, const std::string& name, const std::string& description,
                         const std::string& patches_json, bool enabled, const std::string& ini_key) {
    ModInfo m;
    m.id = id;
    m.name = name;
    m.description = description;
    m.builtin = true;
    m.version = "port";
    m.author = "Sims3Port";
    m.order = -1000;
    m.patches_json = patches_json;
    m.ini_key = ini_key;
    m.enabled = ini_key.empty() ? enabled && !StateDisabled(id) : enabled;
    g_mods.push_back(m);
}

void ModsApplyCode(Emu& emu) {
    g_emu = &emu;
    SortMods();
    // dependencies: present, enabled and earlier in the load order
    for (size_t i = 0; i < g_mods.size(); ++i) {
        ModInfo& m = g_mods[i];
        m.active = m.enabled;
        for (const std::string& d : m.depends) {
            auto it = std::find_if(g_mods.begin(), g_mods.end(), [&](const ModInfo& o) { return o.id == d; });
            if (it == g_mods.end()) {
                ModLog(m, true, "depende de \"%s\", que não está instalado", d.c_str());
                m.active = false;
            } else if (!it->active) {
                ModLog(m, true, "depende de \"%s\", que está desligado", d.c_str());
                m.active = false;
            } else if (static_cast<size_t>(it - g_mods.begin()) > i) {
                ModLog(m, true, "depende de \"%s\", que carrega depois (mude a ordem)", d.c_str());
                m.active = false;
            }
        }
    }
    for (ModInfo& m : g_mods) {
        if (!m.active) continue;
        if (m.builtin) {
            ApplyPatches(emu, m, m.patches_json);
            continue;
        }
        ScanFiles(m);
        ScanData(m);
        ScanHost(m);
        std::string text;
        if (ReadText(fs::path(m.dir) / "patches.json", &text)) ApplyPatches(emu, m, text);
    }
    for (ModInfo& m : g_mods)
        if (m.active && !m.builtin && !m.hooks_dll.empty()) LoadDll(m);
    std::string order;
    for (const ModInfo& m : g_mods) order += (order.empty() ? "" : ", ") + m.id + (m.active ? "" : " (off)");
    LOGI("mods", "load order: %s", order.c_str());
}

std::string ModsFindFile(const std::string& rel) {
    auto it = g_files.find(NormRel(rel));
    return it == g_files.end() ? std::string() : it->second.host;
}

void ModsPatchData(const std::string& rel, std::vector<uint8_t>* data) {
    const std::string key = NormRel(rel);
    if (g_tv_mute && key.rfind("sounds/sfx_tv_", 0) == 0) {  // the TV video brings its own sound
        std::fill(data->begin(), data->end(), uint8_t{0});
        LOGI("mods", "[%s] %s: som de TV do jogo silenciado", g_tv_mod.c_str(), key.c_str());
    }
    if (key.find("strings_generic.bin") != std::string::npos) g_strings_frozen = true;
    auto it = g_data.find(key);
    if (it == g_data.end()) return;
    for (const ByteEdit& e : it->second.bytes) {
        ModInfo* m = FindMod(e.mod);
        if (e.offset + e.data.size() > data->size()) {
            if (m) ModLog(*m, true, "%s: offset %zu fora do arquivo (%zu bytes)", rel.c_str(), e.offset, data->size());
            continue;
        }
        if (!e.expect.empty() && !std::equal(e.expect.begin(), e.expect.end(), data->begin() + static_cast<long>(e.offset))) {
            if (m) ModLog(*m, true, "%s: bytes em %zu não são os esperados; edição recusada", rel.c_str(), e.offset);
            continue;
        }
        std::copy(e.data.begin(), e.data.end(), data->begin() + static_cast<long>(e.offset));
        if (m) ModLog(*m, false, "%s: %zu byte(s) em %zu", rel.c_str(), e.data.size(), e.offset);
    }
    if (it->second.strings.empty()) return;
    // strings_*.bin of l10n: u16 count, then `count` lines ended by '\n' (docs/formats/strings.md)
    if (data->size() < 2) return;
    const size_t count = (*data)[0] | ((*data)[1] << 8);
    std::vector<std::string> lines;
    size_t p = 2;
    while (lines.size() < count && p <= data->size()) {
        size_t q = p;
        while (q < data->size() && (*data)[q] != '\n') ++q;
        lines.emplace_back(reinterpret_cast<const char*>(data->data() + p), q - p);
        p = q + 1;
    }
    if (lines.size() != count) {
        for (auto& [mod, rows] : it->second.strings)
            if (ModInfo* m = FindMod(mod)) ModLog(*m, true, "%s não tem o formato de strings esperado", rel.c_str());
        return;
    }
    std::vector<uint8_t> tail(data->begin() + static_cast<long>(std::min(p, data->size())), data->end());
    for (auto& [mod, rows] : it->second.strings) {
        ModInfo* m = FindMod(mod);
        for (auto& [idx, text] : rows) {
            if (idx < 0 || idx >= static_cast<int>(lines.size())) {
                if (m) ModLog(*m, true, "%s: linha %d não existe", rel.c_str(), idx);
                continue;
            }
            lines[idx] = text;
        }
        if (m) ModLog(*m, false, "%s: %zu texto(s) trocado(s)", rel.c_str(), rows.size());
    }
    std::vector<uint8_t> out = {(*data)[0], (*data)[1]};
    for (const auto& l : lines) {
        out.insert(out.end(), l.begin(), l.end());
        out.push_back('\n');
    }
    out.insert(out.end(), tail.begin(), tail.end());
    *data = std::move(out);
}

bool ModsTouches(const std::string& rel) {
    const std::string key = NormRel(rel);
    return g_files.count(key) || g_data.count(key);
}

std::vector<std::string> ModsExtraStrings() {
    g_strings_frozen = true;
    return g_extra_strings;
}

std::vector<uint32_t> ModsOptionIds() {
    std::vector<uint32_t> ids;
    for (const auto& o : g_options) ids.push_back(o.id);
    return ids;
}
bool ModsOptionTap(uint32_t id) {
    for (const auto& o : g_options)
        if (o.id == id) {
            o.fn(o.api, o.user);
            return true;
        }
    return false;
}

std::string ModsMusicOverride(const std::string& name) {
    auto it = g_music.find(NormRel(name));
    if (it == g_music.end() || it->second.empty()) return {};
    size_t& next = g_music_next[it->second];
    const std::string pick = it->second[next % it->second.size()];
    ++next;
    LOGI("mods", "música %s -> %s", name.c_str(), pick.c_str());
    return pick;
}

int ModsRemapKey(int k) {
    auto it = g_keys.find(k);
    return it == g_keys.end() ? k : it->second;
}

std::vector<ModInfo>& ModsList() { return g_mods; }
const std::string& ModsDir() { return g_dir; }

void ModsMove(int i, int dir) {
    const int j = i + dir;
    if (i < 0 || j < 0 || i >= static_cast<int>(g_mods.size()) || j >= static_cast<int>(g_mods.size())) return;
    std::swap(g_mods[i], g_mods[j]);
}

bool ModsSaveState(std::string* err) {
    std::string out = "{\n  \"order\": [";
    for (size_t i = 0; i < g_mods.size(); ++i) out += (i ? ", " : "") + std::string("\"") + g_mods[i].id + "\"";
    out += "],\n  \"disabled\": [";
    bool first = true;
    for (const ModInfo& m : g_mods)
        if (!m.enabled && m.ini_key.empty()) {
            out += (first ? "" : ", ") + std::string("\"") + m.id + "\"";
            first = false;
        }
    out += "]\n}\n";
    bool ok = true;
    for (const ModInfo& m : g_mods)
        if (!m.ini_key.empty() && !Config().ini_path.empty())
            ok &= SettingsIniSet(Config().ini_path, m.ini_key, m.enabled ? "1" : "0");
    if (g_dir.empty()) {
        if (err) *err = "sem pasta de mods";
        return false;
    }
    std::error_code ec;
    fs::create_directories(g_dir, ec);
    FILE* f = _wfopen((fs::path(g_dir) / "mods.json").wstring().c_str(), L"wb");
    if (!f) {
        if (err) *err = "não foi possível gravar mods/mods.json";
        return false;
    }
    ok &= std::fwrite(out.data(), 1, out.size(), f) == out.size();
    ok &= std::fclose(f) == 0;
    if (!ok && err) *err = "erro ao gravar o estado dos mods";
    return ok;
}

}  // namespace s3e
