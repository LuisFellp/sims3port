#!/usr/bin/env python3
"""fonts/fonts.group.bin (compiled Marmalade resource group) <-> folder with JSON + PNG pages.
Format: docs/formats/fonts_group.md.

  fontgroup.py extract fonts.group.bin OUTDIR     group.json + <font>/page<i>.png + <font>/glyphs.json
  fontgroup.py pack OUTDIR fonts.group.bin        sizes are recomputed
  fontgroup.py roundtrip fonts.group.bin          extract + pack in a temp folder, compare byte for byte

Decoded: the group/list/resource framing, the font names (djb2 hashes), and every font page image
(CIwImage::Format 0x24 = PALETTE4_ABGR_4444, 4-bit indices, low nibble first, 16-entry u16 palette;
0x05 = RGBA_4444). The glyph tables after the pages go to <font>/glyphs.json: per-page values, the character
ranges (char -> glyph) and per glyph advance, width, x, y. Kept as raw bytes: header fields not understood,
glyph bits outside the known fields, and the shader technique resource. Edit the PNGs: palette pages are saved as indexed PNG
(the indices are what the game reads); if saved as RGBA they are mapped back to the nearest palette entry.
"""
import json
import os
import shutil
import struct
import sys
import tempfile

from PIL import Image

KNOWN = ['ResGroupMembers', 'ResGroupResources', 'CIwGxFont', 'CIwGxShaderTechnique', 'textShader'] + \
    [f'font_{i}' for i in range(4, 64)]


def djb2(s):  # Marmalade's name hash (matches CIwGxFont, ResGroupResources... in this file)
    h = 5381
    for c in s.lower().encode():
        h = (h * 33 + c) & 0xffffffff
    return h


NAMES = {djb2(n): n for n in KNOWN}
FONT = djb2('CIwGxFont')
PAGE_MAGIC = b'\x0c\x43\x04\x00\x00\x00\x00\x00\x80\x45\x00\x00\x80\x45'


def u32(b, o):
    return struct.unpack_from('<I', b, o)[0]


def hx(b):
    return b.hex()


def name(h):
    return NAMES.get(h, f'{h:08x}')


def parse_font(b):
    """b = one CIwGxFont resource without its size field."""
    nh = u32(b, 0)
    pre = b[4:14]                      # 8 zero bytes + 00 04 (meaning unknown)
    npages = u32(b, 14)
    o = 18
    pages = []
    for _ in range(npages):
        if b[o + 4:o + 18] != PAGE_MAGIC:
            raise ValueError(f'{name(nh)}: page header not found at +{o:#x}')
        fmt = b[o + 18]
        w, h, pitch = struct.unpack_from('<HHH', b, o + 21)
        head = b[o:o + 31]
        o += 31
        pix = b[o:o + h * pitch]
        o += h * pitch
        pal = b''
        if fmt == 0x24:
            pal = b[o:o + 32]
            o += 32
        elif fmt != 0x05:
            raise ValueError(f'{name(nh)}: unknown page format {fmt:#x}')
        trail = b[o:o + 1]
        o += 1
        pages.append({'head': head, 'fmt': fmt, 'w': w, 'h': h, 'pitch': pitch, 'pix': pix, 'pal': pal,
                      'trail': trail})
    return {'hash': nh, 'pre': pre, 'pages': pages, 'glyphs': b[o:]}


def parse(data):
    if u32(data, 6) != djb2('ResGroupMembers') or u32(data, 0x18) != djb2('ResGroupResources'):
        raise ValueError('not a resource group with members/resources blocks at 0x6/0x18')
    msize = u32(data, 0x0a)
    members = data[0x0e:0x0a + msize]
    ro = 0x0a + msize                  # ResGroupResources hash
    rsize = u32(data, ro + 4)
    end = ro + 4 + rsize
    nlists = u32(data, ro + 8)
    o = ro + 12
    lists = []
    for _ in range(nlists):
        cls, count = u32(data, o), u32(data, o + 4)
        flags = data[o + 8:o + 10]
        o += 10
        items = []
        for _ in range(count):
            sz = u32(data, o)
            items.append(data[o + 4:o + sz])
            o += sz
        lists.append({'class': cls, 'flags': flags, 'items': items})
    if o != end:
        raise ValueError(f'resources end at {o:#x}, block says {end:#x}')
    return {'head': data[:6], 'members': members, 'lists': lists, 'tail': data[end:]}


def build(g):
    out = bytearray(g['head'])
    out += struct.pack('<I', djb2('ResGroupMembers'))
    out += struct.pack('<I', 4 + len(g['members'])) + g['members']
    out += struct.pack('<I', djb2('ResGroupResources'))
    body = bytearray(struct.pack('<I', len(g['lists'])))
    for l in g['lists']:
        body += struct.pack('<II', l['class'], len(l['items'])) + l['flags']
        for it in l['items']:
            body += struct.pack('<I', 4 + len(it)) + it
    out += struct.pack('<I', 4 + len(body)) + body
    out += g['tail']
    return bytes(out)


# (name, first bit, bits). adv = pen advance, w = width cut from the page (in-game tests in the spec).
# Field widths are the gaps between the observed fields; the upper bits are always 0 in the shipped file.
GLYPH_FIELDS = (('adv', 0, 13), ('w', 13, 16), ('x', 29, 15), ('y', 44, 16))
GLYPH_MASK = sum(((1 << n) - 1) << lo for _, lo, n in GLYPH_FIELDS)


def parse_glyphs(b, npages):
    """Tail of a CIwGxFont after its pages. See docs/formats/fonts_group.md."""
    o = 4 * npages
    pages = [list(struct.unpack_from('<HH', b, 4 * i)) for i in range(npages)]
    nglyph = struct.unpack_from('<H', b, o)[0]
    mid = b[o + 2:o + 14]                       # 01 01|01 00, u32 0, u16 0, u32 1 (not understood)
    nr = u32(b, o + 14)
    o += 18
    ranges = []
    for _ in range(nr):
        g, c, ch = struct.unpack_from('<HHI', b, o)
        ranges.append({'glyph': g, 'count': c, 'char': ch})
        o += 8
    n = u32(b, o)
    o += 4
    glyphs = []
    for i in range(n):
        v = int.from_bytes(b[o:o + 10], 'little')
        e = {k: (v >> lo) & ((1 << bits) - 1) for k, lo, bits in GLYPH_FIELDS}
        if v & ~GLYPH_MASK:
            e['other_bits'] = hex(v & ~GLYPH_MASK)
        glyphs.append(e)
        o += 10
    return {'pages': pages, 'glyph_count': nglyph, 'mid': hx(mid), 'ranges': ranges, 'glyphs': glyphs,
            'tail': hx(b[o:])}


def build_glyphs(j):
    b = bytearray()
    for a, c in j['pages']:
        b += struct.pack('<HH', a, c)
    b += struct.pack('<H', j['glyph_count']) + bytes.fromhex(j['mid'])
    b += struct.pack('<I', len(j['ranges']))
    for r in j['ranges']:
        b += struct.pack('<HHI', r['glyph'], r['count'], r['char'])
    b += struct.pack('<I', len(j['glyphs']))
    for e in j['glyphs']:
        v = int(e.get('other_bits', '0'), 16)
        for k, lo, bits in GLYPH_FIELDS:
            if not 0 <= e[k] < 1 << bits:
                raise ValueError(f'glyph field {k}={e[k]} does not fit in {bits} bits')
            v |= e[k] << lo
        b += v.to_bytes(10, 'little')
    return bytes(b + bytes.fromhex(j['tail']))


def build_font(f):
    b = bytearray(struct.pack('<I', f['hash']) + f['pre'] + struct.pack('<I', len(f['pages'])))
    for p in f['pages']:
        b += p['head'] + p['pix'] + p['pal'] + p['trail']
    return bytes(b + f['glyphs'])


def glyphs_json(j):  # one glyph / range per line
    lines = ['{', f' "pages": {json.dumps(j["pages"])},', f' "glyph_count": {j["glyph_count"]},',
             f' "mid": "{j["mid"]}",', ' "ranges": [']
    lines += [f'  {json.dumps(r)}' + (',' if i < len(j['ranges']) - 1 else '') for i, r in enumerate(j['ranges'])]
    lines += [' ],', ' "glyphs": [']
    lines += [f'  {json.dumps(e)}' + (',' if i < len(j['glyphs']) - 1 else '') for i, e in enumerate(j['glyphs'])]
    lines += [' ],', f' "tail": "{j["tail"]}"', '}']
    return '\n'.join(lines) + '\n'


def pal_rgba(pal):
    # u16 LE entries; preview assumes alpha in the top nibble (the font palettes are white with 16 alphas).
    out = []
    for i in range(16):
        v = struct.unpack_from('<H', pal, i * 2)[0]
        out.append(((v >> 8 & 15) * 17, (v >> 4 & 15) * 17, (v & 15) * 17, (v >> 12) * 17))
    return out


def row_bytes(p):
    return p['w'] * 2 if p['fmt'] == 0x05 else (p['w'] + 1) // 2


def padding(p):  # bytes between the end of a row and the pitch (empty in the shipped file)
    rb = row_bytes(p)
    return b''.join(p['pix'][y * p['pitch'] + rb:(y + 1) * p['pitch']] for y in range(p['h']))


def page_png(p, path):
    w, h, pitch = p['w'], p['h'], p['pitch']
    if p['fmt'] == 0x24:
        idx = bytearray()
        for y in range(h):
            row = bytearray()
            for b in p['pix'][y * pitch:y * pitch + (w + 1) // 2]:
                row += bytes((b & 15, b >> 4))
            idx += row[:w]
        im = Image.frombytes('P', (w, h), bytes(idx))
        pr = pal_rgba(p['pal'])
        im.putpalette([c for e in pr for c in e[:3]])
        im.info['transparency'] = bytes(e[3] for e in pr)
        im.save(path, transparency=bytes(e[3] for e in pr))
    else:  # 0x05: u16 LE per pixel, saved as RGBA with R = top nibble ... A = low nibble
        px = bytearray()
        for y in range(h):
            for x in range(w):
                v = struct.unpack_from('<H', p['pix'], y * pitch + x * 2)[0]
                px += bytes(((v >> 12) * 17, (v >> 8 & 15) * 17, (v >> 4 & 15) * 17, (v & 15) * 17))
        Image.frombytes('RGBA', (w, h), bytes(px)).save(path)


def pixels(im):
    return im.get_flattened_data() if hasattr(im, 'get_flattened_data') else im.getdata()


def png_page(p, path):
    im = Image.open(path)
    w, h, pitch = p['w'], p['h'], p['pitch']
    if im.size != (w, h):
        raise ValueError(f'{path}: size {im.size}, page is {w}x{h}')
    pix = bytearray(p['pix'])          # bytes outside the image width (pitch padding) are kept
    if p['fmt'] == 0x24:
        if im.mode == 'P':
            idx = list(pixels(im))
        else:
            pr = pal_rgba(p['pal'])
            idx = [min(range(16), key=lambda i: sum((a - b) ** 2 for a, b in zip(c, pr[i])))
                   for c in pixels(im.convert('RGBA'))]
        for y in range(h):
            for x in range(0, w, 2):
                lo = idx[y * w + x] & 15
                hi = idx[y * w + x + 1] & 15 if x + 1 < w else 0
                pix[y * pitch + x // 2] = lo | hi << 4
    else:
        for i, (r, g, b, a) in enumerate(pixels(im.convert('RGBA'))):
            y, x = divmod(i, w)
            v = round(r / 17) << 12 | round(g / 17) << 8 | round(b / 17) << 4 | round(a / 17)
            struct.pack_into('<H', pix, y * pitch + x * 2, v)
    p['pix'] = bytes(pix)


def extract(src, outdir):
    data = open(src, 'rb').read()
    g = parse(data)
    os.makedirs(outdir, exist_ok=True)
    doc = {'format': 'fonts_group', 'head': hx(g['head']), 'members': hx(g['members']), 'tail': hx(g['tail']),
           'lists': []}
    for l in g['lists']:
        jl = {'class': name(l['class']), 'class_hash': f"{l['class']:08x}", 'flags': hx(l['flags']), 'items': []}
        for it in l['items']:
            if l['class'] == FONT:
                f = parse_font(it)
                fn = name(f['hash'])
                os.makedirs(os.path.join(outdir, fn), exist_ok=True)
                jp = []
                for i, p in enumerate(f['pages']):
                    png = f'{fn}/page{i}.png'
                    page_png(p, os.path.join(outdir, png))
                    jp.append({'png': png, 'format': p['fmt'], 'width': p['w'], 'height': p['h'],
                               'pitch': p['pitch'], 'head': hx(p['head']), 'palette': hx(p['pal']),
                               'trail': hx(p['trail']),
                               'pitch_padding': hx(padding(p))})
                gj = parse_glyphs(f['glyphs'], len(f['pages']))
                if build_glyphs(gj) != f['glyphs']:
                    raise ValueError(f'{fn}: glyph table does not rebuild')
                with open(os.path.join(outdir, fn, 'glyphs.json'), 'w', encoding='utf-8', newline='\n') as fp:
                    fp.write(glyphs_json(gj))
                jl['items'].append({'name': fn, 'hash': f"{f['hash']:08x}", 'pre': hx(f['pre']), 'pages': jp,
                                    'glyphs': f'{fn}/glyphs.json'})
            else:
                jl['items'].append({'name': name(u32(it, 0)), 'raw': hx(it)})
        doc['lists'].append(jl)
    with open(os.path.join(outdir, 'group.json'), 'w', encoding='utf-8', newline='\n') as fp:
        json.dump(doc, fp, indent=1)


def pack(srcdir, dst):
    doc = json.load(open(os.path.join(srcdir, 'group.json'), encoding='utf-8'))
    lists = []
    for jl in doc['lists']:
        items = []
        for it in jl['items']:
            if 'raw' in it:
                items.append(bytes.fromhex(it['raw']))
                continue
            pages = []
            for jp in it['pages']:
                p = {'fmt': jp['format'], 'w': jp['width'], 'h': jp['height'], 'pitch': jp['pitch'],
                     'head': bytes.fromhex(jp['head']), 'pal': bytes.fromhex(jp['palette']),
                     'trail': bytes.fromhex(jp['trail'])}
                bpp_bytes = row_bytes(p)
                padw = p['pitch'] - bpp_bytes
                pad = bytes.fromhex(jp['pitch_padding'])
                pix = bytearray()
                for y in range(p['h']):
                    pix += bytes(bpp_bytes) + pad[y * padw:(y + 1) * padw]
                p['pix'] = bytes(pix)
                png_page(p, os.path.join(srcdir, jp['png']))
                pages.append(p)
            f = {'hash': int(it['hash'], 16), 'pre': bytes.fromhex(it['pre']), 'pages': pages,
                 'glyphs': build_glyphs(json.load(open(os.path.join(srcdir, it['glyphs']), encoding='utf-8')))}
            items.append(build_font(f))
        lists.append({'class': int(jl['class_hash'], 16), 'flags': bytes.fromhex(jl['flags']), 'items': items})
    g = {'head': bytes.fromhex(doc['head']), 'members': bytes.fromhex(doc['members']), 'lists': lists,
         'tail': bytes.fromhex(doc['tail'])}
    open(dst, 'wb').write(build(g))


def main():
    a = sys.argv[1:]
    if len(a) < 2 or a[0] not in ('extract', 'pack', 'roundtrip'):
        print(__doc__)
        sys.exit(2)
    if a[0] == 'extract':
        extract(a[1], a[2])
    elif a[0] == 'pack':
        pack(a[1], a[2])
    else:
        data = open(a[1], 'rb').read()
        tmp = tempfile.mkdtemp(prefix='fontgroup_')
        try:
            extract(a[1], tmp)
            pack(tmp, os.path.join(tmp, 'out.bin'))
            out = open(os.path.join(tmp, 'out.bin'), 'rb').read()
        finally:
            shutil.rmtree(tmp, ignore_errors=True)
        print(f'{a[1]}: {len(data)} bytes, rebuilt {len(out)} bytes, identical: {out == data}')
        sys.exit(0 if out == data else 1)


if __name__ == '__main__':
    main()
