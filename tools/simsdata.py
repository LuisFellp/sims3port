#!/usr/bin/env python3
"""bin/simsdata.bin <-> JSON. Format and evidence: docs/formats/simsdata.md.

  simsdata.py extract simsdata.bin out.json [--image build/sims3_image.bin] [--strings l10n/en/strings_generic.bin]
  simsdata.py pack in.json out.bin
  simsdata.py roundtrip simsdata.bin          extract + pack in memory, compare byte for byte

The schema below mirrors the reads of the game's loader, in order: FUN_4a0d4ce4 (sections S1-S14),
then FUN_4a0eac98 (T1-T8) and FUN_4a0e7940 (U1). All numbers are big-endian.

Field types:
  s8   signed byte   (reader 0x4a023fcc)       u8  unsigned byte (0x4a024378)
  u16  (0x4a024310)                            u32 (0x4a0241a4)
  ref  u16 index into the game's static id table at 0x4a1c4194 (the game stores table[index], a
       signed 16-bit id; ids 0x800.. are strings_generic lines). JSON keeps the raw index; pack also
       accepts "id:<n>" and picks the first index whose table entry is n.
  blk  s8 count followed by that many raw bytes (0x4a024068), JSON as hex.
Keys that start with "_" are comments written by extract and ignored by pack.
"""
import argparse
import json
import struct
import sys

# (name, type) | (name, 'list', count_type, [fields]) | (name, 'arr', n, type)
F = lambda *a: a  # noqa: E731

SCHEMA = [
    # ---- FUN_4a0d4ce4 ----
    ('S1', 's8', [F('name', 'ref'), F('a', 'arr', 5, 'u32'), F('b', 'arr', 6, 'ref')]),
    ('S2', 's8', [F('name', 'ref'), F('r1', 'ref'), F('r2', 'ref'), F('b3', 's8'), F('r4', 'ref'), F('r5', 'ref'),
                  F('r6', 'ref'),
                  F('levels', 'list', 's8', [F('name', 'ref'), F('w1', 'u16'), F('w2', 'u16'), F('hhmm_a', 'u16'),
                                             F('hhmm_b', 'u16'), F('c', 'arr', 4, 's8')])]),
    ('S3', 's8', [F('name', 'ref'), F('r1', 'ref'), F('w2', 'u16')]),
    ('S4', 's8', [F('name', 'ref'), F('w1', 'u16')]),
    ('S5', 's8', [F('name', 'ref'), F('d1', 'u32'), F('d2', 'u32'), F('w3', 'u16'), F('d4', 'u32'), F('r5', 'ref'),
                  F('r6', 'ref'), F('r7', 'ref')]),
    ('S6', 'blk', None),
    ('S7', 's8', [F('name', 'ref'), F('d1', 'u32'), F('b2', 's8'), F('b3', 's8'), F('b4', 's8'),
                  F('l1', 'list', 's8', [F('k', 's8'), F('v', 'u32')]),
                  F('l2', 'list', 's8', [F('r', 'ref'), F('k', 's8')]),
                  F('l3', 'list', 's8', [F('k', 's8'), F('v', 'u32')])]),
    ('S8', 's8', [F('name', 'ref'), F('b1', 's8')]),
    ('S8b', 's8value', None),
    ('S9', 's8', [F('name', 'ref'), F('b1', 's8'), F('r2', 'ref'), F('r3', 'ref'),
                  F('l1', 'list', 'u8', [F('a', 's8'), F('b', 's8'), F('w', 'u16')])]),
    ('S10', 's8', [F('name', 'ref'), F('r1', 'ref'), F('b2', 's8'), F('m', 'arr', 11, 's8'), F('r3', 'ref'),
                   F('b4', 's8'), F('b5', 's8'), F('b6', 's8'), F('b7', 's8'), F('blk1', 'blk'), F('blk2', 'blk')]),
    ('S11', 's8', [F('name', 'ref')]),
    ('S12', 'u16', [F('name', 'ref'), F('r1', 'ref'), F('flags', 'u32'), F('r2', 'ref'),
                    F('l1', 'list', 's8', [F('a', 's8'), F('b', 's8'), F('d1', 'u32'), F('d2', 'u32'), F('c', 's8'),
                                           F('d', 's8'), F('e', 's8'), F('f', 's8'), F('w', 'u16')]),
                    F('blk', 'blk_unless_flag', 0x4000000)]),
    ('S13', 's8', [F('name', 'ref'), F('b1', 's8'), F('b2', 's8'), F('b3', 's8'), F('r4', 'ref'), F('b5', 's8'),
                   F('r6', 'ref'), F('b7', 's8'), F('r8', 'ref'), F('b9', 's8'), F('r10', 'ref')]),
    ('S14', 's8', [F('b0', 's8'), F('name', 'ref'), F('r1', 'ref'), F('w2', 'u16'), F('r3', 'ref'), F('w4', 'u16'),
                   F('l1', 'list', 's8', [F('w', 'u16')])]),
    # ---- FUN_4a0eac98 (catalog object) ----
    ('T1', 'u16', [F('b0', 's8'), F('b1', 's8'), F('name', 'ref'), F('r1', 'ref'), F('d1', 'u32'),
                   F('w1', 'u16'), F('w2', 'u16'), F('w3', 'u16'), F('b2', 's8'), F('b3', 's8'), F('r4', 'ref'),
                   F('l1', 'list', 's8', [F('a', 's8'), F('b', 's8')]),
                   F('l2', 'list', 's8', [F('w', 'u16')])]),
    ('T2', 's8', [F('name', 'ref'), F('r1', 'ref')]),
    ('T3', 's8', [F('l1', 'list', 's8', [F('r', 'ref')])]),
    ('T4', 's8', [F('l1', 'list', 's8', [F('r', 'ref'), F('d', 'u32'), F('l2', 'list', 's8', [F('r', 'ref')])])]),
    ('T5', 's8', [F('name', 'ref'), F('r1', 'ref'), F('w', 'arr', 4, 'u16')]),
    ('T6', 's8', [F('name', 'ref'), F('r1', 'ref'), F('w', 'arr', 4, 'u16')]),
    ('T7', 's8', [F('name', 'ref'), F('r1', 'ref'), F('d1', 'u32'), F('w1', 'u16'), F('w2', 'u16'),
                  F('b3', 's8')]),
    ('T8', 's8', [F('b0', 's8'), F('b1', 's8'), F('l1', 'list', 's8', [F('v', 's8')])]),
    # ---- FUN_4a0e7940 ----
    ('U1', 's8', [F('name', 'ref'),
                  F('l1', 'list', 's8', [F('a', 's8'), F('b', 's8'), F('c', 's8'), F('d', 's8'), F('r1', 'ref'),
                                         F('r2', 'ref')]),
                  F('l2', 'list', 's8', [F('a', 's8'), F('b', 's8'), F('c', 's8'), F('r', 'ref')]),
                  F('l3', 'list', 's8', [F('a', 's8'), F('b', 's8'), F('c', 's8'), F('r', 'ref')]),
                  F('l4', 'list', 's8', [F('a', 's8'), F('b', 's8'), F('r1', 'ref'), F('r2', 'ref')])]),
]

FMT = {'s8': '>b', 'u8': '>B', 'u16': '>H', 'ref': '>H', 'u32': '>I'}
IDTABLE_VA = 0x4a1c4194
IMAGE_BASE = 0x4a000000


class Reader:
    def __init__(self, data):
        self.d, self.p = data, 0

    def get(self, t):
        v = struct.unpack_from(FMT[t], self.d, self.p)[0]
        self.p += struct.calcsize(FMT[t])
        return v

    def raw(self, n):
        if n < 0:
            raise ValueError(f'negative block length at {self.p}')
        v = self.d[self.p:self.p + n]
        if len(v) != n:
            raise ValueError('truncated')
        self.p += n
        return v


def read_fields(r, fields, ann):
    rec = {}
    for f in fields:
        name, t = f[0], f[1]
        if t == 'list':
            n = r.get(f[2])
            rec[name] = [read_fields(r, f[3], ann) for _ in range(n)]
        elif t == 'arr':
            rec[name] = [r.get(f[3]) for _ in range(f[2])]
            if f[3] == 'ref' and ann:
                rec['_' + name] = [ann(v) for v in rec[name]]
        elif t == 'blk':
            rec[name] = r.raw(r.get('s8')).hex()
        elif t == 'blk_unless_flag':
            n = r.get('s8')
            rec[name + '_len'] = n
            rec[name] = None if rec['flags'] & f[2] else r.raw(n).hex()
        else:
            rec[name] = r.get(t)
            if t == 'ref' and ann:
                rec['_' + name] = ann(rec[name])
    return rec


def parse(data, ann=None):
    r = Reader(data)
    out = {}
    for name, ct, fields in SCHEMA:
        if ct == 'blk':
            out[name] = r.raw(r.get('s8')).hex()
        elif ct == 's8value':
            out[name] = r.get('s8')
        else:
            n = r.get(ct)
            out[name] = [read_fields(r, fields, ann) for _ in range(n)]
    if r.p != len(data):
        raise ValueError(f'parser stopped at {r.p}, file has {len(data)} bytes')
    return out


class Writer:
    def __init__(self, inverse):
        self.b = bytearray()
        self.inverse = inverse

    def put(self, t, v):
        if t == 'ref' and isinstance(v, str):
            if not v.startswith('id:') or self.inverse is None:
                raise ValueError(f'bad ref {v!r} (use an index, or "id:<n>" with --image)')
            n = int(v[3:], 0)
            if n not in self.inverse:
                raise ValueError(f'id {n} is not in the game id table, a code patch would be needed')
            v = self.inverse[n]
        self.b += struct.pack(FMT[t], v)

    def raw(self, hexstr):
        data = bytes.fromhex(hexstr)
        if len(data) > 127:
            raise ValueError('block longer than 127 bytes (the length is a signed byte)')
        self.put('s8', len(data))
        self.b += data


def write_fields(w, fields, rec):
    for f in fields:
        name, t = f[0], f[1]
        if t == 'list':
            w.put(f[2], len(rec[name]))
            for it in rec[name]:
                write_fields(w, f[3], it)
        elif t == 'arr':
            if len(rec[name]) != f[2]:
                raise ValueError(f'{name} needs exactly {f[2]} values')
            for v in rec[name]:
                w.put(f[3], v)
        elif t == 'blk':
            w.raw(rec[name])
        elif t == 'blk_unless_flag':
            if rec['flags'] & f[2]:
                w.put('s8', rec[name + '_len'])
            else:
                w.raw(rec[name])
        else:
            w.put(t, rec[name])


def build(doc, inverse=None):
    w = Writer(inverse)
    for name, ct, fields in SCHEMA:
        v = doc[name]
        if ct == 'blk':
            w.raw(v)
        elif ct == 's8value':
            w.put('s8', v)
        else:
            w.put(ct, len(v))
            for rec in v:
                write_fields(w, fields, rec)
    return bytes(w.b)


def id_table(image_path, count=1736):  # entries 0..1735; ASCII data follows
    img = open(image_path, 'rb').read()
    off = IDTABLE_VA - IMAGE_BASE
    n = min(count, (len(img) - off) // 2)
    return list(struct.unpack_from(f'<{n}h', img, off))


def annotator(table, strings):
    def ann(i):
        if table is None or i >= len(table):
            return None
        v = table[i]
        s = f'id {v}'
        if strings and 0x800 <= v < 0x800 + len(strings):
            s += ': ' + strings[v - 0x800]
        return s
    return ann


def load_strings(path):
    d = open(path, 'rb').read()
    return d[2:].decode('utf-8').split('\n')


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sp = ap.add_subparsers(dest='cmd', required=True)
    a = sp.add_parser('extract')
    a.add_argument('bin')
    a.add_argument('json')
    a.add_argument('--image')
    a.add_argument('--strings')
    a = sp.add_parser('pack')
    a.add_argument('json')
    a.add_argument('bin')
    a.add_argument('--image', help='needed only for "id:<n>" references')
    a = sp.add_parser('roundtrip')
    a.add_argument('bin')
    args = ap.parse_args()

    if args.cmd == 'extract':
        table = id_table(args.image) if args.image else None
        strings = load_strings(args.strings) if args.strings else None
        doc = parse(open(args.bin, 'rb').read(), annotator(table, strings) if table else None)
        with open(args.json, 'w', encoding='utf-8', newline='\n') as f:
            json.dump(doc, f, ensure_ascii=False, indent=1)
    elif args.cmd == 'pack':
        doc = json.load(open(args.json, encoding='utf-8'))
        inverse = None
        if args.image:
            inverse = {}
            for i, v in enumerate(id_table(args.image)):
                inverse.setdefault(v, i)
        open(args.bin, 'wb').write(build(doc, inverse))
    else:
        data = open(args.bin, 'rb').read()
        out = build(json.loads(json.dumps(parse(data))))
        same = out == data
        print(f'{args.bin}: {len(data)} bytes, rebuilt {len(out)} bytes, identical: {same}')
        sys.exit(0 if same else 1)


if __name__ == '__main__':
    main()
