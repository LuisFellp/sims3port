// SPDX-License-Identifier: GPL-2.0-or-later
// s3eOSReadString extension (s3eExtGetHash 0x9fe3ea45, 16-byte table = 4 function pointers): the OS
// text-entry dialog, used by Create-a-Sim's "Name Your Sim".
//  - Hash -> name: refs/raw/garrulous-moo_iwtrace.txt:41 ("registering extension: s3eOSReadString
//    [0x9fe3ea45]"); size 16 logged from the game (s3eExtGetHash(0x9fe3ea45, size 16)).
//  - Slot 0 = s3eOSReadStringUTF8(prompt, flags): the game's stub at 0x4a188d64 calls table[0] with
//    2 arguments; its only caller (0x4a0b2e54) passes (stack buffer, 0) and feeds the result to strlen,
//    or takes the cancel path when it is NULL. Slots 1-3 (UTF8WithDefault, UCS2, UCS2WithDefault) follow
//    the SDK header order [inferred]; the game never calls them.
#include <string>

#include "emu.h"
#include "host.h"
#include "log.h"

namespace s3e {

namespace {
uint32_t g_result = 0;  // guest buffer holding the last answer (valid until the next call, like the SDK)

uint32_t Answer(Emu& emu, const std::string& s) {
    if (g_result) emu.Free(g_result);
    g_result = emu.AllocString(s);
    return g_result;
}

uint64_t ReadUtf8(Call& c) {
    std::string out;
    std::string title = c.u(0) ? c.emu.Str(c.u(0), 256) : std::string();
    if (!HostReadString(title, "", &out)) return 0;
    return Answer(c.emu, out);
}
uint64_t ReadUtf8Default(Call& c) {
    std::string out;
    std::string title = c.u(0) ? c.emu.Str(c.u(0), 256) : std::string();
    std::string def = c.u(1) ? c.emu.Str(c.u(1), 256) : std::string();
    if (!HostReadString(title, def, &out)) return 0;
    return Answer(c.emu, out);
}
uint64_t Ucs2Unsupported(Call&) {
    LOGW("ext", "s3eOSReadStringUCS2* called: not implemented, returning NULL (cancel)");
    return 0;
}
}  // namespace

bool ExtProvideOsReadString(Emu& emu, uint32_t table, uint32_t size) {
    if (size != 16 || !emu.Valid(table, size)) {
        LOGW("ext", "s3eOSReadString requested with size %u (expected 16)", size);
        return false;
    }
    emu.W32(table + 0, emu.AddHostFunction("s3eOSReadStringUTF8", "pi", ReadUtf8));
    emu.W32(table + 4, emu.AddHostFunction("s3eOSReadStringUTF8WithDefault", "ppi", ReadUtf8Default));
    emu.W32(table + 8, emu.AddHostFunction("s3eOSReadStringUCS2", "pi", Ucs2Unsupported));
    emu.W32(table + 12, emu.AddHostFunction("s3eOSReadStringUCS2WithDefault", "ppi", Ucs2Unsupported));
    LOGI("ext", "s3eOSReadString provided (text entry dialog)");
    return true;
}

}  // namespace s3e
