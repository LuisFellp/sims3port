#!/usr/bin/env python3
"""l10n/<lang>/strings_generic.bin and strings_hdr.bin <-> JSON. Format: docs/formats/strings.md.

  strings.py extract FILE.bin OUT.json     (type detected: strings_hdr starts with the «Strings» magic)
  strings.py pack IN.json OUT.bin          (type taken from the JSON "format" key)
  strings.py roundtrip FILE.bin...         extract + pack in memory, compare byte for byte

strings_generic JSON: {"format": "strings_generic", "count": N, "strings": [...], "tail": ""}
  string i has id 0x800 + i (the id the game and simsdata.bin use). "count" is the u16 header; pack keeps
  it as given, but refuses a count smaller than the number of lines (the game writes one slot per line
  into a table sized by count, FUN_4a041d38, with no bound check).
strings_hdr JSON: {"format": "strings_hdr", "lang": "en", "strings": ["English", "Language"]}
"""
import json
import struct
import sys

MAGIC = b'\xabStrings\xbb\r\n\x1a\n'  # 13 bytes, compared by FUN_4a0452b0 (literal at 0x4a1b5e44)


def parse(data):
    if data[:13] == MAGIC:
        p = 13

        def s():
            nonlocal p
            n = struct.unpack_from('>H', data, p)[0]
            v = data[p + 2:p + 2 + n].decode('utf-8')
            p += 2 + n
            return v
        lang = s()
        n = struct.unpack_from('>I', data, p)[0]
        p += 4
        strings = [s() for _ in range(n)]
        if p != len(data):
            raise ValueError(f'strings_hdr: {len(data) - p} trailing bytes')
        return {'format': 'strings_hdr', 'lang': lang, 'strings': strings}
    count = struct.unpack_from('<H', data, 0)[0]
    parts = data[2:].decode('utf-8').split('\n')
    return {'format': 'strings_generic', 'count': count, 'strings': parts[:-1], 'tail': parts[-1]}


def build(doc):
    if doc['format'] == 'strings_hdr':
        def s(v):
            b = v.encode('utf-8')
            return struct.pack('>H', len(b)) + b
        return MAGIC + s(doc['lang']) + struct.pack('>I', len(doc['strings'])) + b''.join(s(v) for v in doc['strings'])
    lines = doc['strings']
    for i, v in enumerate(lines):
        if '\n' in v:
            raise ValueError(f'string {i} contains a newline (use the game\'s own markup instead)')
    if doc['count'] < len(lines):
        raise ValueError(f'count {doc["count"]} < {len(lines)} lines: the game would write past its table')
    if doc['count'] > 0xffff:
        raise ValueError('count does not fit in 16 bits')
    return struct.pack('<H', doc['count']) + ''.join(v + '\n' for v in lines).encode('utf-8') + \
        doc.get('tail', '').encode('utf-8')


def main():
    if len(sys.argv) < 3 or sys.argv[1] not in ('extract', 'pack', 'roundtrip'):
        print(__doc__)
        sys.exit(2)
    cmd = sys.argv[1]
    if cmd == 'extract':
        doc = parse(open(sys.argv[2], 'rb').read())
        with open(sys.argv[3], 'w', encoding='utf-8', newline='\n') as f:
            json.dump(doc, f, ensure_ascii=False, indent=1)
    elif cmd == 'pack':
        open(sys.argv[3], 'wb').write(build(json.load(open(sys.argv[2], encoding='utf-8'))))
    else:
        bad = 0
        for path in sys.argv[2:]:
            data = open(path, 'rb').read()
            out = build(json.loads(json.dumps(parse(data))))
            print(f'{path}: {len(data)} bytes, rebuilt {len(out)} bytes, identical: {out == data}')
            bad += out != data
        sys.exit(1 if bad else 0)


if __name__ == '__main__':
    main()
