#!/usr/bin/env python3
"""Small bin/*.bin files of res.dz <-> JSON, driven by one schema per file. Specs: docs/formats/<name>.md.

  bindata.py extract FILE.bin OUT.json [--as NAME]   (NAME taken from the file name if not given)
  bindata.py pack IN.json OUT.bin                     (NAME taken from the JSON "format" key)
  bindata.py roundtrip FILE.bin... [--as NAME]        extract + pack in memory, compare byte for byte

Formats: anim2d, anim3d, animdata, color, image, simsui, soundevents, minigame_repairing_board_0.
simsdata.bin has its own tool (tools/simsdata.py), the strings files too (tools/strings.py).

All integers are big-endian, as read by the game's stream primitives (u16 0x4a024310, u32 0x4a0241a4,
u8 0x4a024378, s8 0x4a023fcc). Field names are neutral where the meaning is not proven; see the spec.
"""
import json
import os
import struct
import sys

# ---- schema engine ------------------------------------------------------------------------------
# A schema is one of:
#   's8' 'u8' 'u16' 's16' 'u32'                 scalar (s16 = u16 on disk, kept signed because the game
#                                               reads it back as short)
#   ('list', COUNT, ITEM)                       COUNT is a scalar name (count written first) or an int
#                                               (fixed number of items, nothing written)
#   ('struct', [(name, schema), ...])           JSON object, fields in file order
#   ('custom', parse_fn, build_fn)              parse_fn(reader) -> value, build_fn(writer, value)

SCALARS = {'s8': '>b', 'u8': '>B', 'u16': '>H', 's16': '>h', 'u32': '>I'}


class Reader:
    def __init__(self, data):
        self.d, self.p = data, 0

    def scalar(self, t):
        f = SCALARS[t]
        n = struct.calcsize(f)
        if self.p + n > len(self.d):
            raise ValueError(f'read past end at offset {self.p} ({t})')
        v = struct.unpack_from(f, self.d, self.p)[0]
        self.p += n
        return v


class Writer:
    def __init__(self):
        self.out = bytearray()

    def scalar(self, t, v, where):
        try:
            self.out += struct.pack(SCALARS[t], v)
        except struct.error:
            raise ValueError(f'{where}: value {v!r} does not fit in {t}')


def parse(schema, r):
    if isinstance(schema, str):
        return r.scalar(schema)
    kind = schema[0]
    if kind == 'list':
        n = schema[1] if isinstance(schema[1], int) else r.scalar(schema[1])
        return [parse(schema[2], r) for _ in range(n)]
    if kind == 'struct':
        return {name: parse(s, r) for name, s in schema[1]}
    if kind == 'custom':
        return schema[1](r)
    raise ValueError(schema)


def build(schema, v, w, where='$'):
    if isinstance(schema, str):
        w.scalar(schema, v, where)
        return
    kind = schema[0]
    if kind == 'list':
        if isinstance(schema[1], int):
            if len(v) != schema[1]:
                raise ValueError(f'{where}: needs exactly {schema[1]} items, has {len(v)}')
        else:
            w.scalar(schema[1], len(v), where + ' (count)')
        for i, x in enumerate(v):
            build(schema[2], x, w, f'{where}[{i}]')
    elif kind == 'struct':
        for name, s in schema[1]:
            if name not in v:
                raise ValueError(f'{where}: missing field "{name}"')
            build(s, v[name], w, f'{where}.{name}')
    elif kind == 'custom':
        schema[2](w, v, where)
    else:
        raise ValueError(schema)


# ---- animdata commands (FUN_4a0051e0; argument count per opcode from its switch) -----------------
# op 0 and 11: 3 args; op 7: 2 args; op 10: 1 arg read as u8; ops 1-6, 8, 12: 4 args; op 9 and >12: none.
def anim_args(op):
    if op in (0, 11):
        return ['s16'] * 3
    if op == 7:
        return ['s16'] * 2
    if op == 10:
        return ['u8']
    if op in (1, 2, 3, 4, 5, 6, 8, 12):
        return ['s16'] * 4
    return []


def cmd_parse(r):
    op = r.scalar('u8')
    return [op] + [r.scalar(t) for t in anim_args(op)]


def cmd_build(w, v, where):
    op = v[0]
    w.scalar('u8', op, where + ' (op)')
    types = anim_args(op)
    if len(v) - 1 != len(types):
        raise ValueError(f'{where}: op {op} takes {len(types)} args, got {len(v) - 1}')
    for t, x in zip(types, v[1:]):
        w.scalar(t, x, where)


# ---- color.bin: the whole file is one byte vector (FUN_4a003a48), indexed as idx*3 + 0..2 ---------
def rgb_parse(r):
    d = r.d[r.p:]
    if len(d) % 3:
        raise ValueError('color: size is not a multiple of 3')
    r.p = len(r.d)
    return [list(d[i:i + 3]) for i in range(0, len(d), 3)]


def rgb_build(w, v, where):
    for i, c in enumerate(v):
        if len(c) != 3 or any(not 0 <= x <= 255 for x in c):
            raise ValueError(f'{where}[{i}]: needs [r, g, b] with 0..255')
        w.out += bytes(c)


SCHEMAS = {
    # FUN_4a00a0c4 (resource id 0)
    'anim2d': ('struct', [
        ('m3g_user_ids', ('list', 'u16', 'u32')),
        ('sprites', ('list', 'u16', ('struct', [('user_id', 'u32'), ('ref', 'u16'), ('kind', 's8')]))),
    ]),
    # FUN_4a00c294 (resource id 2)
    'anim3d': ('list', 'u16', ('struct', [
        ('a', 'u16'), ('b', 'u16'),
        ('keys', ('list', 'u16', ('struct', [('c', 'u16'), ('d', 'u16'), ('e', 's8')]))),
    ])),
    # FUN_4a0051e0 (resource id 3): exactly 18 groups (loop ends at local_3c == 0x12)
    'animdata': ('list', 18, ('list', 'u8', ('struct', [
        ('ms', 's16'),
        ('cmds', ('list', 'u8', ('custom', cmd_parse, cmd_build))),
    ]))),
    # FUN_4a003a48 (resource id 5)
    'color': ('custom', rgb_parse, rgb_build),
    # FUN_4a0051b0 (resource id 0x18): opens the stream and closes it without reading
    'image': ('struct', []),
    # FUN_4a011f68 (resource id 0xb3)
    'simsui': ('struct', [
        ('groups', ('list', 's8', ('list', 's8', ('struct', [('a', 's8'), ('ref', 'u16')])))),
        ('table_468', ('list', 's8', ('struct', [('ref', 'u16'), ('value', 'u32')]))),
        ('table_47c', ('list', 's8', ('struct', [('ref', 'u16'), ('value', 'u32')]))),
    ]),
    # FUN_4a0f3090 (resource id 0xb6)
    'soundevents': ('struct', [
        ('a', ('list', 's8', 's8')),
        ('events', ('list', 'u16', ('struct', [('sound', 'u16'), ('b', 's8'), ('c', 's8'), ('d', 's8')]))),
    ]),
    # FUN_4a0ab184 (resource id 0x35)
    'minigame_repairing_board_0': ('list', 's8', ('struct', [
        ('a', 'u32'),
        ('points', ('list', 's8', ('struct', [('x', 'u16'), ('y', 'u16')]))),
        ('ids', ('list', 's8', 'u16')),
    ])),
}


def decode(name, data):
    r = Reader(data)
    v = parse(SCHEMAS[name], r)
    if r.p != len(data):
        raise ValueError(f'{name}: {len(data) - r.p} bytes left after parsing')
    return {'format': name, 'data': v}


def encode(doc):
    w = Writer()
    build(SCHEMAS[doc['format']], doc['data'], w)
    return bytes(w.out)


def name_of(path, args):
    if '--as' in args:
        return args[args.index('--as') + 1]
    n = os.path.splitext(os.path.basename(path))[0]
    if n not in SCHEMAS:
        raise SystemExit(f'unknown format for {path}; use --as one of {", ".join(SCHEMAS)}')
    return n


def dump(doc, f):
    # One line per innermost list/object keeps the files readable and diffable.
    def enc(v, ind):
        if isinstance(v, dict):
            if not v:
                return '{}'
            if all(not isinstance(x, (dict, list)) for x in v.values()):
                return json.dumps(v, ensure_ascii=False)
            pad = ' ' * (ind + 1)
            return '{\n' + ',\n'.join(f'{pad}{json.dumps(k)}: {enc(x, ind + 1)}' for k, x in v.items()) + \
                '\n' + ' ' * ind + '}'
        if isinstance(v, list):
            if all(not isinstance(x, (dict, list)) for x in v) or \
                    all(isinstance(x, list) and all(not isinstance(y, (dict, list)) for y in x) for x in v) and \
                    len(json.dumps(v)) < 100:
                return json.dumps(v, ensure_ascii=False)
            pad = ' ' * (ind + 1)
            return '[\n' + ',\n'.join(pad + enc(x, ind + 1) for x in v) + '\n' + ' ' * ind + ']'
        return json.dumps(v, ensure_ascii=False)
    f.write(enc(doc, 0) + '\n')


def main():
    a = sys.argv[1:]
    if len(a) < 2 or a[0] not in ('extract', 'pack', 'roundtrip'):
        print(__doc__)
        sys.exit(2)
    if a[0] == 'extract':
        doc = decode(name_of(a[1], a), open(a[1], 'rb').read())
        with open(a[2], 'w', encoding='utf-8', newline='\n') as f:
            dump(doc, f)
    elif a[0] == 'pack':
        open(a[2], 'wb').write(encode(json.load(open(a[1], encoding='utf-8'))))
    else:
        bad = 0
        files = [x for i, x in enumerate(a[1:], 1) if x != '--as' and a[i - 1] != '--as']
        for path in files:
            data = open(path, 'rb').read()
            doc = decode(name_of(path, a), data)
            import io
            s = io.StringIO()
            dump(doc, s)
            out = encode(json.loads(s.getvalue()))
            print(f'{path}: {len(data)} bytes, rebuilt {len(out)} bytes, identical: {out == data}')
            bad += out != data
        sys.exit(1 if bad else 0)


if __name__ == '__main__':
    main()
