// SPDX-License-Identifier: GPL-2.0-or-later
#include "loader.h"

#include <lzma.h>

#include <cstdio>
#include <cstring>

#include "emu.h"
#include "log.h"

namespace s3e {

namespace {

uint16_t rd16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
uint32_t rd32(const uint8_t* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<uint32_t>(p[3]) << 24); }

bool ReadFile(const std::string& path, std::vector<uint8_t>* out) {
    FILE* f = nullptr;
    if (fopen_s(&f, path.c_str(), "rb") != 0 || !f) return false;
    std::fseek(f, 0, SEEK_END);
    long n = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    out->resize(static_cast<size_t>(n));
    size_t got = std::fread(out->data(), 1, out->size(), f);
    std::fclose(f);
    return got == out->size();
}

// LZMA-alone header (props, dict, u64 size) + raw LZMA1 stream without end marker (docs/s3e-format.md §1).
bool DecompressLzmaAlone(const std::vector<uint8_t>& in, std::vector<uint8_t>* out, std::string* err) {
    if (in.size() < 13) {
        *err = "file too small";
        return false;
    }
    uint8_t props = in[0];
    lzma_options_lzma opt{};
    opt.lc = props % 9;
    opt.lp = (props / 9) % 5;
    opt.pb = props / 45;
    opt.dict_size = rd32(&in[1]);
    uint64_t size = rd32(&in[5]) | (static_cast<uint64_t>(rd32(&in[9])) << 32);
    if (size > (256u << 20)) {
        *err = "implausible decompressed size";
        return false;
    }
    lzma_filter filters[2] = {{LZMA_FILTER_LZMA1, &opt}, {LZMA_VLI_UNKNOWN, nullptr}};
    lzma_stream strm = LZMA_STREAM_INIT;
    if (lzma_raw_decoder(&strm, filters) != LZMA_OK) {
        *err = "lzma_raw_decoder init failed";
        return false;
    }
    out->resize(static_cast<size_t>(size));
    strm.next_in = in.data() + 13;
    strm.avail_in = in.size() - 13;
    strm.next_out = out->data();
    strm.avail_out = out->size();
    lzma_ret r = LZMA_OK;
    while (strm.avail_out && r == LZMA_OK) r = lzma_code(&strm, LZMA_RUN);
    size_t produced = out->size() - strm.avail_out;
    lzma_end(&strm);
    if (produced != size) {
        *err = "LZMA stream ended early (" + std::to_string(produced) + " of " + std::to_string(size) + ")";
        return false;
    }
    return true;
}

}  // namespace

bool LoadS3E(const std::string& path, S3EImage* img, std::string* err) {
    std::vector<uint8_t> raw;
    if (!ReadFile(path, &raw)) {
        *err = "cannot read " + path;
        return false;
    }
    if (raw.size() >= 4 && std::memcmp(raw.data(), "XE3U", 4) == 0) {
        img->file = std::move(raw);
    } else if (!DecompressLzmaAlone(raw, &img->file, err)) {
        return false;
    }
    const uint8_t* p = img->file.data();
    const size_t n = img->file.size();
    if (n < 0x44 || rd32(p) != 0x55334558) {
        *err = "not an XE3U image";
        return false;
    }
    S3EHeader& h = img->hdr;
    h.ident = rd32(p + 0x00);
    h.version = rd32(p + 0x04);
    h.flags = rd16(p + 0x08);
    h.arch = rd16(p + 0x0A);
    h.fixup_offset = rd32(p + 0x0C);
    h.fixup_size = rd32(p + 0x10);
    h.code_offset = rd32(p + 0x14);
    h.code_file_size = rd32(p + 0x18);
    h.code_mem_size = rd32(p + 0x1C);
    h.sig_offset = rd32(p + 0x20);
    h.sig_size = rd32(p + 0x24);
    h.entry_offset = rd32(p + 0x28);
    h.config_offset = rd32(p + 0x2C);
    h.config_size = rd32(p + 0x30);
    h.base_addr = rd32(p + 0x34);
    h.extra_offset = rd32(p + 0x38);
    h.extra_size = rd32(p + 0x3C);
    h.ext_header_size = rd32(p + 0x40);
    // Runtime: if 4 < ext <= 12 it reads ext-4 more bytes (so:0x13b04..).
    if (h.ext_header_size > 4 && h.ext_header_size <= 12) {
        if (h.ext_header_size >= 8) h.data_offset = rd32(p + 0x44);
        if (h.ext_header_size >= 12) h.ext_word1 = rd32(p + 0x48);
    }
    auto in_file = [n](uint32_t off, uint32_t len) { return off <= n && len <= n - off; };
    if (!in_file(h.fixup_offset, h.fixup_size) || !in_file(h.code_offset, h.code_file_size) ||
        h.code_file_size > h.code_mem_size || h.entry_offset >= h.code_mem_size ||
        h.data_offset > h.code_file_size) {
        *err = "XE3U header ranges are invalid";
        return false;
    }
    if (h.config_size && in_file(h.config_offset, h.config_size))
        img->embedded_config.assign(reinterpret_cast<const char*>(p + h.config_offset), h.config_size);

    // Symbol table: fixup block type 0.
    uint32_t pos = h.fixup_offset, end = h.fixup_offset + h.fixup_size;
    while (pos + 8 <= end) {
        uint32_t type = rd32(p + pos), size = rd32(p + pos + 4);
        if (size < 8 || size > end - pos) {
            *err = "bad fixup block";
            return false;
        }
        if (type == 0) {
            int16_t count = static_cast<int16_t>(rd16(p + pos + 8));
            uint32_t cur = pos + 10;
            for (int i = 0; i < count; ++i) {
                uint32_t s = cur;
                while (cur < pos + size && p[cur]) cur++;
                if (cur >= pos + size) {
                    *err = "symbol table overrun";
                    return false;
                }
                img->symbols.emplace_back(reinterpret_cast<const char*>(p + s), cur - s);
                cur++;
            }
        }
        pos += size;
    }
    LOGI("loader", "XE3U v%u.%u.%u arch=%u flags=0x%x base=0x%08x code=0x%x/0x%x data_off=0x%x imports=%zu",
         (h.version >> 16) & 0xFF, (h.version >> 8) & 0xFF, h.version & 0xFF, h.arch, h.flags, h.base_addr,
         h.code_file_size, h.code_mem_size, h.data_offset, img->symbols.size());
    if (h.sig_size && h.sig_size != 0xFFFFFFFF)
        LOGW("loader", "image is signed (sig 0x%x bytes) — signature not verified", h.sig_size);
    return true;
}

bool MapS3E(Emu& emu, S3EImage* img, const std::vector<uint32_t>& import_addrs, std::string* err) {
    const S3EHeader& h = img->hdr;
    const uint8_t* p = img->file.data();
    // Map at the link base so internal relocations are identity (the runtime supports any base).
    const uint32_t base = h.base_addr;
    if (!emu.Map(base, h.code_mem_size, "image")) {
        *err = "cannot map image at link base";
        return false;
    }
    std::memcpy(emu.Host(base), p + h.code_offset, h.code_file_size);
    std::memset(emu.Host(base + h.code_file_size), 0, h.code_mem_size - h.code_file_size);
    img->load_base = base;
    img->entry = base + h.entry_offset;

    const uint32_t data_off = h.data_offset ? h.data_offset : h.code_file_size;
    const uint32_t text_real = base, data_real = base + data_off;  // contiguous at the link base
    auto slot_addr = [&](uint32_t off) { return off < data_off ? text_real + off : data_real + (off - data_off); };

    uint32_t pos = h.fixup_offset, end = h.fixup_offset + h.fixup_size;
    uint32_t n_internal = 0, n_abs = 0, n_arm = 0, n_thumb = 0;
    while (pos + 8 <= end) {
        uint32_t type = rd32(p + pos), size = rd32(p + pos + 4);
        const uint8_t* b = p + pos + 8;
        switch (type) {
            case 0:
                break;
            case 1: {  // internal relocations (so:0x14600..)
                int32_t count = static_cast<int32_t>(rd32(b));
                for (int32_t i = 0; i < count; ++i) {
                    uint32_t off = rd32(b + 4 + 4 * i);
                    if (off + 4 > h.code_mem_size) {
                        *err = "internal reloc out of range";
                        return false;
                    }
                    uint32_t a = slot_addr(off);
                    uint32_t v = emu.R32(a);
                    if (v < h.base_addr + data_off)
                        v = v - h.base_addr + text_real;
                    else
                        v = v - (h.base_addr + data_off) + data_real;
                    emu.W32(a, v);
                    n_internal++;
                }
                break;
            }
            case 2:
            case 3:
            case 4: {  // imports (so:0x12c50 for 2/4, inline for 3)
                int32_t count = static_cast<int32_t>(rd32(b));
                for (int32_t i = 0; i < count; ++i) {
                    const uint8_t* e = b + 4 + 6 * i;
                    uint32_t off = (static_cast<uint32_t>(rd16(e)) << 16) | rd16(e + 2);
                    uint16_t sym = rd16(e + 4);
                    if (sym >= import_addrs.size() || off + 4 > h.code_mem_size) {
                        *err = "import reloc out of range";
                        return false;
                    }
                    uint32_t a = slot_addr(off);
                    uint32_t target = import_addrs[sym];  // ARM trampoline
                    if (type == 4) {
                        emu.W32(a, target);
                        n_abs++;
                    } else if (type == 2) {  // ARM B/BL imm24; BL stays BL (trampoline is ARM)
                        int32_t rel = static_cast<int32_t>(target - (a + 8)) >> 2;
                        if (rel < -0x800000 || rel > 0x7FFFFF) {
                            *err = "ARM branch to import out of range";
                            return false;
                        }
                        emu.W32(a, (emu.R32(a) & 0xFF000000) | (static_cast<uint32_t>(rel) & 0xFFFFFF));
                        n_arm++;
                    } else {  // Thumb BL pair -> BLX to the ARM trampoline
                        int32_t rel = static_cast<int32_t>(target - ((a + 4) & ~3u));
                        if (rel < -0x400000 || rel >= 0x400000) {
                            *err = "Thumb BL to import out of range";
                            return false;
                        }
                        uint32_t u = static_cast<uint32_t>(rel) >> 1;
                        if (u & 1) u++;  // BLX target must be word aligned (as the runtime does)
                        emu.W16(a, static_cast<uint16_t>((emu.R16(a) & 0xF800) | ((u >> 11) & 0x7FF)));
                        emu.W16(a + 2, static_cast<uint16_t>((emu.R16(a + 2) & 0xE800) | (u & 0x7FF)));
                        n_thumb++;
                    }
                }
                break;
            }
            default:
                *err = "unknown fixup block type " + std::to_string(type);
                return false;
        }
        pos += size;
    }
    LOGI("loader", "mapped at 0x%08x entry=0x%08x relocs: internal=%u abs32=%u arm=%u thumb=%u", base, img->entry,
         n_internal, n_abs, n_arm, n_thumb);
    return true;
}

}  // namespace s3e
