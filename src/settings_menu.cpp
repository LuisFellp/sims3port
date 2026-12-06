// SPDX-License-Identifier: GPL-2.0-or-later
// Port settings screen (F10, or the "Port settings" row the port adds to the game's Options menu). Drawn by the port over the frozen last game frame, styled after the game's own dialogs (light
// blue panel, navy border, round back button, pill buttons). Everything is rasterised on the CPU into
// one RGBA image (anti-aliased shapes + GDI text) and drawn with the overlay's quad.
//
// Fullscreen and the frame cap apply at once; the rest (renderer, AA, FSR, Anti-Lag, resolution) needs a
// restart and is marked so. Choices are written to sims3port.ini (comments kept) when the screen closes.
#include "settings_menu.h"

#include <SDL.h>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <string>
#include <tuple>
#include <vector>

#include "host.h"
#include "log.h"
#include "mods.h"
#include "overlay.h"

namespace s3e {
namespace {

// ------------------------------------------------------------------------------------------- text
bool g_pt = [] { return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_PORTUGUESE; }();
const char* T(const char* pt, const char* en) { return g_pt ? pt : en; }

std::wstring Wide(const std::string& s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring w(n > 0 ? n - 1 : 0, L'\0');
    if (n > 1) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, w.data(), n);
    return w;
}

struct TextMask {
    int w = 0, h = 0;
    std::vector<uint8_t> a;  // coverage, top row first
};

// GDI greyscale-antialiased text (white on black -> coverage). Cached by (text, px, weight).
const TextMask& RenderText(const std::string& text, int px, int weight) {
    static std::map<std::tuple<std::string, int, int>, TextMask> cache;
    auto key = std::make_tuple(text, px, weight);
    if (auto it = cache.find(key); it != cache.end()) return it->second;
    if (cache.size() > 400) cache.clear();
    TextMask& m = cache[key];
    std::wstring w = Wide(text);
    HDC dc = CreateCompatibleDC(nullptr);
    HFONT font = CreateFontW(-px, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS,
                             CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    HGDIOBJ old_font = SelectObject(dc, font);
    SIZE sz{};
    GetTextExtentPoint32W(dc, w.c_str(), static_cast<int>(w.size()), &sz);
    m.w = std::max(1, static_cast<int>(sz.cx) + 2);
    m.h = std::max(1, static_cast<int>(sz.cy));
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = m.w;
    bi.bmiHeader.biHeight = -m.h;  // top-down
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    HGDIOBJ old_bmp = SelectObject(dc, bmp);
    std::memset(bits, 0, static_cast<size_t>(m.w) * m.h * 4);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    TextOutW(dc, 1, 0, w.c_str(), static_cast<int>(w.size()));
    GdiFlush();
    m.a.resize(static_cast<size_t>(m.w) * m.h);
    const uint8_t* p = static_cast<const uint8_t*>(bits);
    for (size_t i = 0; i < m.a.size(); ++i) m.a[i] = std::max({p[i * 4], p[i * 4 + 1], p[i * 4 + 2]});
    SelectObject(dc, old_bmp);
    SelectObject(dc, old_font);
    DeleteObject(bmp);
    DeleteObject(font);
    DeleteDC(dc);
    return m;
}

// ----------------------------------------------------------------------------------------- canvas
struct Rgba {
    float r, g, b, a;
};
Rgba Hex(uint32_t rgb, float a = 1.0f) {
    return {((rgb >> 16) & 255) / 255.0f, ((rgb >> 8) & 255) / 255.0f, (rgb & 255) / 255.0f, a};
}
Rgba Mix(Rgba x, Rgba y, float t) {
    return {x.r + (y.r - x.r) * t, x.g + (y.g - x.g) * t, x.b + (y.b - x.b) * t, x.a + (y.a - x.a) * t};
}

struct Canvas {
    int w = 0, h = 0;
    std::vector<float> px;  // straight-alpha RGBA
    void Reset(int W, int H) {
        w = W, h = H;
        px.assign(static_cast<size_t>(w) * h * 4, 0.0f);
    }
    // "over" with coverage
    void Blend(int x, int y, Rgba c, float cov) {
        if (x < 0 || y < 0 || x >= w || y >= h) return;
        float sa = c.a * cov;
        if (sa <= 0.0f) return;
        float* d = &px[(static_cast<size_t>(y) * w + x) * 4];
        float da = d[3], oa = sa + da * (1.0f - sa);
        for (int i = 0; i < 3; ++i) {
            float sc = i == 0 ? c.r : i == 1 ? c.g : c.b;
            d[i] = (sc * sa + d[i] * da * (1.0f - sa)) / oa;
        }
        d[3] = oa;
    }
    void ToBytes(std::vector<uint8_t>* out) const {
        out->resize(px.size());
        for (size_t i = 0; i < px.size(); ++i)
            (*out)[i] = static_cast<uint8_t>(std::clamp(px[i], 0.0f, 1.0f) * 255.0f + 0.5f);
    }
};

float SdRoundRect(float px, float py, float x, float y, float w, float h, float r) {
    float cx = x + w * 0.5f, cy = y + h * 0.5f;
    float qx = std::fabs(px - cx) - (w * 0.5f - r), qy = std::fabs(py - cy) - (h * 0.5f - r);
    float ox = std::max(qx, 0.0f), oy = std::max(qy, 0.0f);
    return std::sqrt(ox * ox + oy * oy) + std::min(std::max(qx, qy), 0.0f) - r;
}

// Rounded rect with a vertical gradient (top -> bottom).
void FillRR(Canvas& cv, float x, float y, float w, float h, float r, Rgba top, Rgba bot) {
    r = std::min({r, w * 0.5f, h * 0.5f});
    int x0 = std::max(0, static_cast<int>(x) - 1), x1 = std::min(cv.w, static_cast<int>(x + w) + 2);
    int y0 = std::max(0, static_cast<int>(y) - 1), y1 = std::min(cv.h, static_cast<int>(y + h) + 2);
    for (int j = y0; j < y1; ++j) {
        float t = std::clamp((j + 0.5f - y) / std::max(h, 1.0f), 0.0f, 1.0f);
        Rgba c = Mix(top, bot, t);
        for (int i = x0; i < x1; ++i) {
            float d = SdRoundRect(i + 0.5f, j + 0.5f, x, y, w, h, r);
            float cov = std::clamp(0.5f - d, 0.0f, 1.0f);
            if (cov > 0.0f) cv.Blend(i, j, c, cov);
        }
    }
}
void FillCircle(Canvas& cv, float cx, float cy, float r, Rgba top, Rgba bot) {
    FillRR(cv, cx - r, cy - r, 2 * r, 2 * r, r, top, bot);
}

// Thick segment with round caps.
void Line(Canvas& cv, float ax, float ay, float bx, float by, float th, Rgba c) {
    float hw = th * 0.5f;
    int x0 = std::max(0, static_cast<int>(std::min(ax, bx) - hw) - 1);
    int x1 = std::min(cv.w, static_cast<int>(std::max(ax, bx) + hw) + 2);
    int y0 = std::max(0, static_cast<int>(std::min(ay, by) - hw) - 1);
    int y1 = std::min(cv.h, static_cast<int>(std::max(ay, by) + hw) + 2);
    float dx = bx - ax, dy = by - ay, len2 = std::max(dx * dx + dy * dy, 1e-6f);
    for (int j = y0; j < y1; ++j)
        for (int i = x0; i < x1; ++i) {
            float px = i + 0.5f - ax, py = j + 0.5f - ay;
            float t = std::clamp((px * dx + py * dy) / len2, 0.0f, 1.0f);
            float ex = px - dx * t, ey = py - dy * t;
            float cov = std::clamp(hw - std::sqrt(ex * ex + ey * ey) + 0.5f, 0.0f, 1.0f);
            if (cov > 0.0f) cv.Blend(i, j, c, cov);
        }
}

enum class Align { kLeft, kCenter, kRight };
// Draws text with its vertical centre at cy. Returns the width.
int Text(Canvas& cv, const std::string& s, float x, float cy, int px, int weight, Rgba c, Align al = Align::kLeft,
         bool shadow = false) {
    const TextMask& m = RenderText(s, px, weight);
    int ox = static_cast<int>(al == Align::kLeft ? x : al == Align::kCenter ? x - m.w * 0.5f : x - m.w);
    int oy = static_cast<int>(cy - m.h * 0.5f);
    if (shadow) {
        Rgba sc{0, 0, 0, 0.35f * c.a};
        for (int j = 0; j < m.h; ++j)
            for (int i = 0; i < m.w; ++i)
                if (uint8_t a = m.a[static_cast<size_t>(j) * m.w + i]) cv.Blend(ox + i + 1, oy + j + 2, sc, a / 255.0f);
    }
    for (int j = 0; j < m.h; ++j)
        for (int i = 0; i < m.w; ++i)
            if (uint8_t a = m.a[static_cast<size_t>(j) * m.w + i]) cv.Blend(ox + i, oy + j, c, a / 255.0f);
    return m.w;
}

// ------------------------------------------------------------------------------------------- ini
std::filesystem::path ExeDir() {
    wchar_t buf[MAX_PATH];
    DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    return std::filesystem::path(std::wstring(buf, n)).parent_path();
}
bool HasFile(const char* name) {
    std::error_code ec;
    return std::filesystem::exists(ExeDir() / name, ec);
}

// Sets "key = value": replaces the active line, else the commented template line (";key = ..."), else
// appends. Other lines (comments) are kept byte for byte, line endings included.
bool IniSet(const std::string& path, const std::string& key, const std::string& value) {
    std::string s;
    if (FILE* f = _wfopen(Wide(path).c_str(), L"rb")) {
        char buf[4096];
        size_t n;
        while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) s.append(buf, n);
        std::fclose(f);
    }
    const std::string nl = s.find("\r\n") != std::string::npos || s.empty() ? "\r\n" : "\n";
    std::vector<std::string> lines;
    for (size_t p = 0; p < s.size();) {
        size_t e = s.find('\n', p);
        if (e == std::string::npos) e = s.size() - 1;
        lines.push_back(s.substr(p, e - p + 1));
        p = e + 1;
    }
    auto key_of = [](const std::string& l, bool* commented) {
        size_t i = l.find_first_not_of(" \t");
        *commented = false;
        if (i != std::string::npos && l[i] == ';') {
            *commented = true;
            ++i;
            if (i < l.size() && (l[i] == ' ' || l[i] == '\t')) return std::string();  // prose comment
        }
        size_t eq = l.find('=', i == std::string::npos ? 0 : i);
        if (i == std::string::npos || eq == std::string::npos) return std::string();
        std::string k = l.substr(i, eq - i);
        while (!k.empty() && (k.back() == ' ' || k.back() == '\t')) k.pop_back();
        for (char& c : k) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return k;
    };
    const std::string line = key + " = " + value + nl;
    int active = -1, templ = -1;
    for (int i = 0; i < static_cast<int>(lines.size()); ++i) {
        bool commented;
        if (key_of(lines[i], &commented) != key) continue;
        if (!commented && active < 0) active = i;
        if (commented && templ < 0) templ = i;
    }
    if (active >= 0) lines[active] = line;
    else if (templ >= 0) lines[templ] = line;
    else {
        if (!lines.empty() && lines.back().back() != '\n') lines.back() += nl;
        lines.push_back(line);
    }
    std::string out;
    for (auto& l : lines) out += l;
    FILE* f = _wfopen(Wide(path).c_str(), L"wb");
    if (!f) return false;
    bool ok = std::fwrite(out.data(), 1, out.size(), f) == out.size();
    ok = std::fclose(f) == 0 && ok;
    return ok;
}

// ------------------------------------------------------------------------------------------ model
struct Choice {
    std::string value, label;
};
struct Item {
    std::string key;        // ini key
    std::string label;
    std::vector<Choice> choices;
    int sel = 0;            // shown choice
    int opened = 0;         // choice when the screen opened (write the ini only if changed)
    int running = 0;        // what the running game uses (restart items: differs -> "on restart")
    bool live = false;      // applies at once
    bool boolean = false;
    std::string disabled;   // reason, empty = enabled
    // Mods page
    std::string note;       // line under the label (version/author, conflicts, errors)
    int note_kind = 0;      // 0 muted, 1 warning (orange), 2 error (red)
    bool movable = false;   // up/down arrows (load order)
    bool link = false;      // opens the Mods page
    int mod = -1;           // index in ModsList()
};

std::vector<Item> g_items;
std::vector<Item> g_settings_items;  // kept while the Mods page is shown
int g_page = 0;                      // 0 settings, 1 mods
bool g_mods_dirty = false;
int g_focus = 0;            // keyboard focus row
int g_hover = -1;           // row under the mouse (-2 = back button, -3 = OK button)
bool g_dirty = true;
std::string g_save_error;
Canvas g_cv;
std::vector<uint8_t> g_img;
unsigned g_tex = 0;

int IndexOf(const Item& it, const std::string& v) {
    for (int i = 0; i < static_cast<int>(it.choices.size()); ++i)
        if (it.choices[i].value == v) return i;
    return -1;
}
Item* Find(const std::string& key) {
    for (auto& it : g_items)
        if (it.key == key) return &it;
    return nullptr;
}
const std::string& Value(const std::string& key) {
    static const std::string none;
    Item* it = Find(key);
    return it ? it->choices[it->sel].value : none;
}
std::string EnvOr(const char* env, const std::string& def) {
    const char* e = SDL_getenv(env);
    return e && *e ? std::string(e) : def;
}

void UpdateEnabled() {
    const bool angle = HasFile("libGLESv2.dll");
    const bool ffx = HasFile("amd_fidelityfx_loader_vk.dll") && HasFile("amd_fidelityfx_upscaler_vk.dll");
    const bool vk = Value("renderer") == "vulkan";
    for (auto& it : g_items) {
        it.disabled.clear();
        if (it.key == "renderer" && !angle) it.disabled = T("DLLs do ANGLE ausentes", "ANGLE DLLs missing");
        if (it.key == "fsr") {
            if (!vk) it.disabled = T("precisa do renderizador Vulkan", "needs the Vulkan renderer");
            else if (!ffx) it.disabled = T("DLLs da AMD ausentes (veja o LEIA-ME)", "AMD DLLs missing (see the readme)");
        }
        if (it.key == "antilag" && !vk) it.disabled = T("precisa do renderizador Vulkan", "needs the Vulkan renderer");
    }
    // After the FSR row's own state is known: FSR on replaces the AA modes.
    if (Item* aa = Find("aa")) {
        Item* fsr = Find("fsr");
        aa->disabled = (vk && fsr && fsr->disabled.empty() && Value("fsr") != "0")
                           ? T("o FSR já cuida do anti-aliasing", "FSR already does the anti-aliasing")
                           : "";
    }
}

void BuildModel() {
    g_items.clear();
    const HostConfig& cfg = Config();
    auto yes_no = [](Item& it) {
        it.boolean = true;
        it.choices = {{"0", T("Desligado", "Off")}, {"1", T("Ligado", "On")}};
    };
    {
        Item it;
        it.key = "fullscreen";
        it.label = T("Tela cheia", "Fullscreen");
        yes_no(it);
        it.live = true;
        it.running = HostIsFullscreen() ? 1 : 0;
        g_items.push_back(it);
    }
    {
        Item it;
        it.key = "fps";
        it.label = T("Limite de quadros", "Frame cap");
        it.live = true;
        it.choices = {{"60", "60 FPS"}, {"120", "120 FPS"}, {"144", "144 FPS"},
                      {"0", T("Sem limite (vsync)", "Uncapped (vsync)")}};
        std::string cur = std::to_string(HostFpsCap());
        if (IndexOf(it, cur) < 0) it.choices.insert(it.choices.begin(), {cur, cur + " FPS"});
        it.running = IndexOf(it, cur);
        g_items.push_back(it);
    }
    {
        Item it;
        it.key = "size";
        it.label = T("Resolução do jogo", "Game resolution");
        SDL_DisplayMode dm{};
        std::string native = T("Nativa do monitor", "Monitor native");
        if (SDL_GetDesktopDisplayMode(0, &dm) == 0)
            native += " (" + std::to_string(dm.w) + "×" + std::to_string(dm.h) + ")";
        it.choices = {{"1280x720", T("1280×720 (padrão)", "1280×720 (default)")}, {"native", native}};
        std::string cur = cfg.native_size ? "native" : std::to_string(cfg.width) + "x" + std::to_string(cfg.height);
        if (IndexOf(it, cur) < 0)
            it.choices.insert(it.choices.begin() + 1, {cur, std::to_string(cfg.width) + "×" + std::to_string(cfg.height)});
        it.running = IndexOf(it, cur);
        g_items.push_back(it);
    }
    {
        Item it;
        it.key = "renderer";
        it.label = T("Renderizador", "Renderer");
        it.choices = {{"gl", T("OpenGL (driver)", "OpenGL (driver)")}, {"vulkan", "Vulkan"}, {"d3d11", "Direct3D 11"}};
        it.running = std::max(0, IndexOf(it, EnvOr("S3E_RENDERER", cfg.renderer)));
        g_items.push_back(it);
    }
    {
        Item it;
        it.key = "aa";
        it.label = "Anti-aliasing";
        it.choices = {{"off", T("Desligado", "Off")}, {"msaa2", "MSAA 2×"}, {"msaa4", "MSAA 4×"},
                      {"msaa8", "MSAA 8×"}, {"ssaa2", "SSAA 2×"}, {"ssaa4", "SSAA 4×"}};
        it.running = std::max(0, IndexOf(it, EnvOr("S3E_AA", cfg.aa)));
        g_items.push_back(it);
    }
    {
        Item it;
        it.key = "fsr";
        it.label = "AMD FSR";
        it.choices = {{"0", T("Desligado", "Off")}, {"1", "FSR 3.1"}, {"4", T("FSR 4 (placas RDNA 4)", "FSR 4 (RDNA 4 cards)")}};
        it.running = std::max(0, IndexOf(it, EnvOr("S3E_FSR", cfg.fsr4 ? "4" : cfg.fsr ? "1" : "0")));
        g_items.push_back(it);
    }
    {
        Item it;
        it.key = "antilag";
        it.label = "AMD Anti-Lag 2";
        yes_no(it);
        it.running = EnvOr("S3E_ANTILAG", cfg.antilag ? "1" : "0") == "1" ? 1 : 0;
        g_items.push_back(it);
    }
    {
        Item it;
        it.key = "ptbr";
        it.label = T("Português no menu de idiomas", "Portuguese in the Language menu");
        yes_no(it);
        it.running = cfg.ptbr ? 1 : 0;
        g_items.push_back(it);
    }
    {
        Item it;
        it.key = "pawnshop";
        it.label = T("Loja de Penhores aberta", "Pawn Shop open");
        yes_no(it);
        it.running = cfg.pawnshop ? 1 : 0;
        g_items.push_back(it);
    }
    for (auto& it : g_items) it.sel = it.opened = it.running;
    {
        Item it;
        it.key = "_mods";
        it.label = "Mods";
        it.link = true;
        int on = 0;
        for (const ModInfo& m : ModsList()) on += m.enabled && !m.builtin;
        it.choices = {{"", std::to_string(on) + T(" ligado(s)  \xe2\x80\xba", " enabled  \xe2\x80\xba")}};
        int problems = 0;
        for (const ModInfo& m : ModsList()) problems += !m.errors.empty() || !m.conflicts.empty();
        if (problems) {
            it.note = std::to_string(problems) + T(" mod(s) com conflito ou erro", " mod(s) with conflicts or errors");
            it.note_kind = 1;
        }
        g_items.push_back(it);
    }
    UpdateEnabled();
}

void BuildModsModel() {
    g_items.clear();
    auto& mods = ModsList();
    for (int i = 0; i < static_cast<int>(mods.size()); ++i) {
        const ModInfo& m = mods[i];
        Item it;
        it.key = "mod:" + m.id;
        it.label = std::to_string(i + 1) + ". " + m.name;
        it.boolean = true;
        it.choices = {{"0", T("Desligado", "Off")}, {"1", T("Ligado", "On")}};
        it.sel = m.enabled ? 1 : 0;
        it.running = m.active ? 1 : 0;
        it.opened = it.sel;
        it.movable = true;
        it.mod = i;
        if (!m.errors.empty()) {
            it.note = T("erro: ", "error: ") + m.errors.front();
            it.note_kind = 2;
        } else if (!m.conflicts.empty()) {
            it.note = T("conflito: ", "conflict: ") + m.conflicts.front();
            it.note_kind = 1;
        } else {
            it.note = (m.builtin ? std::string(T("embutido no port", "built into the port")) : m.version.empty() ? m.id : "v" + m.version) +
                      (m.author.empty() || m.builtin ? "" : "  \xc2\xb7  " + m.author) +
                      (m.description.empty() ? "" : "  \xc2\xb7  " + m.description);
        }
        g_items.push_back(it);
    }
}

void OpenModsPage() {
    g_settings_items = g_items;
    g_page = 1;
    BuildModsModel();
    g_focus = 0;
    g_hover = -1;
    g_dirty = true;
    LOGI("settings", "mods page opened (%zu mod(s))", ModsList().size());
}
void CloseModsPage() {
    g_items = g_settings_items;
    g_page = 0;
    for (int i = 0; i < static_cast<int>(g_items.size()); ++i)
        if (g_items[i].link) g_focus = i;
    g_hover = -1;
    g_dirty = true;
}
void MoveMod(int row, int dir) {
    if (g_page != 1 || row < 0 || row >= static_cast<int>(g_items.size())) return;
    const int to = row + dir;
    if (to < 0 || to >= static_cast<int>(g_items.size())) return;
    ModsMove(row, dir);
    g_mods_dirty = true;
    BuildModsModel();
    g_focus = to;
    g_dirty = true;
}

void Apply(Item& it) {
    if (it.key == "fullscreen" && (it.sel == 1) != HostIsFullscreen()) HostToggleFullscreen();
    if (it.key == "fps") HostSetFpsCap(std::atoi(it.choices[it.sel].value.c_str()));
}

void Step(int row, int dir) {
    if (row < 0 || row >= static_cast<int>(g_items.size())) return;
    Item& it = g_items[row];
    if (!it.disabled.empty()) return;
    if (it.link) {
        OpenModsPage();
        return;
    }
    if (it.mod >= 0) {
        it.sel = it.sel ? 0 : 1;
        ModsList()[it.mod].enabled = it.sel == 1;
        g_mods_dirty = true;
        g_dirty = true;
        return;
    }
    int n = static_cast<int>(it.choices.size());
    it.sel = ((it.sel + dir) % n + n) % n;
    if (it.live) Apply(it);
    UpdateEnabled();
    g_dirty = true;
}

// ------------------------------------------------------------------------------------------ layout
// Logical 1280x720 units, scaled to the drawable (like the game's letterboxed surface).
struct Layout {
    float s = 1, ox = 0, oy = 0;
    float X(float v) const { return ox + v * s; }
    float Y(float v) const { return oy + v * s; }
    float S(float v) const { return v * s; }
};
Layout g_lay;
constexpr float kPanelX = 250, kPanelW = 780, kRowH = 60, kHeadH = 92, kFootH = 84;
float PanelH() { return kHeadH + kRowH * static_cast<float>(g_items.size()) + kFootH; }
// Logical height: 720, or taller when the rows do not fit (then everything is scaled down to fit the
// window; the back/OK buttons stick out 18 units, hence the margin).
float LogicalH() { return std::max(720.0f, PanelH() + 60); }
float PanelY() { return (LogicalH() - PanelH()) * 0.5f; }
float RowY(int i) { return PanelY() + kHeadH + kRowH * static_cast<float>(i); }
// value pill
constexpr float kPillH = 44;
float PillW() { return g_page == 1 ? 200.0f : 330.0f; }
float PillX() { return kPanelX + kPanelW - 46 - PillW(); }

void ComputeLayout(int dw, int dh) {
    g_lay.s = std::min(dw / 1280.0f, dh / LogicalH());
    g_lay.ox = (dw - 1280 * g_lay.s) * 0.5f;
    g_lay.oy = (dh - LogicalH() * g_lay.s) * 0.5f;
}

// Logical hit test. Returns row, -2 back, -3 OK, -1 none; *side = -1 left half of the pill, +1 right.
int Hit(float lx, float ly, int* side) {
    *side = 0;
    float py = PanelY();
    float bx = kPanelX + 18, by = py + 18;
    if ((lx - bx) * (lx - bx) + (ly - by) * (ly - by) <= 40 * 40) return -2;
    float kx = kPanelX + kPanelW - 18, ky = py + PanelH() - 18;
    if ((lx - kx) * (lx - kx) + (ly - ky) * (ly - ky) <= 40 * 40) return -3;
    for (int i = 0; i < static_cast<int>(g_items.size()); ++i) {
        float y = RowY(i);
        if (ly >= y && ly < y + kRowH && lx >= kPanelX + 30 && lx <= kPanelX + kPanelW - 30) {
            float px = PillX();
            if (lx >= px && lx <= px + PillW()) *side = lx < px + PillW() * 0.5f ? -1 : 1;
            if (g_items[i].movable && lx >= px - 104 && lx < px - 60) *side = -2;  // move up
            if (g_items[i].movable && lx >= px - 56 && lx < px - 12) *side = 2;    // move down
            return i;
        }
    }
    return -1;
}

// Game palette (sampled from the game's dialogs).
const Rgba kNavy = Hex(0x1d2c6b), kNavyDark = Hex(0x111a46), kNavyLight = Hex(0x34509e);
const Rgba kInkMuted = Hex(0x5a6f9a);
const Rgba kGreen = Hex(0x48b41e), kGreenDark = Hex(0x2d7d10);
const Rgba kGrey = Hex(0x8d9aa8);
const Rgba kOrange = Hex(0xc0600a);

void DrawCheck(Canvas& cv, float cx, float cy, float r, Rgba c) {
    const Layout& L = g_lay;
    Line(cv, L.X(cx - r * 0.75f), L.Y(cy), L.X(cx - r * 0.2f), L.Y(cy + r * 0.55f), L.S(r * 0.42f), c);
    Line(cv, L.X(cx - r * 0.2f), L.Y(cy + r * 0.55f), L.X(cx + r * 0.85f), L.Y(cy - r * 0.65f), L.S(r * 0.42f), c);
}
void DrawCross(Canvas& cv, float cx, float cy, float r, Rgba c) {
    const Layout& L = g_lay;
    Line(cv, L.X(cx - r * 0.6f), L.Y(cy - r * 0.6f), L.X(cx + r * 0.6f), L.Y(cy + r * 0.6f), L.S(r * 0.38f), c);
    Line(cv, L.X(cx - r * 0.6f), L.Y(cy + r * 0.6f), L.X(cx + r * 0.6f), L.Y(cy - r * 0.6f), L.S(r * 0.38f), c);
}
void DrawChevron(Canvas& cv, float cx, float cy, float r, int dir, Rgba c) {
    const Layout& L = g_lay;
    float tip = cx + dir * r * 0.45f, back = cx - dir * r * 0.45f;
    Line(cv, L.X(back), L.Y(cy - r), L.X(tip), L.Y(cy), L.S(r * 0.42f), c);
    Line(cv, L.X(tip), L.Y(cy), L.X(back), L.Y(cy + r), L.S(r * 0.42f), c);
}

// Round navy button with a white ring (the game's back / X buttons).
void RoundButton(Canvas& cv, float cx, float cy, float r, bool hot, Rgba top, Rgba bot) {
    const Layout& L = g_lay;
    FillCircle(cv, L.X(cx), L.Y(cy + 3), L.S(r + 1), Hex(0x000000, 0.25f), Hex(0x000000, 0.25f));
    FillCircle(cv, L.X(cx), L.Y(cy), L.S(r), Hex(0xffffff), Hex(0xc9dbea));
    FillCircle(cv, L.X(cx), L.Y(cy), L.S(r - 5), hot ? Mix(top, Hex(0xffffff), 0.18f) : top, bot);
    FillRR(cv, L.X(cx - (r - 9)), L.Y(cy - (r - 8)), L.S(2 * (r - 9)), L.S(r - 8), L.S(r - 9), Hex(0xffffff, 0.35f),
           Hex(0xffffff, 0.0f));
}

void Render(int dw, int dh) {
    ComputeLayout(dw, dh);
    const Layout& L = g_lay;
    g_cv.Reset(dw, dh);
    Canvas& cv = g_cv;
    // dim the game
    for (size_t i = 0; i < cv.px.size(); i += 4) cv.px[i + 3] = 0.45f;

    const float px = kPanelX, pw = kPanelW, py = PanelY(), ph = PanelH();
    // shadow, navy frame, light-blue body, gloss
    FillRR(cv, L.X(px + 4), L.Y(py + 10), L.S(pw), L.S(ph), L.S(36), Hex(0x000000, 0.35f), Hex(0x000000, 0.35f));
    FillRR(cv, L.X(px), L.Y(py), L.S(pw), L.S(ph), L.S(36), kNavyLight, kNavyDark);
    FillRR(cv, L.X(px + 8), L.Y(py + 8), L.S(pw - 16), L.S(ph - 16), L.S(29), Hex(0xe8f6fe), Hex(0x9cc6e8));
    FillRR(cv, L.X(px + 14), L.Y(py + 12), L.S(pw - 28), L.S(ph * 0.42f), L.S(26), Hex(0xffffff, 0.45f),
           Hex(0xffffff, 0.0f));

    // title band
    const float tx = px + 80, tw = pw - 160, ty = py + 24, th = 48;
    FillRR(cv, L.X(tx), L.Y(ty), L.S(tw), L.S(th), L.S(14), Hex(0x8fbde4), Hex(0x6b9fd0));
    FillRR(cv, L.X(tx + 2), L.Y(ty + 2), L.S(tw - 4), L.S(th - 4), L.S(12), Hex(0xfafdff), Hex(0xc4e2f6));
    Text(cv, g_page == 1 ? T("Mods (ordem de carga)", "Mods (load order)") : T("Configurações do port", "Port settings"), L.X(px + pw / 2), L.Y(ty + th / 2), static_cast<int>(L.S(27)),
         FW_BOLD, kNavy, Align::kCenter);

    // list well
    const float ly = py + kHeadH - 6, lh = kRowH * static_cast<float>(g_items.size()) + 12;
    FillRR(cv, L.X(px + 30), L.Y(ly), L.S(pw - 60), L.S(lh), L.S(18), Hex(0x7fb0d8), Hex(0x7fb0d8));
    FillRR(cv, L.X(px + 32), L.Y(ly + 2), L.S(pw - 64), L.S(lh - 4), L.S(16), Hex(0xf7fcff), Hex(0xd9edf9));

    for (int i = 0; i < static_cast<int>(g_items.size()); ++i) {
        const Item& it = g_items[i];
        const float y = RowY(i), cy = y + kRowH / 2;
        const bool off = !it.disabled.empty();
        const bool hot = !off && (g_hover == i || g_focus == i);
        if (i > 0)
            FillRR(cv, L.X(px + 56), L.Y(y), L.S(pw - 112), std::max(1.0f, L.S(1.5f)), 0, Hex(0xa9cbe6), Hex(0xa9cbe6));
        if (hot)
            FillRR(cv, L.X(px + 38), L.Y(y + 4), L.S(pw - 76), L.S(kRowH - 8), L.S(12), Hex(0xffffff, 0.75f),
                   Hex(0xd7f0ff, 0.75f));
        const float a = off ? 0.42f : 1.0f;
        // label + note under it
        std::string note = it.disabled;
        Rgba note_c = kInkMuted;
        if (note.empty() && !it.note.empty()) {
            note = it.note;
            note_c = it.note_kind == 2 ? Hex(0xb3261e) : it.note_kind == 1 ? kOrange : kInkMuted;
        }
        if (note.empty() || (it.mod >= 0 && it.note_kind == 0)) {
            if (!it.live && !it.link && it.sel != it.running) {
                note = T("vale quando abrir o jogo de novo", "applies the next time you start the game");
                note_c = kOrange;
            }
        }
        // long notes (mod descriptions, conflicts) are cut to the space left of the arrows/pill
        {
            const float room = L.S(PillX() - (it.movable ? 112 : 16) - (px + 62));
            const int npx = static_cast<int>(L.S(15));
            if (!note.empty() && RenderText(note, npx, FW_SEMIBOLD).w > room) {
                while (note.size() > 4 && RenderText(note + "\xe2\x80\xa6", npx, FW_SEMIBOLD).w > room) {
                    while (!note.empty() && (static_cast<unsigned char>(note.back()) & 0xc0) == 0x80) note.pop_back();
                    if (!note.empty()) note.pop_back();  // lead byte of the last UTF-8 character
                }
                note += "\xe2\x80\xa6";
            }
        }
        Rgba lab = kNavy;
        lab.a = a;
        std::string label_text = it.label;
        if (it.movable) {
            const float room = L.S(PillX() - 112 - (px + 62));
            const int lpx = static_cast<int>(L.S(23));
            if (RenderText(label_text, lpx, FW_BOLD).w > room) {
                while (label_text.size() > 4 && RenderText(label_text + "â¦", lpx, FW_BOLD).w > room) {
                    while (!label_text.empty() && (static_cast<unsigned char>(label_text.back()) & 0xc0) == 0x80) label_text.pop_back();
                    if (!label_text.empty()) label_text.pop_back();
                }
                label_text += "â¦";
            }
        }
        if (note.empty()) {
            Text(cv, label_text, L.X(px + 62), L.Y(cy), static_cast<int>(L.S(23)), FW_BOLD, lab);
        } else {
            Text(cv, label_text, L.X(px + 62), L.Y(cy - 9), static_cast<int>(L.S(23)), FW_BOLD, lab);
            note_c.a = off ? 0.8f : 1.0f;
            Text(cv, note, L.X(px + 62), L.Y(cy + 14), static_cast<int>(L.S(15)), FW_SEMIBOLD, note_c);
        }
        // load-order arrows (Mods page)
        if (it.movable) {
            const float ax = PillX() - 82, bx2 = PillX() - 34;
            Rgba ac = hot ? kNavy : kInkMuted;
            Rgba up = ac, dn = ac;
            if (i == 0) up.a = 0.25f;
            if (i + 1 == static_cast<int>(g_items.size())) dn.a = 0.25f;
            Line(cv, L.X(ax - 9), L.Y(cy + 5), L.X(ax), L.Y(cy - 5), L.S(4), up);
            Line(cv, L.X(ax), L.Y(cy - 5), L.X(ax + 9), L.Y(cy + 5), L.S(4), up);
            Line(cv, L.X(bx2 - 9), L.Y(cy - 5), L.X(bx2), L.Y(cy + 5), L.S(4), dn);
            Line(cv, L.X(bx2), L.Y(cy + 5), L.X(bx2 + 9), L.Y(cy - 5), L.S(4), dn);
        }
        // value pill
        const float bx = PillX(), by = cy - kPillH / 2;
        Rgba rim = off ? Hex(0xa9bccd, 0.6f) : hot ? Hex(0x4d86c4) : Hex(0x7aaad3);
        FillRR(cv, L.X(bx), L.Y(by + 2), L.S(PillW()), L.S(kPillH), L.S(kPillH / 2), Hex(0x000000, 0.12f * a),
               Hex(0x000000, 0.12f * a));
        FillRR(cv, L.X(bx), L.Y(by), L.S(PillW()), L.S(kPillH), L.S(kPillH / 2), rim, rim);
        FillRR(cv, L.X(bx + 2), L.Y(by + 2), L.S(PillW() - 4), L.S(kPillH - 4), L.S(kPillH / 2 - 2),
               Hex(0xffffff, a), Hex(0xc9e6f8, a));
        Rgba ink = kNavy;
        ink.a = a;
        const std::string& label = it.choices[it.sel].label;
        if (it.boolean) {
            const bool on = it.sel == 1;
            Rgba xc = on ? kGrey : Hex(0xd23b2a), vc = on ? kGreen : kGrey;
            xc.a *= on ? 0.55f * a : a;
            vc.a *= on ? a : 0.55f * a;
            DrawCross(cv, bx + 30, cy, 11, xc);
            DrawCheck(cv, bx + PillW() - 32, cy, 13, vc);
        } else {
            Rgba ch = hot ? kNavy : kInkMuted;
            ch.a = a;
            if (!it.link) DrawChevron(cv, bx + 24, cy, 9, -1, ch);
            DrawChevron(cv, bx + PillW() - 24, cy, 9, 1, ch);
        }
        // shrink long values (e.g. "Monitor native (2560x1440)") to fit between the icons
        int fpx = static_cast<int>(L.S(20));
        while (fpx > 8 && RenderText(label, fpx, FW_BOLD).w > L.S(PillW() - (it.link ? 40 : 96))) --fpx;
        Text(cv, label, L.X(bx + PillW() / 2), L.Y(cy), fpx, FW_BOLD, ink, Align::kCenter);
    }

    // footer
    const float fy = py + ph - kFootH / 2 + 6;
    std::string hint = !g_save_error.empty() ? g_save_error
                       : g_page == 1
                           ? T("Botão liga/desliga  ·  ordem: setas ou PgUp/PgDn  ·  vale ao abrir o jogo de novo",
                               "Button turns on/off  ·  order: arrows or PgUp/PgDn  ·  applies on the next start")
                           : T("Clique nos valores ou use as setas  ·  Esc ou F10 fecha e salva no sims3port.ini",
                               "Click the values or use the arrow keys  ·  Esc or F10 closes and saves to sims3port.ini");
    Text(cv, hint, L.X(px + pw / 2), L.Y(fy), static_cast<int>(L.S(15)), FW_SEMIBOLD,
         g_save_error.empty() ? kNavy : Hex(0xb3261e), Align::kCenter);

    // back button (top-left) and OK (bottom-right), overlapping the frame like the game's
    {
        const float cx = px + 18, cy = py + 18, r = 36;
        RoundButton(cv, cx, cy, r, g_hover == -2, Hex(0x3b5bb0), kNavyDark);
        Line(cv, L.X(cx - 14), L.Y(cy), L.X(cx + 14), L.Y(cy), L.S(7), Hex(0xffffff));
        Line(cv, L.X(cx - 14), L.Y(cy), L.X(cx - 3), L.Y(cy - 11), L.S(7), Hex(0xffffff));
        Line(cv, L.X(cx - 14), L.Y(cy), L.X(cx - 3), L.Y(cy + 11), L.S(7), Hex(0xffffff));
    }
    {
        const float cx = px + pw - 18, cy = py + ph - 18, r = 36;
        RoundButton(cv, cx, cy, r, g_hover == -3, Hex(0x6fd13c), kGreenDark);
        DrawCheck(cv, cx, cy, 15, Hex(0xffffff));
    }
    cv.ToBytes(&g_img);
}

// ------------------------------------------------------------------------------------------- open
bool g_open_request = false;

void WindowToDrawable(int wx, int wy, float* dx, float* dy) {
    SDL_Window* w = HostWindow();
    int ww = 1, wh = 1, dw = 1, dh = 1;
    if (w) {
        SDL_GetWindowSize(w, &ww, &wh);
        SDL_GL_GetDrawableSize(w, &dw, &dh);
    }
    *dx = wx * static_cast<float>(dw) / std::max(ww, 1);
    *dy = wy * static_cast<float>(dh) / std::max(wh, 1);
}

// ----------------------------------------------------------------------------------------- script
// S3E_SETTINGS_SCRIPT="right;down;right;shot:name;esc": one step per frame inside the screen (tests).
std::vector<std::string> g_script;
size_t g_script_pos = 0;

}  // namespace

// ================================================================================================ API
bool SettingsIniSet(const std::string& path, const std::string& key, const std::string& value) {
    return IniSet(path, key, value);
}

bool SettingsKeyEvent(const SDL_Event& ev) {
    if (ev.type == SDL_KEYDOWN && ev.key.keysym.sym == SDLK_F10 && !ev.key.repeat) {
        g_open_request = true;
        return true;
    }
    return false;
}

void SettingsRequestOpen() { g_open_request = true; }

bool SettingsOpenRequested() {
    static long long at = [] {
        const char* e = SDL_getenv("S3E_SETTINGS_AT");  // tests: open at this many ms
        return e ? std::atoll(e) : -1LL;
    }();
    if (at >= 0 && static_cast<long long>(HostMs()) >= at) {
        at = -1;
        g_open_request = true;
    }
    bool r = g_open_request;
    g_open_request = false;
    return r;
}

void SettingsBegin() {
    g_page = 0;
    g_mods_dirty = false;
    BuildModel();
    g_focus = 0;
    g_hover = -1;
    g_dirty = true;
    g_save_error.clear();
    g_script.clear();
    g_script_pos = 0;
    if (const char* e = SDL_getenv("S3E_SETTINGS_SCRIPT")) {
        std::string s = e;
        for (size_t p = 0; p <= s.size();) {
            size_t q = s.find(';', p);
            if (q == std::string::npos) q = s.size();
            if (q > p) g_script.push_back(s.substr(p, q - p));
            p = q + 1;
        }
    }
    LOGI("settings", "settings screen opened");
}

bool SettingsEvent(const SDL_Event& ev) {
    switch (ev.type) {
        case SDL_KEYDOWN: {
            SDL_Keycode k = ev.key.keysym.sym;
            if ((k == SDLK_ESCAPE || k == SDLK_F10) && !ev.key.repeat) return false;
            if (g_page == 1 && k == SDLK_BACKSPACE) {
                CloseModsPage();
                return true;
            }
            if (g_page == 1 && (k == SDLK_PAGEUP || (k == SDLK_UP && (ev.key.keysym.mod & KMOD_SHIFT)))) {
                MoveMod(g_focus, -1);
                return true;
            }
            if (g_page == 1 && (k == SDLK_PAGEDOWN || (k == SDLK_DOWN && (ev.key.keysym.mod & KMOD_SHIFT)))) {
                MoveMod(g_focus, 1);
                return true;
            }
            if (k == SDLK_F11 || (k == SDLK_RETURN && (ev.key.keysym.mod & KMOD_ALT))) {
                if (Item* it = Find("fullscreen")) Step(static_cast<int>(it - g_items.data()), 1);
                return true;
            }
            const int n = static_cast<int>(g_items.size());
            if (k == SDLK_UP) g_focus = (g_focus + n - 1) % n, g_dirty = true;
            if (k == SDLK_DOWN) g_focus = (g_focus + 1) % n, g_dirty = true;
            if (k == SDLK_LEFT) Step(g_focus, -1);
            if (k == SDLK_RIGHT || k == SDLK_RETURN || k == SDLK_SPACE || k == SDLK_KP_ENTER) Step(g_focus, 1);
            return true;
        }
        case SDL_MOUSEMOTION: {
            float dx, dy;
            WindowToDrawable(ev.motion.x, ev.motion.y, &dx, &dy);
            int side, h = Hit((dx - g_lay.ox) / g_lay.s, (dy - g_lay.oy) / g_lay.s, &side);
            if (h != g_hover) g_hover = h, g_dirty = true;
            return true;
        }
        case SDL_MOUSEBUTTONDOWN: {
            if (ev.button.button != SDL_BUTTON_LEFT && ev.button.button != SDL_BUTTON_RIGHT) return true;
            float dx, dy;
            WindowToDrawable(ev.button.x, ev.button.y, &dx, &dy);
            int side, h = Hit((dx - g_lay.ox) / g_lay.s, (dy - g_lay.oy) / g_lay.s, &side);
            if (h == -2 && g_page == 1) {
                CloseModsPage();
                return true;
            }
            if (h == -2 || h == -3) return false;
            if (h >= 0 && (side == -2 || side == 2)) {
                g_focus = h;
                MoveMod(h, side / 2);
                return true;
            }
            if (h >= 0) {
                g_focus = h;
                const bool right_button = ev.button.button == SDL_BUTTON_RIGHT;
                Step(h, (side < 0 || right_button) && !g_items[h].boolean ? -1 : 1);
                g_dirty = true;
            }
            return true;
        }
        case SDL_MOUSEWHEEL: {  // moves the selection like the arrow keys; never changes a value
            const int n = static_cast<int>(g_items.size());
            if (ev.wheel.y > 0) g_focus = (g_focus + n - 1) % n, g_dirty = true;
            if (ev.wheel.y < 0) g_focus = (g_focus + 1) % n, g_dirty = true;
            return true;
        }
        case SDL_WINDOWEVENT:
            g_dirty = true;
            return true;
        default:
            return true;
    }
}

bool SettingsScriptStep(std::string* shot) {
    if (g_script_pos >= g_script.size()) return true;
    const std::string s = g_script[g_script_pos++];
    const int n = static_cast<int>(g_items.size());
    if (s == "esc") return false;
    if (s == "mods") {
        if (g_page == 0)
            for (int i = 0; i < n; ++i)
                if (g_items[i].link) Step(i, 1);
        return true;
    }
    if (s == "back") {
        if (g_page == 1) CloseModsPage();
        return true;
    }
    if (s == "moveup") { MoveMod(g_focus, -1); return true; }
    if (s == "movedown") { MoveMod(g_focus, 1); return true; }
    if (s == "down") g_focus = (g_focus + 1) % n, g_dirty = true;
    else if (s == "up") g_focus = (g_focus + n - 1) % n, g_dirty = true;
    else if (s == "right") Step(g_focus, 1);
    else if (s == "left") Step(g_focus, -1);
    else if (s.rfind("shot:", 0) == 0) *shot = s.substr(5);
    return true;
}

void SettingsDraw(int dw, int dh) {
    static int last_w = 0, last_h = 0;
    const bool upload = g_dirty || dw != last_w || dh != last_h;
    if (upload) {
        Render(dw, dh);
        g_dirty = false;
        last_w = dw, last_h = dh;
    }
    OverlayDrawImage(&g_tex, upload ? &g_img : nullptr, dw, dh, 0, 0, dw, dh);
}

void SettingsEnd() {
    if (g_page == 1) CloseModsPage();
    const std::string& path = Config().ini_path;
    int written = 0;
    if (g_mods_dirty) {
        std::string err;
        if (ModsSaveState(&err)) LOGI("settings", "mods: load order and switches saved to %s/mods.json", ModsDir().c_str());
        else LOGW("settings", "mods: %s", err.c_str());
        // a built-in switched by an ini key (pawn-shop) wrote it; keep the settings row from undoing it
        for (auto& it : g_items)
            for (const ModInfo& m : ModsList())
                if (!m.ini_key.empty() && it.key == m.ini_key) it.opened = it.sel;
    }
    for (const auto& it : g_items) {
        if (it.link) continue;
        if (it.sel == it.opened) continue;
        if (path.empty() || !IniSet(path, it.key, it.choices[it.sel].value)) {
            LOGW("settings", "could not write %s to %s", it.key.c_str(), path.c_str());
            continue;
        }
        ++written;
        LOGI("settings", "%s = %s", it.key.c_str(), it.choices[it.sel].value.c_str());
    }
    LOGI("settings", "settings screen closed (%d change(s) saved to %s)", written, path.c_str());
    g_img.clear();
    g_img.shrink_to_fit();
    g_cv.px.clear();
    g_cv.px.shrink_to_fit();
}

}  // namespace s3e
