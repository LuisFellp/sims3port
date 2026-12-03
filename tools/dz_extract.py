#!/usr/bin/env python3
"""Marmalade derbh (DTRZ, .dz) archive lister/extractor. Format: docs/dz-format.md.

  dz_extract.py ARCHIVE --list
  dz_extract.py ARCHIVE OUTDIR          extract every entry (paths use '/'), verify sizes
  dz_extract.py ARCHIVE --verify        decompress everything in memory, check sizes

Layout hypothesis from knot126/Marmalade-Modding "Dzip format.md" and
yogiags56/resident-evil-degeneration-arm64 tools/dtrz_extract.py; validated here by decoding every
entry of both Sims 3 archives to exactly the recorded size.
"""
import argparse
import lzma
import os
import struct
import sys

MAGIC = b'DTRZ'
METHOD_STORED = 0x100  # reported by references; not present in Sims 3
METHOD_LZMA = 0x200    # LZMA-alone (13-byte header) per entry


def lzma_alone(blob, expect):
    props = blob[0]
    lc, rem = props % 9, props // 9
    lp, pb = rem % 5, rem // 5
    dict_size = struct.unpack_from('<I', blob, 1)[0]
    size = struct.unpack_from('<Q', blob, 5)[0]
    if size == 0xFFFFFFFFFFFFFFFF:
        size = expect
    dec = lzma.LZMADecompressor(format=lzma.FORMAT_RAW, filters=[
        {'id': lzma.FILTER_LZMA1, 'dict_size': max(dict_size, 4096), 'lc': lc, 'lp': lp, 'pb': pb}])
    return dec.decompress(blob[13:], max_length=size)


def parse(d):
    if d[:4] != MAGIC:
        raise ValueError('not a DTRZ archive')
    nfiles, nfolders = struct.unpack_from('<HH', d, 4)
    c = 9  # byte 8: root folder name (empty string -> NUL)
    names = []
    for _ in range(nfiles):
        e = d.index(b'\0', c)
        names.append(d[c:e].decode('utf-8'))
        c = e + 1
    folders = ['']
    for _ in range(nfolders - 1):
        e = d.index(b'\0', c)
        folders.append(d[c:e].decode('utf-8').replace('\\', '/'))
        c = e + 1
    attrs = [struct.unpack_from('<HHH', d, c + 6 * i) for i in range(nfiles)]
    c += 6 * nfiles
    loc_unknown, nlocs = struct.unpack_from('<HH', d, c)
    c += 4
    locs = [struct.unpack_from('<IIII', d, c + 16 * i) for i in range(nlocs)]
    c += 16 * nlocs
    entries = []
    for i, (folder, fidx, flags) in enumerate(attrs):
        off, size_a, size_b, method = locs[fidx]
        end = locs[fidx + 1][0] if fidx + 1 < nlocs else len(d)
        path = (folders[folder] + '/' if folders[folder] else '') + names[i]
        entries.append({'index': i, 'path': path, 'folder': folder, 'flags': flags, 'offset': off,
                        'packed': end - off, 'size': size_a, 'size_b': size_b, 'method': method})
    return {'files': nfiles, 'folders': folders, 'loc_unknown': loc_unknown, 'payload_start': c,
            'entries': entries}


def read_entry(d, e):
    blob = d[e['offset']:e['offset'] + e['packed']]
    if e['method'] == METHOD_STORED:
        return blob[:e['size']]
    if e['method'] == METHOD_LZMA:
        if e['size'] == 0:
            return b''
        return lzma_alone(blob, e['size'])
    raise ValueError(f"{e['path']}: unsupported method 0x{e['method']:x}")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('archive')
    ap.add_argument('outdir', nargs='?')
    ap.add_argument('--list', action='store_true')
    ap.add_argument('--verify', action='store_true')
    a = ap.parse_args()
    d = open(a.archive, 'rb').read()
    info = parse(d)
    if a.list:
        print(f"{info['files']} files, folders {info['folders']}, loc header 0x{info['loc_unknown']:x}, "
              f"payload @0x{info['payload_start']:x}")
        for e in info['entries']:
            print(f"{e['index']:4} {e['method']:#06x} {e['packed']:9} -> {e['size']:9}  {e['path']}")
        return
    if not a.outdir and not a.verify:
        ap.error('give OUTDIR, --list or --verify')
    bad = 0
    total = 0
    for e in info['entries']:
        data = read_entry(d, e)
        if len(data) != e['size'] or e['size'] != e['size_b']:
            print(f"SIZE MISMATCH {e['path']}: got {len(data)} want {e['size']}/{e['size_b']}")
            bad += 1
        total += len(data)
        if a.outdir:
            p = os.path.join(a.outdir, *e['path'].split('/'))
            os.makedirs(os.path.dirname(p), exist_ok=True)
            with open(p, 'wb') as f:
                f.write(data)
    print(f"{len(info['entries'])} entries, {total} bytes, {bad} mismatches")
    sys.exit(1 if bad else 0)


if __name__ == '__main__':
    main()
