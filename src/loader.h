// SPDX-License-Identifier: GPL-2.0-or-later
// XE3U (Marmalade S3E executable) loader. Format: docs/s3e-format.md.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace s3e {

class Emu;

struct S3EHeader {
    uint32_t ident, version;
    uint16_t flags, arch;
    uint32_t fixup_offset, fixup_size;
    uint32_t code_offset, code_file_size, code_mem_size;
    uint32_t sig_offset, sig_size, entry_offset;
    uint32_t config_offset, config_size, base_addr;
    uint32_t extra_offset, extra_size, ext_header_size;
    uint32_t data_offset, ext_word1;
};

struct S3EImage {
    std::vector<uint8_t> file;      // decompressed XE3U
    S3EHeader hdr{};
    std::vector<std::string> symbols;
    std::string embedded_config;    // ICF text embedded in the image (may be empty)
    uint32_t load_base = 0;         // where the image was mapped in guest memory
    uint32_t entry = 0;
};

// Reads the file, strips the LZMA layer if present, parses the header and symbol table.
bool LoadS3E(const std::string& path, S3EImage* img, std::string* err);
// Maps the image into guest memory at its link base, applies relocations, binds imports to the
// trampolines in `import_addrs` (index-aligned with img->symbols).
bool MapS3E(Emu& emu, S3EImage* img, const std::vector<uint32_t>& import_addrs, std::string* err);

}  // namespace s3e
