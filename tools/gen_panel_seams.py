"""Generate src/generated/panel_seams.inc: UV fixes for the 9-slice HUD panels in anim2d.m3g.

The game draws its panels (Options, lists, dialogs) as 9-slice pieces cut from the HUD atlases
(texture_quad_hud_group*.m3g). Each piece is a Mesh in anim2d.m3g whose texcoords are int16 in 1/1024
atlas units (VertexBuffer texcoord scale 1/1024, bias 0). On some panels the UVs stop a few texels
short of the art on both sides of a seam: e.g. the Options panel (meshes 1071..1079) cuts the corner at
u=47 and starts the middle at u=55, while the HighRes atlas has art up to texel 49, a transparent
gutter at 50..51 and art again from 52. The art in between is skipped, so curved borders jump at the
seams (a few pixels at HighRes). LowRes has the gutter elsewhere (u 50..53), so the fix is per
resolution.

For every seam (two meshes with the same perpendicular UV range and a 4..12 unit gap) this finds the
transparent gutter inside the gap in the atlas, and moves both UV edges to half a texel before it. The
affected meshes switch to 1/2048 units (values doubled) so the half texel is representable.

Usage: python tools/gen_panel_seams.py GAME_DIR [OUT]   (GAME_DIR holds obbx/assets/{HighRes,LowRes}/res.dz)
"""
import os
import struct
import sys
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import dz_extract  # noqa: E402

MAGIC = b'\xabJSR184\xbb\r\n\x1a\n'


def objects(b):
    assert b[:12] == MAGIC
    p, idx, out = 12, 1, []
    while p < len(b):
        comp, total, _unc = struct.unpack_from('<BII', b, p)
        data = b[p + 9:p + total - 4]
        if comp == 1:
            data = zlib.decompress(data)
        q = 0
        while q < len(data):
            t, ln = struct.unpack_from('<BI', data, q)
            out.append((idx, t, data[q + 5:q + 5 + ln]))
            idx += 1
            q += 5 + ln
        p += total
    return out


def skip_obj3d(d, q=0):
    uid, = struct.unpack_from('<I', d, q)
    q += 4
    n, = struct.unpack_from('<I', d, q)
    q += 4 + 4 * n
    n, = struct.unpack_from('<I', d, q)
    q += 4
    for _ in range(n):
        q += 4
        ln, = struct.unpack_from('<I', d, q)
        q += 4 + ln
    return uid, q


def meshes(b):
    """uid -> (u0, u1, v0, v1) for single-texcoord meshes in 1/1024 units; plus sharing info."""
    va, vb, mesh = {}, {}, {}
    for i, t, d in objects(b):
        if t == 20:
            _, q = skip_obj3d(d)
            cs, cc, enc = d[q], d[q + 1], d[q + 2]
            n, = struct.unpack_from('<H', d, q + 3)
            q += 5
            fmt = {1: 'b', 2: 'h'}[cs]
            vals, prev = [], [0] * cc
            for _ in range(n):
                v = list(struct.unpack_from('<' + fmt * cc, d, q))
                q += cs * cc
                if enc:
                    v = [a + x for a, x in zip(prev, v)]
                    prev = v
                vals.append(v)
            va[i] = (cs, vals)
        elif t == 21:
            _, q = skip_obj3d(d)
            q += 4 + 4 + 16 + 4 + 4  # default colour, positions ref, bias, scale, normals ref, colours ref
            n, = struct.unpack_from('<I', d, q)
            q += 4
            tcs = []
            for _ in range(n):
                ref, b0, b1, b2, sc = struct.unpack_from('<Iffff', d, q)
                q += 20
                tcs.append((ref, (b0, b1, b2), sc))
            vb[i] = tcs
        elif t == 14:
            uid, q = skip_obj3d(d)
            if d[q]:
                q += 40
            q += 1
            if d[q]:
                q += 64
            q += 1 + 3 + 4
            if d[q]:
                q += 10
            q += 1
            ref, = struct.unpack_from('<I', d, q)
            mesh[uid] = ref
    vb_users, va_users = {}, {}
    for uid, ref in mesh.items():
        vb_users.setdefault(ref, []).append(uid)
        if len(vb[ref]) == 1:
            va_users.setdefault(vb[ref][0][0], []).append(uid)
    rects = {}
    for uid, ref in mesh.items():
        if len(vb[ref]) != 1:
            continue
        tref, bias, sc = vb[ref][0]
        cs, vals = va[tref]
        if cs != 2 or bias != (0.0, 0.0, 0.0) or sc != 1 / 1024 or len(vals) != 4:
            continue
        if len(vb_users[ref]) > 1 or len(va_users[tref]) > 1:
            continue  # shared arrays: leave alone
        us, vs = [v[0] for v in vals], [v[1] for v in vals]
        rects[uid] = (min(us), max(us), min(vs), max(vs))
    return rects


def atlases(res_files):
    out = []
    for name in sorted(res_files):
        if not (name.lower().startswith('texture_quad_hud_group') and name.lower().endswith('.m3g')):
            continue
        for _i, t, d in objects(res_files[name]):
            if t != 10:
                continue
            _, q = skip_obj3d(d)
            fmt, mut, w, h = struct.unpack_from('<BBII', d, q)
            q += 10
            if mut or fmt != 100 or w != h:  # RGBA only
                continue
            ln, = struct.unpack_from('<I', d, q)
            q += 4 + ln
            ln, = struct.unpack_from('<I', d, q)
            q += 4
            px = d[q:q + ln]
            alpha = [px[r * w * 4 + 3:(r + 1) * w * 4:4] for r in range(h)]  # row = GL t texel (data row 0 = t 0)
            out.append((name, w, alpha))
    return out


def seam_in_atlas(rects, a, b, axis, atlas):
    """How the gap between meshes a and b looks in this atlas: None (pieces are not art here),
    ('solid',) (art all through the gap) or ('gutter', a_new, b_new) with the new edges in 1/2048 units."""
    _name, S, alpha = atlas
    k = S / 1024  # texels per unit
    ra, rb = rects[a], rects[b]
    # both pieces must be art in this atlas (the meshes do not say which atlas they use)
    for r in (ra, rb):
        rows = range(int(r[2] * k), int(r[3] * k))
        cols = range(int(r[0] * k), int(r[1] * k))
        n = sum(1 for y in rows for x in cols if alpha[y][x])
        if not rows or not cols or n < 0.1 * len(rows) * len(cols):
            return None
    lo, hi = (ra[1], rb[0]) if axis == 0 else (ra[3], rb[2])
    p0, p1 = (ra[2], ra[3]) if axis == 0 else (ra[0], ra[1])
    t0, t1 = int(p0 * k), int(p1 * k)

    def opaque(t):  # any non-zero alpha along the perpendicular band at texel t of the seam axis
        if axis == 0:
            return any(alpha[r][t] for r in range(t0, t1))
        return any(alpha[t][c] for c in range(t0, t1))

    first, last = int(lo * k), int((hi * k) - 1e-9)
    clear = [t for t in range(first, last + 1) if not opaque(t)]
    if not clear:
        return ('solid',)
    if clear != list(range(clear[0], clear[-1] + 1)):
        return None  # more than one gutter
    g0, g1 = clear[0], clear[-1]

    def a_at(t, i):  # alpha at texel t of the seam axis, i-th texel across the band
        return alpha[i][t] if axis == 0 else alpha[t][i]

    def fringe(t, inner):  # t is a see-through edge of the art: weaker alpha than its inner neighbour
        rows = [i for i in range(t0, t1) if a_at(inner, i) == 255]
        return bool(rows) and sum(1 for i in rows if a_at(t, i) < 248) > len(rows) // 2

    # The art next to the gutter can end in a half-transparent column (e.g. Options panel u=425, alpha
    # 240): stopping on it lets the background show through as a thin line, so count it as gutter.
    for _ in range(2):
        if g0 - 2 >= first and fringe(g0 - 1, g0 - 2):
            g0 -= 1
        if g1 + 2 <= last and fringe(g1 + 1, g1 + 2):
            g1 += 1
    if g0 - 1 < first or g1 + 1 > last or not opaque(g0 - 1) or not opaque(g1 + 1):
        return None  # no art between the UV edge and the gutter: nothing skipped
    half = int(1024 / S)  # half a texel in 1/2048 units
    a_new = int(round(2 * g0 / k)) - half
    b_new = int(round(2 * (g1 + 1) / k)) + half
    if a_new <= 2 * lo or b_new >= 2 * hi:
        return None
    return ('gutter', a_new, b_new)


def main():
    game = sys.argv[1]
    out = sys.argv[2] if len(sys.argv) > 2 else os.path.join(os.path.dirname(__file__), '..', 'src', 'generated',
                                                               'panel_seams.inc')
    lines = []
    for res in ('HighRes', 'LowRes'):
        d = open(os.path.join(game, 'obbx', 'assets', res, 'res.dz'), 'rb').read()
        files = {e['path'].split('/')[-1]: dz_extract.read_entry(d, e) for e in dz_extract.parse(d)['entries']
                 if e['path'].lower().endswith('.m3g')}
        rects = meshes(files['anim2d.m3g'])
        ats = atlases(files)
        # Seams are grouped by grid line (axis and both UV edges): every piece along a line must get the same
        # new edges, or rows/columns of a panel would map the art differently and step anyway.
        groups = {}
        for a, ra in rects.items():
            for b, rb in rects.items():
                if a != b and ra[2:] == rb[2:] and 4 <= rb[0] - ra[1] <= 12:
                    groups.setdefault((0, ra[1], rb[0]), []).append((a, b))
                if a != b and ra[:2] == rb[:2] and 4 <= rb[2] - ra[3] <= 12:
                    groups.setdefault((1, ra[3], rb[2]), []).append((a, b))
        fixes = {}  # uid -> {(axis, old): new}
        used = {}
        for (axis, lo, hi), seams in sorted(groups.items()):
            per_seam = [[(at[0], r) for at in ats for r in [seam_in_atlas(rects, a, b, axis, at)] if r]
                        for a, b in seams]
            gutters = {r for found in per_seam for _, r in found if r[0] == 'gutter'}
            if len(gutters) != 1:
                continue  # no gutter anywhere on this line, or atlases disagree
            g = next(iter(gutters))
            if not all(any(r == g or r == ('solid',) for _, r in found) for found in per_seam):
                continue  # a piece on this line is in no atlas we understand: leave the line alone
            for found in per_seam:
                name = next(n for n, r in found if r == g or r == ('solid',))
                used[name] = used.get(name, 0) + 1
            for a, b in seams:
                fixes.setdefault(a, {})[(axis, lo)] = g[1]
                fixes.setdefault(b, {})[(axis, hi)] = g[2]
        lines.append(f'// {res}: {len(fixes)} meshes')
        print(res, 'seams per atlas:', used)
        for uid in sorted(fixes):
            for (axis, old), new in sorted(fixes[uid].items()):
                lines.append(f'{{k{res}, {uid}, {axis}, {old}, {new}}},')
    with open(out, 'w', newline='\n') as f:
        f.write('// Generated by tools/gen_panel_seams.py from the game\'s HighRes/LowRes res.dz. Do not edit.\n')
        f.write('// {resolution, mesh user id, axis (0 = u, 1 = v), old edge (1/1024), new edge (1/2048)}\n')
        f.write('\n'.join(lines) + '\n')
    print(f'{out}: {sum(1 for l in lines if l.startswith("{"))} edges')


if __name__ == '__main__':
    main()
