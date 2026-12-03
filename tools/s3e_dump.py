#!/usr/bin/env python3
"""Dump a Marmalade S3E executable (XE3U), as parsed by libs3e_android.so (loader 4.40).

  s3e_dump.py "The Sims 3.s3e"              header, fixup blocks, import list with use counts
  s3e_dump.py FILE --unpack OUT             write the decompressed XE3U image
  s3e_dump.py FILE --imports                only the import names, one per line
  s3e_dump.py FILE --relocs                 also list every relocation
  s3e_dump.py FILE --json OUT.json          machine-readable dump (used by later tools)

Format reference: docs/s3e-format.md (offsets there are evidence from libs3e_android.so).
"""
import argparse
import json
import lzma
import struct
import sys
from collections import Counter

MAGIC = 0x55334558  # "XE3U"

HEADER_FIELDS = [  # (file offset, name, struct fmt)
    (0x00, 'ident', 'I'), (0x04, 'version', 'I'), (0x08, 'flags', 'H'), (0x0A, 'arch', 'H'),
    (0x0C, 'fixup_offset', 'I'), (0x10, 'fixup_size', 'I'),
    (0x14, 'code_offset', 'I'), (0x18, 'code_file_size', 'I'), (0x1C, 'code_mem_size', 'I'),
    (0x20, 'sig_offset', 'I'), (0x24, 'sig_size', 'I'), (0x28, 'entry_offset', 'I'),
    (0x2C, 'config_offset', 'I'), (0x30, 'config_size', 'I'), (0x34, 'base_addr', 'I'),
    (0x38, 'extra_offset', 'I'), (0x3C, 'extra_size', 'I'), (0x40, 'ext_header_size', 'I'),
]

BLOCK_NAMES = {0: 'symbols', 1: 'internal-reloc', 2: 'import-arm-branch', 3: 'import-thumb-bl',
               4: 'import-abs32'}


def decompress(raw):
    """The .s3e shipped in the APK is LZMA ("alone" header: props, dict, u64 size) + raw stream."""
    if raw[:4] == b'XE3U':
        return raw
    props = raw[0]
    lc, rem = props % 9, props // 9
    lp, pb = rem % 5, rem // 5
    dict_size = struct.unpack_from('<I', raw, 1)[0]
    size = struct.unpack_from('<Q', raw, 5)[0]
    dec = lzma.LZMADecompressor(format=lzma.FORMAT_RAW, filters=[
        {'id': lzma.FILTER_LZMA1, 'dict_size': dict_size, 'lc': lc, 'lp': lp, 'pb': pb}])
    out = dec.decompress(raw[13:], max_length=size)
    if len(out) != size:
        raise ValueError(f'LZMA: got {len(out)} bytes, header says {size}')
    return out


def djb2(name):
    h = 5381
    for c in name.encode():
        h = (h * 33 + (c if c < 128 else c - 256)) & 0xFFFFFFFF  # runtime uses signed char
    return h


def parse(data):
    hdr = {}
    for off, name, fmt in HEADER_FIELDS:
        hdr[name] = struct.unpack_from('<' + fmt, data, off)[0]
    if hdr['ident'] != MAGIC:
        raise ValueError('not an XE3U image')
    ext = hdr['ext_header_size']
    hdr['data_offset'] = 0
    hdr['ext_word1'] = 0
    if 4 < ext:
        n = min(ext, 12) - 4
        words = struct.unpack_from('<' + 'I' * (n // 4), data, 0x44)
        if len(words) > 0:
            hdr['data_offset'] = words[0]
        if len(words) > 1:
            hdr['ext_word1'] = words[1]
    v = hdr['version']
    if (v >> 16) & 0xFF:
        hdr['version_str'] = f'{(v >> 16) & 0xFF}.{(v >> 8) & 0xFF}.{v & 0xFF}'
    else:
        hdr['version_str'] = f'legacy {v >> 12}.{v & 0xFF}'

    symbols, blocks, relocs = [], [], []
    pos, end = hdr['fixup_offset'], hdr['fixup_offset'] + hdr['fixup_size']
    while pos < end:
        btype, bsize = struct.unpack_from('<II', data, pos)
        body = pos + 8
        info = {'type': btype, 'name': BLOCK_NAMES.get(btype, '?'), 'offset': pos, 'size': bsize}
        if btype == 0:
            count = struct.unpack_from('<h', data, body)[0]
            cur = body + 2
            for _ in range(count):
                z = data.index(b'\0', cur)
                symbols.append(data[cur:z].decode('latin-1'))
                cur = z + 1
            info['count'] = count
        elif btype == 1:
            count = struct.unpack_from('<i', data, body)[0]
            offs = struct.unpack_from('<' + 'i' * count, data, body + 4)
            relocs += [('internal', o, None) for o in offs]
            info['count'] = count
        elif btype in (2, 3, 4):
            count = struct.unpack_from('<i', data, body)[0]
            cur = body + 4
            for _ in range(count):
                hi, lo, idx = struct.unpack_from('<HHH', data, cur)
                relocs.append((BLOCK_NAMES[btype], (hi << 16) | lo, idx))
                cur += 6
            info['count'] = count
        blocks.append(info)
        if bsize < 8:
            raise ValueError(f'bad fixup block size at 0x{pos:x}')
        pos += bsize
    return hdr, symbols, blocks, relocs


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('file')
    ap.add_argument('--unpack')
    ap.add_argument('--imports', action='store_true')
    ap.add_argument('--relocs', action='store_true')
    ap.add_argument('--json')
    a = ap.parse_args()

    raw = open(a.file, 'rb').read()
    data = decompress(raw)
    if a.unpack:
        open(a.unpack, 'wb').write(data)
    hdr, symbols, blocks, relocs = parse(data)
    uses = Counter((kind, idx) for kind, _, idx in relocs if idx is not None)

    if a.imports:
        print('\n'.join(symbols))
        return
    if a.json:
        json.dump({'header': hdr, 'symbols': symbols, 'blocks': blocks,
                   'relocs': relocs}, open(a.json, 'w'), indent=1)

    print(f'compressed: {raw[:4] != b"XE3U"}  ({len(raw)} -> {len(data)} bytes)')
    print('== header')
    for _, name, _ in HEADER_FIELDS:
        print(f'  {name:16} 0x{hdr[name]:08x}')
    print(f'  {"data_offset":16} 0x{hdr["data_offset"]:08x}   (ext header word 0)')
    print(f'  {"ext_word1":16} 0x{hdr["ext_word1"]:08x}   (ext header word 1)')
    print(f'  version          {hdr["version_str"]}')
    base = hdr['base_addr']
    print(f'  load: text  0x{base:08x}-0x{base + (hdr["data_offset"] or hdr["code_file_size"]):08x}')
    if hdr['data_offset']:
        print(f'        data  0x{base + hdr["data_offset"]:08x}-0x{base + hdr["code_file_size"]:08x}')
    print(f'        bss   0x{base + hdr["code_file_size"]:08x}-0x{base + hdr["code_mem_size"]:08x}')
    print(f'        entry 0x{base + hdr["entry_offset"]:08x}')
    print('== fixup blocks')
    for b in blocks:
        print(f'  @0x{b["offset"]:06x} type {b["type"]} {b["name"]:18} size 0x{b["size"]:x} '
              f'count {b.get("count", "?")}')
    print(f'== imports ({len(symbols)})')
    for i, s in enumerate(symbols):
        u = {k: uses[(k, i)] for k in ('import-arm-branch', 'import-thumb-bl', 'import-abs32')
             if uses[(k, i)]}
        us = ' '.join(f'{k.split("-", 1)[1]}={v}' for k, v in u.items()) or 'UNUSED'
        print(f'  [{i:3}] {s:48} hash=0x{djb2(s):08x} {us}')
    if a.relocs:
        print('== relocations')
        for kind, off, idx in relocs:
            tgt = f' -> {symbols[idx]}' if idx is not None else ''
            print(f'  {kind:18} 0x{base + off:08x}{tgt}')


if __name__ == '__main__':
    main()
