// SPDX-License-Identifier: GPL-2.0-or-later
// s3eConfig: reads app.icf (+ s3e.icf defaults). Conditional blocks are evaluated as the device the
// game shipped for: {OS=ANDROID} true, {ID=...} (specific phone models) false, {} resets.
#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>

#include "config.h"
#include "emu.h"
#include "host.h"
#include "log.h"

namespace s3e {

namespace {
std::map<std::string, std::string> g_values;  // "section/key" lower-case -> value
bool g_loaded = false;

std::string Lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return s;
}
std::string TrimWS(const std::string& s) {
    size_t b = s.find_first_not_of(" \t\r\n"), e = s.find_last_not_of(" \t\r\n");
    return b == std::string::npos ? "" : s.substr(b, e - b + 1);
}

bool EvalCondition(const std::string& cond) {
    // cond is the text inside {...}
    std::string c = TrimWS(cond);
    if (c.empty()) return true;
    std::string lc = Lower(c);
    if (lc.rfind("os=", 0) == 0) {
        std::string v = lc.substr(3);
        return v.find("android") != std::string::npos;
    }
    if (lc == "id=any" || lc == "class=any") return true;
    return false;  // ID=..., CLASS=... specific devices
}

void ParseIcf(const std::string& text, bool overwrite) {
    std::istringstream in(text);
    std::string line, section = "s3e";
    bool active = true;
    while (std::getline(in, line)) {
        size_t hash = line.find('#');
        if (hash != std::string::npos) line = line.substr(0, hash);
        line = TrimWS(line);
        if (line.empty()) continue;
        if (line.front() == '{') {
            size_t close = line.find('}');
            active = EvalCondition(line.substr(1, close == std::string::npos ? std::string::npos : close - 1));
            continue;
        }
        if (!active) continue;
        if (line.front() == '[') {
            section = Lower(TrimWS(line.substr(1, line.find(']') - 1)));
            continue;
        }
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string key = Lower(TrimWS(line.substr(0, eq)));
        std::string val = TrimWS(line.substr(eq + 1));
        if (val.size() >= 2 && val.front() == '"' && val.back() == '"') val = val.substr(1, val.size() - 2);
        std::string k = section + "/" + key;
        if (overwrite || !g_values.count(k)) g_values[k] = val;
    }
}

bool ReadText(const std::string& path, std::string* out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::ostringstream ss;
    ss << f.rdbuf();
    *out = ss.str();
    return true;
}

void EnsureLoaded() {
    if (g_loaded) return;
    g_loaded = true;
    std::string text;
    const std::string assets = Config().game_dir + "/apk/assets/";
    if (ReadText(assets + "s3e.icf", &text)) ParseIcf(text, true);
    if (ReadText(assets + "app.icf", &text))
        ParseIcf(text, true);
    else
        LOGW("config", "app.icf not found in %s", assets.c_str());
    LOGI("config", "%zu ICF values loaded", g_values.size());
}
}  // namespace

bool ConfigGet(const std::string& section, const std::string& key, std::string* out) {
    EnsureLoaded();
    // [Game] Language picks the language pack: the binary's table (0x4a1b5e7c) has efigs (en, fr_FR, it,
    // de, es_ES; the value in app.icf), all_lang, all_lang+ptBR, pt_BR, latam, latam_fr, euko. The .obb
    // only has en, fr_FR, it, de, es_ES and pt_BR: "latam" shows English, Español and Português/BR, while
    // the all_lang packs crash (zh/ko files missing). --ptbr 1 selects latam.
    if (Config().ptbr && Lower(section) == "game" && Lower(key) == "language") {
        *out = "latam";
        return true;
    }
    auto it = g_values.find(Lower(section) + "/" + Lower(key));
    if (it == g_values.end()) return false;
    *out = it->second;
    return true;
}

int ConfigGetIntOr(const std::string& section, const std::string& key, int def) {
    std::string v;
    if (!ConfigGet(section, key, &v)) return def;
    return static_cast<int>(std::strtol(v.c_str(), nullptr, 0));
}

void ConfigAddEmbedded(const std::string& text) {
    EnsureLoaded();
    ParseIcf(text, false);
}

// s3eResult s3eConfigGetInt(const char* group, const char* name, int* value)
HLE(s3eConfigGetInt) {
    std::string sec = c.emu.Str(c.u(0)), key = c.emu.Str(c.u(1)), v;
    if (!ConfigGet(sec, key, &v)) {
        LOGD("config", "GetInt [%s] %s -> not set", sec.c_str(), key.c_str());
        return 1;
    }
    int32_t n = static_cast<int32_t>(std::strtol(v.c_str(), nullptr, 0));
    if (c.u(2)) c.emu.W32(c.u(2), static_cast<uint32_t>(n));
    LOGD("config", "GetInt [%s] %s -> %d", sec.c_str(), key.c_str(), n);
    return 0;
}

// s3eResult s3eConfigGetString(const char* group, const char* name, char* value) — value holds
// S3E_CONFIG_STRING_MAX (128) bytes.
HLE(s3eConfigGetString) {
    std::string sec = c.emu.Str(c.u(0)), key = c.emu.Str(c.u(1)), v;
    if (!ConfigGet(sec, key, &v)) {
        LOGD("config", "GetString [%s] %s -> not set", sec.c_str(), key.c_str());
        return 1;
    }
    if (c.u(2)) {
        size_t n = std::min<size_t>(v.size(), 127);
        std::memcpy(c.emu.Host(c.u(2)), v.data(), n);
        c.emu.Host(c.u(2))[n] = 0;
    }
    LOGD("config", "GetString [%s] %s -> \"%s\"", sec.c_str(), key.c_str(), v.c_str());
    return 0;
}

}  // namespace s3e
