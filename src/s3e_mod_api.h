/* SPDX-License-Identifier: GPL-2.0-or-later
 * Hook API for native mods of the Sims 3 port (docs/MODDING.md, "Hooks em C++").
 *
 * A mod folder may name a DLL in mod.json ("hooks": "my_mod.dll"). The port loads it after the game
 * image is mapped and the code patches are applied, then calls its exported
 *
 *     int S3eModInit(const S3eModApi* api);   // 0 = ok, anything else = the mod failed to start
 *
 * Addresses are guest (ARM) addresses of the game image (base 0x4a000000, docs/code/). Guest code runs
 * on one thread; every callback below runs on it, inside the game frame. Keep them short.
 */
#ifndef S3E_MOD_API_H
#define S3E_MOD_API_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define S3E_MOD_API_VERSION 1

typedef struct S3eModApi S3eModApi;

/* Called instead of the hooked guest function. Read its arguments with api->reg(0..3) (more on the
 * stack: api->read32(api->reg(13) + 4*k)). The return value goes to r0. To run the game's own code,
 * call api->call(original, args, n) with the address hook() stored in *original. */
typedef uint32_t (*S3eHookFn)(const S3eModApi* api, void* user);

/* Called when the player taps an Options row added with add_option(). */
typedef void (*S3eOptionFn)(const S3eModApi* api, void* user);

struct S3eModApi {
    uint32_t version;   /* S3E_MOD_API_VERSION */
    const char* mod_id; /* folder name of the calling mod */

    /* Writes one line to the port log and to mods/<id>/mod.log. */
    void (*log)(const S3eModApi* api, const char* utf8);

    /* Guest memory. read/write return 0 when the range is not mapped. */
    uint32_t (*read32)(uint32_t addr);
    void (*write32)(uint32_t addr, uint32_t value);
    int (*read)(uint32_t addr, void* dst, uint32_t size);
    int (*write)(uint32_t addr, const void* src, uint32_t size);

    /* Guest registers (0-15) of the call being handled. */
    uint32_t (*reg)(int index);
    void (*set_reg)(int index, uint32_t value);

    /* Calls guest code: r0-r3 from args[0..3], the rest on the stack. Returns r0. */
    uint32_t (*call)(uint32_t addr, const uint32_t* args, int count);

    /* Replaces the guest function at addr (its first instruction must not use pc or branch).
     * *original receives a guest address that runs the original function. 0 = ok. */
    int (*hook)(const S3eModApi* api, uint32_t addr, S3eHookFn fn, void* user, uint32_t* original);

    /* Appends a text to strings_generic.bin of every language; returns its UI id (0x800 + index), the
     * value the game's menus use for labels. -1 when the strings were already loaded. */
    int (*add_string)(const S3eModApi* api, const char* utf8);

    /* Adds a row to the game's Options screens (main menu and in game, after "Port settings"). */
    int (*add_option)(const S3eModApi* api, const char* label_utf8, S3eOptionFn fn, void* user);
};

typedef int (*S3eModInitFn)(const S3eModApi* api);

#ifdef __cplusplus
}
#endif

#endif /* S3E_MOD_API_H */
