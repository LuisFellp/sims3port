// SPDX-License-Identifier: GPL-2.0-or-later
// Example hook mod: purchases cost nothing, and the Options screen gets a "+§1000" row.
//
// FUN_4a0c4b24(household, delta) adds delta to the household money at household+0x790 (negative for
// purchases: the shop at 0x4a0b2680 passes -total, the snack payment FUN_4a059524 -10). The hook skips
// negative deltas and passes the rest to the original. Built by CMake next to mod.json.
#include <cstdio>

#include "s3e_mod_api.h"

namespace {
constexpr uint32_t kMoneyAdd = 0x4a0c4b24;
uint32_t g_original = 0;
uint32_t g_household = 0;  // last household seen, for the Options row

uint32_t MoneyAddHook(const S3eModApi* api, void*) {
    const uint32_t household = api->reg(0);
    const int32_t delta = static_cast<int32_t>(api->reg(1));
    g_household = household;
    char msg[128];
    if (delta < 0) {
        std::snprintf(msg, sizeof msg, "compra de %d ignorada (dinheiro continua %d)", -delta,
                      static_cast<int32_t>(api->read32(household + 0x790)));
        api->log(api, msg);
        return 0;
    }
    const uint32_t args[2] = {household, static_cast<uint32_t>(delta)};
    return api->call(g_original, args, 2);
}

void GiveMoney(const S3eModApi* api, void*) {
    if (!g_household) {
        api->log(api, "+1000: nenhuma casa vista ainda (compre algo ou espere o salário)");
        return;
    }
    const uint32_t args[2] = {g_household, 1000};
    api->call(g_original, args, 2);
    char msg[96];
    std::snprintf(msg, sizeof msg, "+1000: dinheiro agora %d", static_cast<int32_t>(api->read32(g_household + 0x790)));
    api->log(api, msg);
}
}  // namespace

extern "C" __declspec(dllexport) int S3eModInit(const S3eModApi* api) {
    if (api->version < S3E_MOD_API_VERSION) return 1;
    if (api->hook(api, kMoneyAdd, MoneyAddHook, nullptr, &g_original) != 0) return 2;
    api->add_option(api, "Mod: +\xc2\xa7" "1000", GiveMoney, nullptr);
    api->log(api, "compras grátis ativas");
    return 0;
}
