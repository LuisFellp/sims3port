// SPDX-License-Identifier: GPL-2.0-or-later
// s3eFile + s3eCompression. Paths:
//   ram://x  -> save dir (%APPDATA%\Sims3Port)             (writable)
//   rom://x, plain x -> 1) members of mounted .dz archives  2) save dir  3) obbx/assets  4) apk/assets
// A .dz is mounted (index parsed, members decompressed on open) the first time the game opens it;
// the game's own derbh registers a user filesystem for it (s3eFileAddUserFileSys), which we accept
// but do not route through, serving members natively instead (docs/dz-format.md).
#include <lzma.h>
#include <zlib.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <memory>
#include <cstdlib>
#include <string>
#include <vector>

#include <SDL.h>
#include "emu.h"
#include "host.h"
#include "log.h"
#include "mods.h"
#include "hle/tv_video.h"
#include "perf.h"

namespace fs = std::filesystem;

namespace s3e {

bool LzmaAloneDecode(const uint8_t* in, size_t in_len, std::vector<uint8_t>* out, uint64_t expect);

namespace {

enum FileErr : int32_t {
    ERR_NONE = 0, ERR_PARAM = 1, ERR_TOO_MANY = 2, ERR_ALREADY_REG = 3, ERR_NOT_FOUND = 4,
    ERR_UNAVAIL = 5, ERR_DEVICE = 6, ERR_UNSUPPORTED = 7, ERR_MEM = 8, ERR_GENERIC = 9,
    ERR_INVALID_DRIVE = 10, ERR_INVALID_PATH = 11, ERR_DATA = 12, ERR_EOF = 13,
};
int32_t g_err = ERR_NONE;

std::string Lower(std::string s) {
    for (char& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return s;
}
std::string NormSlashes(std::string s) {
    std::replace(s.begin(), s.end(), '\\', '/');
    while (s.find("//") != std::string::npos) s.replace(s.find("//"), 2, "/");
    while (!s.empty() && s.front() == '/') s.erase(s.begin());
    if (s.rfind("./", 0) == 0) s = s.substr(2);
    return s;
}

// ------------------------------------------------------------------------------------- DTRZ mounts
struct DzEntry {
    uint32_t offset, packed, size, method;
};
struct DzArchive {
    std::string path;
    std::vector<uint8_t> data;
    std::map<std::string, DzEntry> entries;  // lower-case member path -> entry
};
std::vector<std::unique_ptr<DzArchive>> g_mounts;

bool MountDz(const std::string& host_path) {
    for (auto& m : g_mounts)
        if (m->path == host_path) return true;
    auto ar = std::make_unique<DzArchive>();
    ar->path = host_path;
    FILE* f = std::fopen(host_path.c_str(), "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    ar->data.resize(static_cast<size_t>(std::ftell(f)));
    std::fseek(f, 0, SEEK_SET);
    size_t got = std::fread(ar->data.data(), 1, ar->data.size(), f);
    std::fclose(f);
    const auto& d = ar->data;
    if (got != d.size() || d.size() < 9 || std::memcmp(d.data(), "DTRZ", 4) != 0) return false;
    auto u16 = [&](size_t o) { return static_cast<uint32_t>(d[o] | (d[o + 1] << 8)); };
    auto u32 = [&](size_t o) { return u16(o) | (u16(o + 2) << 16); };
    uint32_t nfiles = u16(4), nfolders = u16(6);
    size_t c = 9;
    auto cstr = [&](std::string* s) {
        size_t e = c;
        while (e < d.size() && d[e]) e++;
        if (e >= d.size()) return false;
        s->assign(reinterpret_cast<const char*>(&d[c]), e - c);
        c = e + 1;
        return true;
    };
    std::vector<std::string> names(nfiles), folders(nfolders);
    for (auto& n : names)
        if (!cstr(&n)) return false;
    for (uint32_t i = 1; i < nfolders; ++i)
        if (!cstr(&folders[i])) return false;
    size_t attrs = c;
    c += 6 * nfiles;
    uint32_t nlocs = u16(c + 2);
    size_t locs = c + 4;
    if (locs + 16ull * nlocs > d.size()) return false;
    for (uint32_t i = 0; i < nfiles; ++i) {
        uint32_t folder = u16(attrs + 6 * i), idx = u16(attrs + 6 * i + 2);
        if (folder >= nfolders || idx >= nlocs) return false;
        size_t r = locs + 16ull * idx;
        DzEntry e{u32(r), 0, u32(r + 4), u32(r + 12)};
        uint32_t end = idx + 1 < nlocs ? u32(r + 16) : static_cast<uint32_t>(d.size());
        e.packed = end - e.offset;
        std::string p = folders[folder].empty() ? names[i] : NormSlashes(folders[folder]) + "/" + names[i];
        ar->entries[Lower(p)] = e;
    }
    LOGI("file", "mounted %s: %u members", host_path.c_str(), nfiles);
    g_mounts.push_back(std::move(ar));
    return true;
}

bool DzFind(const std::string& rel, DzArchive** ar, DzEntry* e) {
    std::string key = Lower(NormSlashes(rel));
    for (auto it = g_mounts.rbegin(); it != g_mounts.rend(); ++it) {
        auto f = (*it)->entries.find(key);
        if (f != (*it)->entries.end()) {
            *ar = it->get();
            *e = f->second;
            return true;
        }
    }
    return false;
}

bool DzRead(DzArchive* ar, const DzEntry& e, std::vector<uint8_t>* out) {
    if (e.offset + static_cast<uint64_t>(e.packed) > ar->data.size()) return false;
    const uint8_t* p = ar->data.data() + e.offset;
    if (e.method == 0x100) {
        out->assign(p, p + std::min(e.size, e.packed));
        return true;
    }
    if (e.method == 0x200) {
        if (e.size == 0) {
            out->clear();
            return true;
        }
        return LzmaAloneDecode(p, e.packed, out, e.size);
    }
    LOGE("file", "unsupported .dz method 0x%x", e.method);
    return false;
}

// Data override for modding tests: S3E_OVERRIDE=<dir> serves <dir>/<member path> in place of an
// archive member (only for paths that exist in a mounted .dz). The original archive is never touched.
// Mods (mods/<id>/files/, mods.cpp) come first; S3E_OVERRIDE stays as a quick test aid.
bool OverrideRead(const std::string& rel, std::vector<uint8_t>* out) {
    fs::path p;
    if (std::string mod = ModsFindFile(rel); !mod.empty()) {
        p = fs::path(mod);
    } else {
        const char* dir = std::getenv("S3E_OVERRIDE");
        if (!dir || !*dir) return false;
        p = fs::path(dir) / fs::path(NormSlashes(rel));
    }
    FILE* f = std::fopen(p.string().c_str(), "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    out->resize(static_cast<size_t>(std::ftell(f)));
    std::fseek(f, 0, SEEK_SET);
    size_t got = std::fread(out->data(), 1, out->size(), f);
    std::fclose(f);
    if (got != out->size()) return false;
    LOGI("file", "override: %s <- %s (%zu bytes)", rel.c_str(), p.string().c_str(), out->size());
    return true;
}

// Member bytes as the game sees them: overlay or archive, then the mods' partial data patches.
bool MemberRead(DzArchive* ar, const DzEntry& e, const std::string& rel, std::vector<uint8_t>* out) {
    if (!OverrideRead(rel, out) && !DzRead(ar, e, out)) return false;
    ModsPatchData(rel, out);
    return true;
}

// ------------------------------------------------------------------------------------- handles
struct File {
    uint32_t guest;                 // the s3eFile* handed to the game
    std::string name;
    FILE* fp = nullptr;             // disk file
    std::vector<uint8_t> mem;       // archive member / owned memory
    uint32_t guest_buf = 0, guest_len = 0;  // s3eFileOpenFromMemory over guest memory
    bool is_mem = false, is_guest_mem = false, writable = false;
    uint64_t pos = 0;
    bool eof = false;

    uint64_t Size() const {
        if (fp) {
            long cur = std::ftell(fp);
            std::fseek(fp, 0, SEEK_END);
            long n = std::ftell(fp);
            std::fseek(fp, cur, SEEK_SET);
            return static_cast<uint64_t>(n);
        }
        return is_guest_mem ? guest_len : mem.size();
    }
};
std::map<uint32_t, std::unique_ptr<File>> g_files;

File* Get(uint32_t h) {
    auto it = g_files.find(h);
    if (it == g_files.end()) {
        g_err = ERR_PARAM;
        return nullptr;
    }
    return it->second.get();
}

File* NewHandle(Emu& emu, const std::string& name) {
    auto f = std::make_unique<File>();
    f->guest = emu.Alloc(16);  // opaque guest-side object, so the pointer is unique and valid
    f->name = name;
    File* raw = f.get();
    g_files[f->guest] = std::move(f);
    return raw;
}

enum class Drive { Default, Rom, Ram };
std::string StripDrive(const std::string& path, Drive* drive) {
    std::string lp = Lower(path);
    *drive = Drive::Default;
    if (lp.rfind("ram://", 0) == 0 || lp.rfind("tmp://", 0) == 0) {
        *drive = Drive::Ram;
        return NormSlashes(path.substr(6));
    }
    if (lp.rfind("rom://", 0) == 0 || lp.rfind("raw://", 0) == 0) {
        *drive = Drive::Rom;
        return NormSlashes(path.substr(6));
    }
    return NormSlashes(path);
}

// Find an existing file on disk for a read-only open (case-insensitive fallback per component).
std::string FindOnDisk(const std::string& rel, Drive drive) {
    if (drive != Drive::Ram)
        if (std::string mod = ModsFindFile(rel); !mod.empty()) return mod;  // mods/<id>/files/
    std::vector<std::string> roots;
    if (drive != Drive::Rom) roots.push_back(Config().save_dir);
    if (drive != Drive::Ram) {
        roots.push_back(Config().game_dir + "/obbx/assets");
        roots.push_back(Config().game_dir + "/apk/assets");
    }
    for (const auto& root : roots) {
        fs::path p = fs::path(root) / fs::path(rel);
        std::error_code ec;
        if (fs::is_regular_file(p, ec)) return p.string();
    }
    return {};
}

std::string WritePath(const std::string& rel) { return (fs::path(Config().save_dir) / fs::path(rel)).string(); }

// l10n/<lang>/strings_generic.bin: u16 little-endian count, then count strings each ended by '\n'. The
// port appends its own strings (game UI ids are 0x800 + index): index 1256 = the "port settings" row
// that game_patches.cpp adds to the Options menu (kPortRowId).
void AddPortStrings(const std::string& rel, std::vector<uint8_t>* mem) {
    const std::string r = Lower(NormSlashes(rel));
    const size_t at = r.find("l10n/");
    const std::string tail = "/strings_generic.bin";
    if (at == std::string::npos || r.size() < tail.size() || r.compare(r.size() - tail.size(), tail.size(), tail) != 0)
        return;
    if (mem->size() < 2 || (*mem)[0] + 256u * (*mem)[1] != 1256) return;  // known build only
    const std::string lang = r.substr(at + 5, r.size() - tail.size() - (at + 5));
    const char* text = lang == "pt_br" ? "Configura\xc3\xa7\xc3\xb5" "es do port"
                     : lang == "de"    ? "Port-Einstellungen"
                     : lang == "es_es" ? "Ajustes del port"
                     : lang == "fr_fr" ? "R\xc3\xa9glages du port"
                     : lang == "it"    ? "Impostazioni del port"
                                       : "Port settings";
    mem->insert(mem->end(), text, text + std::strlen(text));
    mem->push_back('\n');
    // texts registered by hook DLLs (S3eModApi::add_string): indices 1257 on
    const std::vector<std::string> extra = ModsExtraStrings();
    for (const std::string& t : extra) {
        mem->insert(mem->end(), t.begin(), t.end());
        mem->push_back('\n');
    }
    const uint32_t count = 1257 + static_cast<uint32_t>(extra.size());
    (*mem)[0] = static_cast<uint8_t>(count & 0xff);
    (*mem)[1] = static_cast<uint8_t>(count >> 8);
    LOGI("file", "%s: port string 1256 added (\"%s\"), %zu mod string(s)", rel.c_str(), text, extra.size());
}

// anim2d.m3g (JSR-184 file, sections stored uncompressed in this build) holds one Mesh per HUD piece; the
// 9-slice panels skip a few texels of art on both sides of each seam, so curved borders step at the joins
// (worst at HighRes). tools/gen_panel_seams.py measured the transparent gutters in the atlases and lists
// new seam edges; here the listed meshes switch their texcoords to 1/2048 units (values doubled, VertexBuffer
// texcoord scale halved) and get those edges. Same file size; section Adler-32 recomputed.
enum { kHighRes, kLowRes };
struct SeamFix {
    int res;
    uint32_t uid;
    int axis;
    int old_edge, new_edge;
};
const SeamFix kSeamFixes[] = {
#include "generated/panel_seams.inc"
};

uint32_t Rd32(const std::vector<uint8_t>& m, size_t o) {
    return m[o] | m[o + 1] << 8 | m[o + 2] << 16 | static_cast<uint32_t>(m[o + 3]) << 24;
}
void Wr32(std::vector<uint8_t>* m, size_t o, uint32_t v) {
    for (int i = 0; i < 4; ++i) (*m)[o + i] = static_cast<uint8_t>(v >> (8 * i));
}

void FixPanelSeams(const std::string& archive, const std::string& rel, std::vector<uint8_t>* mem) {
    const std::string r = Lower(NormSlashes(rel)), a = Lower(NormSlashes(archive));
    if (r.size() < 10 || r.compare(r.size() - 10, 10, "anim2d.m3g") != 0) return;
    const int res = a.find("/highres/") != std::string::npos ? kHighRes : a.find("/lowres/") != std::string::npos ? kLowRes : -1;
    if (res < 0 || SDL_getenv("S3E_NO_SEAMFIX")) return;
    std::vector<uint8_t>& m = *mem;
    static const uint8_t kMagic[12] = {0xab, 'J', 'S', 'R', '1', '8', '4', 0xbb, '\r', '\n', 0x1a, '\n'};
    if (m.size() < 12 || std::memcmp(m.data(), kMagic, 12) != 0) return;
    struct Obj {
        uint8_t type;
        size_t off, len;
    };
    std::vector<Obj> objs(1);  // index 0 = null reference
    std::vector<size_t> sections;
    for (size_t p = 12; p + 13 <= m.size();) {
        const uint32_t total = Rd32(m, p + 1);
        if (m[p] != 0 || total < 13 || p + total > m.size()) {
            LOGW("file", "%s: compressed or bad M3G section, panel seams left as is", rel.c_str());
            return;
        }
        sections.push_back(p);
        for (size_t q = p + 9; q + 5 <= p + total - 4;) {
            const uint32_t len = Rd32(m, q + 1);
            if (q + 5 + len > p + total - 4) return;
            objs.push_back({m[q], q + 5, len});
            q += 5 + len;
        }
        p += total;
    }
    auto skip_obj3d = [&](size_t q, uint32_t* uid) {
        if (uid) *uid = Rd32(m, q);
        q += 4;
        q += 4 + 4 * static_cast<size_t>(Rd32(m, q));
        const uint32_t n = Rd32(m, q);
        q += 4;
        for (uint32_t i = 0; i < n; ++i) q += 8 + Rd32(m, q + 4);
        return q;
    };
    std::map<uint32_t, uint32_t> mesh_vb;  // mesh user id -> VertexBuffer index
    std::map<uint32_t, int> vb_users;
    for (size_t i = 1; i < objs.size(); ++i) {
        if (objs[i].type != 14) continue;  // Mesh
        uint32_t uid = 0;
        size_t q = skip_obj3d(objs[i].off, &uid);
        if (m[q++]) q += 40;   // Transformable: component transform
        if (m[q++]) q += 64;   // general transform
        q += 2 + 1 + 4;        // Node: rendering, picking, alpha factor, scope
        if (m[q++]) q += 10;   // alignment
        const uint32_t vb = Rd32(m, q);
        mesh_vb[uid] = vb;
        ++vb_users[vb];
    }
    int patched = 0;
    std::map<uint32_t, bool> done;
    for (const SeamFix& f : kSeamFixes) {
        if (f.res != res || done.count(f.uid)) continue;
        done[f.uid] = true;
        auto it = mesh_vb.find(f.uid);
        if (it == mesh_vb.end() || it->second >= objs.size() || objs[it->second].type != 21 || vb_users[it->second] != 1) {
            LOGD("file", "seam fix: mesh %u skipped (vertex buffer)", f.uid);
            continue;
        }
        size_t q = skip_obj3d(objs[it->second].off, nullptr) + 4 + 4 + 16 + 4 + 4;
        if (Rd32(m, q) != 1) continue;  // one texcoord array
        const size_t tc = q + 4;
        const uint32_t va = Rd32(m, tc);
        float scale;
        std::memcpy(&scale, &m[tc + 16], 4);
        if (va >= objs.size() || objs[va].type != 20 || scale != 1.0f / 1024) {
            LOGD("file", "seam fix: mesh %u skipped (texcoord array)", f.uid);
            continue;
        }
        size_t v = skip_obj3d(objs[va].off, nullptr);
        const uint8_t cs = m[v], cc = m[v + 1], enc = m[v + 2];
        const uint16_t n = static_cast<uint16_t>(m[v + 3] | m[v + 4] << 8);
        if (cs != 2 || cc != 2 || n != 4) {
            LOGD("file", "seam fix: mesh %u skipped (%u x %u, %u vertices)", f.uid, cs, cc, n);
            continue;
        }
        v += 5;
        int16_t val[4][2], prev[2] = {0, 0};
        for (int i = 0; i < 4; ++i)
            for (int c = 0; c < 2; ++c) {
                int16_t x;
                std::memcpy(&x, &m[v + (i * 2 + c) * 2], 2);
                val[i][c] = enc ? static_cast<int16_t>(prev[c] + x) : x;
                prev[c] = val[i][c];
            }
        int16_t out[4][2];
        for (int i = 0; i < 4; ++i)
            for (int c = 0; c < 2; ++c) {
                int nv = val[i][c] * 2;
                for (const SeamFix& g : kSeamFixes)
                    if (g.res == res && g.uid == f.uid && g.axis == c && g.old_edge == val[i][c]) nv = g.new_edge;
                out[i][c] = static_cast<int16_t>(nv);
            }
        m[v - 3] = 0;  // raw (not delta) encoding
        std::memcpy(&m[v], out, sizeof out);
        const float half = 1.0f / 2048;
        std::memcpy(&m[tc + 16], &half, 4);
        ++patched;
    }
    for (size_t p : sections) {
        const uint32_t total = Rd32(m, p + 1);
        Wr32(&m, p + total - 4, static_cast<uint32_t>(adler32(1, &m[p], total - 4)));
    }
    LOGI("file", "%s: %d panel pieces with seam UVs fixed (%s)", rel.c_str(), patched, res == kHighRes ? "HighRes" : "LowRes");
    if (SDL_getenv("S3E_DUMP_SEAMFIX"))  // research: the patched file, for tools/ parsers
        if (FILE* fp = std::fopen("anim2d_fixed.m3g", "wb")) std::fwrite(m.data(), 1, m.size(), fp), std::fclose(fp);
}

// Finds the first RGBA square Image2D of an uncompressed M3G file: offset of its pixels and its size.
// Also returns the section offsets so the caller can recompute their Adler-32 after patching.
bool FindRgbaImage(const std::vector<uint8_t>& m, size_t* img, uint32_t* S, std::vector<size_t>* sections) {
    static const uint8_t kMagic[12] = {0xab, 'J', 'S', 'R', '1', '8', '4', 0xbb, '\r', '\n', 0x1a, '\n'};
    if (m.size() < 12 || std::memcmp(m.data(), kMagic, 12) != 0) return false;
    *img = 0;
    for (size_t p = 12; p + 13 <= m.size();) {
        const uint32_t total = Rd32(m, p + 1);
        if (m[p] != 0 || total < 13 || p + total > m.size()) return false;  // compressed: leave alone
        sections->push_back(p);
        for (size_t q = p + 9; q + 5 <= p + total - 4;) {
            const uint32_t len = Rd32(m, q + 1);
            if (q + 5 + len > p + total - 4) return false;
            if (m[q] == 10 && !*img) {  // Image2D: Object3D, format, mutable, w, h, palette, pixels
                size_t o = q + 5 + 4;
                o += 4 + 4 * static_cast<size_t>(Rd32(m, o));
                const uint32_t n = Rd32(m, o);
                o += 4;
                for (uint32_t i = 0; i < n; ++i) o += 8 + Rd32(m, o + 4);
                const uint8_t fmt = m[o], mut = m[o + 1];
                const uint32_t w = Rd32(m, o + 2), h = Rd32(m, o + 6);
                o += 10;
                o += 4 + Rd32(m, o);  // palette
                const uint32_t plen = Rd32(m, o);
                o += 4;
                if (fmt == 100 && !mut && w == h && w >= 64 && plen == w * h * 4 && o + plen <= q + 5 + len) *img = o, *S = w;
            }
            q += 5 + len;
        }
        p += total;
    }
    return *img != 0;
}

void FixSectionChecksums(std::vector<uint8_t>* m, const std::vector<size_t>& sections) {
    for (size_t p : sections) {
        const uint32_t total = Rd32(*m, p + 1);
        Wr32(m, p + total - 4, static_cast<uint32_t>(adler32(1, &(*m)[p], total - 4)));
    }
}

// Texture side of the panel seam fix (tools/gen_panel_seams.py, src/generated/panel_atlas.inc). With the
// UV edges on the texel edges next to each gutter, bilinear filtering reads one texel into the gutter; the
// gutter gets the neighbouring art of the other piece, so both sides blend like adjacent texels of one
// drawing. Pieces whose art is drawn a texel off their neighbour (Options panel: right corners, 1 texel
// vertically) are moved first.
enum { kShift, kFill };
struct AtlasFix {
    int res;
    const char* atlas;
    int op, axis, a, b, p0, p1, shift;
};
const AtlasFix kAtlasFixes[] = {
#include "generated/panel_atlas.inc"
};

void FixPanelAtlas(const std::string& archive, const std::string& rel, std::vector<uint8_t>* mem) {
    const std::string r = Lower(NormSlashes(rel)), ar = Lower(NormSlashes(archive));
    const int res = ar.find("/highres/") != std::string::npos ? kHighRes : ar.find("/lowres/") != std::string::npos ? kLowRes : -1;
    if (res < 0 || SDL_getenv("S3E_NO_SEAMFIX")) return;
    bool any = false;
    for (const AtlasFix& f : kAtlasFixes) {
        const size_t n = std::strlen(f.atlas);
        if (f.res == res && r.size() >= n && r.compare(r.size() - n, n, f.atlas) == 0 && (r.size() == n || r[r.size() - n - 1] == '/')) any = true;
    }
    if (!any) return;
    std::vector<uint8_t>& m = *mem;
    std::vector<size_t> sections;
    size_t img = 0;
    uint32_t S = 0;
    if (!FindRgbaImage(m, &img, &S, &sections)) {
        LOGW("file", "%s: no uncompressed RGBA image, panel seams left as is", rel.c_str());
        return;
    }
    const int s = static_cast<int>(S);
    // texel (t along the seam axis, i across it)
    auto px = [&](int axis, int t, int i) { return &m[img + (static_cast<size_t>(axis == 0 ? i : t) * S + (axis == 0 ? t : i)) * 4]; };
    int shifts = 0, fills = 0;
    for (const AtlasFix& f : kAtlasFixes) {
        const size_t n = std::strlen(f.atlas);
        if (f.res != res || r.size() < n || r.compare(r.size() - n, n, f.atlas) != 0) continue;
        if (f.a < 0 || f.b >= s || f.p0 < 0 || f.p1 >= s || f.a > f.b || f.p0 > f.p1) continue;
        if (f.op == kShift) {
            for (int t = f.a; t <= f.b; ++t) {
                std::vector<uint8_t> line((f.p1 - f.p0 + 1) * 4);
                for (int i = f.p0; i <= f.p1; ++i) std::memcpy(&line[(i - f.p0) * 4], px(f.axis, t, i), 4);
                for (int i = f.p0; i <= f.p1; ++i) {
                    const int from = i + f.shift;
                    if (from >= f.p0 && from <= f.p1) std::memcpy(px(f.axis, t, i), &line[(from - f.p0) * 4], 4);
                }
            }
            ++shifts;
        } else {
            for (int i = std::max(0, f.p0 - 4); i <= std::min(s - 1, f.p1 + 4); ++i) {
                const bool core = i >= f.p0 && i <= f.p1;
                for (int c = f.a + 1; c < f.b; ++c) {
                    uint8_t* d = px(f.axis, c, i);
                    if (!core && d[3]) continue;  // beyond the pieces: clear texels only
                    const uint8_t* lo = px(f.axis, f.a, i);
                    const uint8_t* hi = px(f.axis, f.b, i);
                    if (c - f.a < f.b - c) std::memcpy(d, hi, 4);
                    else if (c - f.a > f.b - c) std::memcpy(d, lo, 4);
                    else for (int k = 0; k < 4; ++k) d[k] = static_cast<uint8_t>((lo[k] + hi[k] + 1) / 2);
                }
            }
            ++fills;
        }
    }
    FixSectionChecksums(&m, sections);
    LOGI("file", "%s: panel seams: %d pieces moved, %d gutters filled", rel.c_str(), shifts, fills);
}

// Loading screen tip ticker (texture_quad_hud_group08_loadscreen.m3g, one 512x512 RGBA Image2D, stored
// uncompressed). Measured with S3E_DRAWLOG_AT: the background is texels u 481..511 / v 225..511 stretched
// over the whole 1280x720 layout (v 511 at the top, 225 at the bottom), a vertical gradient; the ticker's
// two edge masks use texels u 449..507 / v 97..149 over y 666..720 (v 149 at the top). The masks' opaque
// part is one flat colour (the gradient's last row, 65,78,129), so over the lighter background at that
// height they show as a darker box with straight edges. Here each mask row gets the background colour at
// the same screen height (alpha kept). Coordinates are fractions of the image, so LowRes works the same.
void FixLoadscreenTicker(const std::string& rel, std::vector<uint8_t>* mem) {
    const std::string r = Lower(NormSlashes(rel));
    const std::string name = "texture_quad_hud_group08_loadscreen.m3g";
    if (r.size() < name.size() || r.compare(r.size() - name.size(), name.size(), name) != 0) return;
    if (SDL_getenv("S3E_NO_SEAMFIX")) return;
    std::vector<uint8_t>& m = *mem;
    std::vector<size_t> sections;
    size_t img = 0;
    uint32_t S = 0;
    if (!FindRgbaImage(m, &img, &S, &sections)) return;
    auto px = [&](int x, int y) { return &m[img + (static_cast<size_t>(y) * S + x) * 4]; };
    const double k = S / 512.0;  // texels per 512-texel unit
    // background colour at screen height y (0..720 of the layout), sampled down the gradient's centre column
    auto bg = [&](double y, int c) {
        const double v = (511.0 - y / 720.0 * (511.0 - 225.0)) * k - 0.5;  // texel-centre coordinate
        const int r0 = std::clamp(static_cast<int>(std::floor(v)), static_cast<int>(225 * k), static_cast<int>(511 * k) - 1);
        const double f = std::clamp(v - r0, 0.0, 1.0);
        const int col = static_cast<int>(496 * k);
        return (1 - f) * px(col, r0)[c] + f * px(col, std::min(r0 + 1, static_cast<int>(511 * k) - 1))[c];
    };
    const int r_lo = static_cast<int>(97 * k), r_hi = static_cast<int>(149 * k);
    const int c_lo = static_cast<int>(449 * k), c_hi = static_cast<int>(507 * k);
    // sanity: the mask must still be the flat dark colour we measured, or this is not the expected build
    const uint8_t* probe = px(c_hi - 1, (r_lo + r_hi) / 2);
    if (probe[3] != 255 || std::abs(probe[0] - 65) > 3 || std::abs(probe[1] - 78) > 3 || std::abs(probe[2] - 129) > 3) return;
    for (int row = r_lo - 1; row <= r_hi; ++row) {  // one extra row each side for bilinear filtering
        if (row < 0 || row >= static_cast<int>(S)) continue;
        const double y = 666.0 + (149.0 * k - (row + 0.5)) / ((149.0 - 97.0) * k) * 54.0;
        uint8_t rgb[3];
        for (int c = 0; c < 3; ++c) rgb[c] = static_cast<uint8_t>(std::lround(bg(std::clamp(y, 666.0, 720.0), c)));
        for (int col = c_lo; col < c_hi; ++col) std::memcpy(px(col, row), rgb, 3);
    }
    FixSectionChecksums(&m, sections);
    LOGI("file", "%s: loading tip ticker masks blended into the background gradient", rel.c_str());
}

uint32_t OpenFile(Emu& emu, const std::string& path, const std::string& mode) {
    Drive drive;
    std::string rel = StripDrive(path, &drive);
    bool write = mode.find('w') != std::string::npos || mode.find('a') != std::string::npos ||
                 mode.find('+') != std::string::npos;
    if (!write && drive != Drive::Ram) {
        DzArchive* ar;
        DzEntry e;
        if (DzFind(rel, &ar, &e)) {
            File* f = NewHandle(emu, path);
            f->is_mem = true;
            if (!MemberRead(ar, e, rel, &f->mem)) {
                g_files.erase(f->guest);
                g_err = ERR_DATA;
                return 0;
            }
            AddPortStrings(rel, &f->mem);
            FixPanelSeams(ar->path, rel, &f->mem);
            FixPanelAtlas(ar->path, rel, &f->mem);
            FixLoadscreenTicker(rel, &f->mem);
            TvVideoFileLoaded(Lower(NormSlashes(rel)), f->mem);
            LOGD("file", "open \"%s\" (%s) -> dz member, %zu bytes (lr 0x%08x)", path.c_str(), mode.c_str(), f->mem.size(),
                 emu.Reg(14));
            if (const char* bt = std::getenv("S3E_OPEN_BT"); bt && *bt && rel.find(bt) != std::string::npos)
                emu.LogBacktrace(emu.Reg(13));
            return f->guest;
        }
    }
    std::string host;
    if (write) {
        host = WritePath(rel);
        std::error_code ec;
        fs::create_directories(fs::path(host).parent_path(), ec);
    } else {
        host = FindOnDisk(rel, drive);
        if (host.empty()) {
            LOGI("file", "open \"%s\" (%s) -> not found", path.c_str(), mode.c_str());
            g_err = ERR_NOT_FOUND;
            return 0;
        }
    }
    std::string m = mode;
    if (m.find('b') == std::string::npos) m += 'b';
    FILE* fp = std::fopen(host.c_str(), m.c_str());
    if (!fp) {
        LOGI("file", "open \"%s\" (%s) -> fopen(%s) failed", path.c_str(), mode.c_str(), host.c_str());
        g_err = ERR_NOT_FOUND;
        return 0;
    }
    File* f = NewHandle(emu, path);
    f->fp = fp;
    f->writable = write;
    LOGI("file", "open \"%s\" (%s) -> %s", path.c_str(), mode.c_str(), host.c_str());
    if (!write && Lower(host).size() > 3 && Lower(host).substr(Lower(host).size() - 3) == ".dz") MountDz(host);
    return f->guest;
}

bool Exists(const std::string& path) {
    Drive drive;
    std::string rel = StripDrive(path, &drive);
    DzArchive* ar;
    DzEntry e;
    if (drive != Drive::Ram && DzFind(rel, &ar, &e)) return true;
    return !FindOnDisk(rel, drive).empty();
}

}  // namespace

// Whole-file read by game path (same lookup as s3eFileOpen "rb"): for host-side consumers (audio).
bool FileReadAll(const std::string& path, std::vector<uint8_t>* out) {
    Drive drive;
    std::string rel = StripDrive(path, &drive);
    DzArchive* ar;
    DzEntry e;
    if (drive != Drive::Ram && DzFind(rel, &ar, &e)) return MemberRead(ar, e, rel, out);
    std::string host = FindOnDisk(rel, drive);
    if (host.empty()) return false;
    FILE* f = std::fopen(host.c_str(), "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    out->resize(static_cast<size_t>(std::ftell(f)));
    std::fseek(f, 0, SEEK_SET);
    size_t got = std::fread(out->data(), 1, out->size(), f);
    std::fclose(f);
    return got == out->size();
}

bool LzmaAloneDecode(const uint8_t* in, size_t in_len, std::vector<uint8_t>* out, uint64_t expect) {
    if (in_len < 13) return false;
    lzma_options_lzma opt{};
    opt.lc = in[0] % 9;
    opt.lp = (in[0] / 9) % 5;
    opt.pb = in[0] / 45;
    opt.dict_size = std::max<uint32_t>(in[1] | (in[2] << 8) | (in[3] << 16) | (static_cast<uint32_t>(in[4]) << 24), 4096);
    uint64_t size = 0;
    for (int i = 0; i < 8; ++i) size |= static_cast<uint64_t>(in[5 + i]) << (8 * i);
    if (size == ~0ull) size = expect;
    lzma_filter filters[2] = {{LZMA_FILTER_LZMA1, &opt}, {LZMA_VLI_UNKNOWN, nullptr}};
    lzma_stream s = LZMA_STREAM_INIT;
    if (lzma_raw_decoder(&s, filters) != LZMA_OK) return false;
    out->resize(static_cast<size_t>(size));
    s.next_in = in + 13;
    s.avail_in = in_len - 13;
    s.next_out = out->data();
    s.avail_out = out->size();
    lzma_ret r = LZMA_OK;
    while (s.avail_out && r == LZMA_OK) r = lzma_code(&s, LZMA_RUN);
    size_t got = out->size() - s.avail_out;
    lzma_end(&s);
    return got == size;
}

HLE(s3eFileOpen) {
    std::string path = c.emu.Str(c.u(0)), mode = c.u(1) ? c.emu.Str(c.u(1)) : "rb";
    g_err = ERR_NONE;
    PerfAdd(kPfFileOpens);
    return OpenFile(c.emu, path, mode);
}

HLE(s3eFileOpenFromMemory) {
    File* f = NewHandle(c.emu, "<memory>");
    f->is_mem = f->is_guest_mem = true;
    f->guest_buf = c.u(0);
    f->guest_len = c.u(1);
    f->writable = true;
    return f->guest;
}

HLE(s3eFileClose) {
    File* f = Get(c.u(0));
    if (!f) return 1;
    if (f->fp) std::fclose(f->fp);
    c.emu.Free(f->guest);
    g_files.erase(c.u(0));
    return 0;
}

// uint32 s3eFileRead(void* buffer, uint32 elemSize, uint32 noElems, s3eFile* file) -> elements read
HLE(s3eFileRead) {
    File* f = Get(c.u(3));
    uint32_t elem = c.u(1), count = c.u(2);
    if (!f || !elem || !count) return 0;
    uint64_t want = static_cast<uint64_t>(elem) * count;
    if (!c.emu.Valid(c.u(0), static_cast<uint32_t>(want))) {
        g_err = ERR_PARAM;
        return 0;
    }
    uint8_t* dst = c.emu.Host(c.u(0));
    uint64_t got;
    if (f->fp) {
        got = std::fread(dst, 1, static_cast<size_t>(want), f->fp);
    } else {
        uint64_t size = f->Size();
        got = f->pos < size ? std::min(want, size - f->pos) : 0;
        const uint8_t* src = f->is_guest_mem ? c.emu.Host(f->guest_buf) : f->mem.data();
        std::memcpy(dst, src + f->pos, static_cast<size_t>(got));
        f->pos += got;
    }
    if (got < want) {
        f->eof = true;
        g_err = ERR_EOF;
    }
    static const bool log_reads = SDL_getenv("S3E_LOG_READS") != nullptr;  // research: where data lands
    if (log_reads)
        LOGI("file", "read \"%s\" %llu bytes -> guest 0x%08x (file pos %llu, lr 0x%08x)", f->name.c_str(),
             static_cast<unsigned long long>(got), c.u(0), static_cast<unsigned long long>(f->pos - got), c.emu.Reg(14));
    if (const char* bt = std::getenv("S3E_OPEN_BT"); log_reads && bt && *bt && f->name.find(bt) != std::string::npos)
        c.emu.LogBacktrace(c.emu.Reg(13));
    PerfAdd(kPfFileReads);
    PerfAdd(kPfFileBytes, static_cast<double>(got));
    return static_cast<uint32_t>(got / elem);
}

HLE(s3eFileWrite) {
    File* f = Get(c.u(3));
    uint32_t elem = c.u(1), count = c.u(2);
    if (!f || !elem || !count) return 0;
    uint64_t n = static_cast<uint64_t>(elem) * count;
    const uint8_t* src = c.emu.Host(c.u(0));
    if (f->fp) return static_cast<uint32_t>(std::fwrite(src, elem, count, f->fp));
    if (f->is_guest_mem) {
        uint64_t room = f->pos < f->guest_len ? f->guest_len - f->pos : 0;
        uint64_t w = std::min(room, n);
        std::memcpy(c.emu.Host(f->guest_buf + static_cast<uint32_t>(f->pos)), src, static_cast<size_t>(w));
        f->pos += w;
        return static_cast<uint32_t>(w / elem);
    }
    g_err = ERR_UNSUPPORTED;
    return 0;
}

HLE(s3eFileGetChar) {
    File* f = Get(c.u(0));
    if (!f) return static_cast<uint32_t>(-1);
    if (f->fp) {
        int ch = std::fgetc(f->fp);
        if (ch == EOF) f->eof = true;
        return static_cast<uint32_t>(ch);
    }
    if (f->pos >= f->Size()) {
        f->eof = true;
        return static_cast<uint32_t>(-1);
    }
    const uint8_t* src = f->is_guest_mem ? c.emu.Host(f->guest_buf) : f->mem.data();
    return src[f->pos++];
}

// s3eResult s3eFileSeek(s3eFile* file, int32 offset, s3eFileSeekOrigin origin) SET=0 CUR=1 END=2
HLE(s3eFileSeek) {
    File* f = Get(c.u(0));
    if (!f) return 1;
    int32_t off = c.i(1);
    uint32_t origin = c.u(2);
    f->eof = false;
    if (f->fp) return std::fseek(f->fp, off, origin == 0 ? SEEK_SET : origin == 1 ? SEEK_CUR : SEEK_END) ? 1 : 0;
    int64_t base = origin == 0 ? 0 : origin == 1 ? static_cast<int64_t>(f->pos) : static_cast<int64_t>(f->Size());
    int64_t np = base + off;
    if (np < 0 || np > static_cast<int64_t>(f->Size())) {
        g_err = ERR_PARAM;
        return 1;
    }
    f->pos = static_cast<uint64_t>(np);
    return 0;
}

HLE(s3eFileTell) {
    File* f = Get(c.u(0));
    if (!f) return static_cast<uint32_t>(-1);
    return f->fp ? static_cast<uint32_t>(std::ftell(f->fp)) : static_cast<uint32_t>(f->pos);
}

HLE(s3eFileGetSize) {
    File* f = Get(c.u(0));
    if (!f) return static_cast<uint32_t>(-1);
    return static_cast<uint32_t>(f->Size());
}

HLE(s3eFileCheckExists) {
    std::string p = c.emu.Str(c.u(0));
    bool e = !p.empty() && Exists(p);
    LOGD("file", "exists \"%s\" -> %d", p.c_str(), e);
    return e;
}

HLE(s3eFileGetError) { return static_cast<uint32_t>(g_err); }

// int64 s3eFileGetFileInt(const char* filename, s3eFileProperty prop)
HLE(s3eFileGetFileInt) {
    std::string p = c.emu.Str(c.u(0));
    uint32_t prop = c.u(1);
    Drive drive;
    std::string rel = StripDrive(p, &drive);
    std::string host = FindOnDisk(rel, drive);
    DzArchive* ar;
    DzEntry e;
    bool in_dz = drive != Drive::Ram && DzFind(rel, &ar, &e);
    std::error_code ec;
    switch (prop) {
        case 0: return (in_dz || !host.empty()) ? 1 : 0;  // S3E_FILE_ISFILE
        case 1: {                                           // S3E_FILE_ISDIR (0x110 in runtime: dir lookup)
            for (const auto& root : {Config().save_dir, Config().game_dir + "/obbx/assets", Config().game_dir + "/apk/assets"})
                if (fs::is_directory(fs::path(root) / rel, ec)) return 1;
            return 0;
        }
        case 2: return 0;                                   // S3E_FILE_ISUSER
        case 3: return drive == Drive::Ram || (!in_dz && host.rfind(Config().save_dir, 0) == 0);  // ISWRITABLE
        case 4:                                             // S3E_FILE_SIZE
            if (in_dz) {
                // the game sizes its buffer with this (fstat), so it must match the opened member
                std::vector<uint8_t> data;
                const bool changed = ModsTouches(rel) || rel.find("strings_generic") != std::string::npos ||
                                     (std::getenv("S3E_OVERRIDE") && OverrideRead(rel, &data));
                if (changed && MemberRead(ar, e, rel, &data)) {
                    AddPortStrings(rel, &data);
                    return data.size();
                }
                return e.size;
            }
            if (!host.empty()) return static_cast<uint64_t>(fs::file_size(host, ec));
            g_err = ERR_NOT_FOUND;
            return ~0ull;
        case 5:                                             // S3E_FILE_MODIFIED_DATE (ms)
            if (!host.empty()) {
                auto t = fs::last_write_time(host, ec);
                auto sys = std::chrono::clock_cast<std::chrono::system_clock>(t);
                return static_cast<uint64_t>(
                    std::chrono::duration_cast<std::chrono::milliseconds>(sys.time_since_epoch()).count());
            }
            return 0;
        default:
            LOGW("file", "s3eFileGetFileInt(\"%s\", %u) unsupported", p.c_str(), prop);
            g_err = ERR_PARAM;
            return ~0ull;
    }
}

HLE(s3eFileMakeDirectory) {
    Drive drive;
    std::string rel = StripDrive(c.emu.Str(c.u(0)), &drive);
    std::error_code ec;
    fs::create_directories(WritePath(rel), ec);
    return ec ? 1 : 0;
}

HLE(s3eFileAddUserFileSys) {
    uint32_t p = c.u(0);
    LOGI("file", "s3eFileAddUserFileSys(0x%08x) accepted (members served natively)", p);
    return 0;
}

// ------------------------------------------------------------------------------------- compression
// s3eResult s3eCompressionDecomp(const void* src, uint32 srcLen, void** ppDst, uint32* pDstLen, algo)
// (runtime so:0x6ef58). algo <= 4; 0 = auto-detect. The runtime's detector (so:0x6e754) yields 2 for a
// zlib header (CMF&0xf == 8, (CMF<<8|FLG) % 31 == 0), 3 for a 2-byte magic (gzip), 4 for LZMA-alone;
// 1 is the fallback (raw deflate). If *ppDst == 0 the runtime grows a buffer with s3eRealloc and
// returns it; otherwise it fills at most *pDstLen bytes. *pDstLen receives the output size.
namespace {
int DetectAlgo(const uint8_t* s, uint32_t n) {
    if (n >= 2 && s[0] == 0x1f && s[1] == 0x8b) return 3;
    if (n >= 2 && (s[0] & 0xf) == 8 && ((s[0] << 8) | s[1]) % 31 == 0 && !(s[1] & 0x20)) return 2;
    if (n >= 13 && s[0] <= 0xe1) return 4;
    return 1;
}

bool Inflate(const uint8_t* src, uint32_t len, int window_bits, std::vector<uint8_t>* out) {
    z_stream z{};
    if (inflateInit2(&z, window_bits) != Z_OK) return false;
    z.next_in = const_cast<Bytef*>(src);
    z.avail_in = len;
    out->resize(std::max<size_t>(len * 4u, 4096));
    int r = Z_OK;
    while (r == Z_OK) {
        if (z.total_out == out->size()) out->resize(out->size() * 2);
        z.next_out = out->data() + z.total_out;
        z.avail_out = static_cast<uInt>(out->size() - z.total_out);
        r = inflate(&z, Z_NO_FLUSH);
        if (r == Z_BUF_ERROR && z.avail_in == 0) break;  // truncated input: keep what we have
        if (r == Z_BUF_ERROR) r = Z_OK;
    }
    out->resize(z.total_out);
    inflateEnd(&z);
    return r == Z_STREAM_END || r == Z_BUF_ERROR;
}
}  // namespace

uint32_t GuestMalloc(Emu& emu, uint32_t size);

HLE(s3eCompressionDecomp) {
    uint32_t src = c.u(0), src_len = c.u(1), pdst = c.u(2), plen = c.u(3), algo = c.stack_word(0);
    if (!src || !src_len || !pdst || algo > 4 || !c.emu.Valid(src, src_len)) return 1;
    const uint8_t* s = c.emu.Host(src);
    int a = algo == 0 ? DetectAlgo(s, src_len) : static_cast<int>(algo);
    // The caller's algo value is a hint; a mismatching header wins (the runtime checks it too).
    if (a == 2 && DetectAlgo(s, src_len) == 3) a = 3;
    std::vector<uint8_t> out;
    bool ok;
    switch (a) {
        case 1: ok = Inflate(s, src_len, -15, &out); break;
        case 2: ok = Inflate(s, src_len, 15, &out); break;
        case 3: ok = Inflate(s, src_len, 15 + 16, &out); break;
        default: ok = LzmaAloneDecode(s, src_len, &out, 0); break;
    }
    if (!ok) {
        LOGW("comp", "s3eCompressionDecomp(algo %u -> %d, %u bytes) failed", algo, a, src_len);
        return 1;
    }
    uint32_t dst = c.emu.R32(pdst);
    uint32_t n = static_cast<uint32_t>(out.size());
    if (dst) {
        uint32_t cap = plen ? c.emu.R32(plen) : 0;
        n = std::min(n, cap);
    } else {
        dst = GuestMalloc(c.emu, n ? n : 1);
        if (!dst) return 1;
        c.emu.W32(pdst, dst);
    }
    std::memcpy(c.emu.Host(dst), out.data(), n);
    if (plen) c.emu.W32(plen, n);
    LOGD("comp", "s3eCompressionDecomp(algo %u -> %d): %u -> %u bytes", algo, a, src_len, n);
    return 0;
}

}  // namespace s3e
