import argparse
import glob
import math
import os
import struct
import sys
import zlib

from PIL import Image, ImageDraw, ImageFont

sys.dont_write_bytecode = True

import track_build as tb

AZ = math.radians(225.0)
EL = math.radians(35.0)
ZX = 2.0
PANEL = 1000
LIGHT = (-0.4, -0.3, 0.85)
THUMB = 64
ALPHA_MIN = 100
SEC_TABLE = 13
SEC_PLACE = 14
SEC_RIBBON = 15
ZONE_KIND = 7
GROUND_KIND = 1
CORNER_RADIUS_M = 250.0
CLOSE_RADIUS_M = 110.0
CLOSE_MARGIN_M = 60.0
CLOSE_STEP_M = 4.0
CLOSE_SNAP_M = 2.0
SCALE_A_M = 200
SCALE_C_M = 20
REFERENCE = 'france'
FMT_PVR = (0x40, 0)
PVR_4BPP = 0x19

BG_A = (58, 74, 52)
BG_B = (120, 150, 185)
BG_D = (16, 18, 22)
RED = (255, 40, 40)
CYAN = (0, 230, 255)
WHITE = (255, 255, 255)
YELLOW = (255, 220, 0)
GREY = (170, 170, 170)


def font(size):
    for f in ('arial.ttf', 'C:/Windows/Fonts/arial.ttf', 'DejaVuSans.ttf'):
        try:
            return ImageFont.truetype(f, size)
        except OSError:
            pass
    return ImageFont.load_default()


def unit(v):
    n = math.sqrt(sum(c * c for c in v)) or 1.0
    return tuple(c / n for c in v)


L = unit(LIGHT)


def twiddle(x, y, n):
    r = 0
    for i in range(n):
        r |= ((y >> i) & 1) << (2 * i) | ((x >> i) & 1) << (2 * i + 1)
    return r


def pvr_colour(c, hi):
    if hi:
        if c >> 31 & 1:
            return ((c >> 26 & 31) * 255 // 31, (c >> 21 & 31) * 255 // 31, (c >> 16 & 31) * 255 // 31, 255)
        return ((c >> 24 & 15) * 17, (c >> 20 & 15) * 17, (c >> 16 & 15) * 17, (c >> 28 & 7) * 36)
    if c >> 15 & 1:
        return ((c >> 10 & 31) * 255 // 31, (c >> 5 & 31) * 255 // 31, (c >> 1 & 15) * 17, 255)
    return ((c >> 8 & 15) * 17, (c >> 4 & 15) * 17, (c >> 1 & 7) * 36, (c >> 12 & 7) * 36)


def thumb(entry):
    zl, x = struct.unpack_from('<II', entry)
    f = x & 0xff
    d = zlib.decompress(entry[8:8 + zl])
    w, h = struct.unpack_from('<HH', d)
    if f == tb.TEX_RGBA:
        im = Image.frombytes('RGBA', (w, h), d[12:12 + w * h * 4])
        return im.resize((THUMB, THUMB), Image.BOX)
    if f in FMT_PVR:
        hsz, ph, pw, mips, flags, dsz = struct.unpack_from('<6I', d, 12)
        data = d[12 + hsz:]
        bw = 4 if flags & 0xff == PVR_4BPP else 8
        nbx, nby = pw // bw, ph // 4
        n = min(nbx, nby).bit_length() - 1
        im = Image.new('RGBA', (THUMB, THUMB))
        px = im.load()
        for j in range(THUMB):
            for i in range(THUMB):
                bx, by = i * nbx // THUMB, j * nby // THUMB
                if nbx == nby:
                    k = twiddle(bx, by, n)
                else:
                    k = twiddle(bx % (1 << n), by % (1 << n), n) + ((bx >> n) + (by >> n)) * (1 << 2 * n)
                c, = struct.unpack_from('<I', data, k * 8 + 4)
                a, b = pvr_colour(c, 0), pvr_colour(c, 1)
                px[i, j] = tuple((a[q] + b[q]) // 2 for q in range(4))
        return im
    return None


class Assets:
    def __init__(self, app, extra_mesh=(), extra_tex=()):
        self.mesh_raw = tb.pack_read(open(os.path.join(app, tb.enc('objects') + tb.HIRES + '.ba5'), 'rb').read(), True)
        self.tex_raw = tb.pack_read(open(os.path.join(app, tb.enc('textures') + tb.HIRES + '.ba4'), 'rb').read(), False)
        for p in extra_mesh:
            self.mesh_raw.update(tb.pack_read(open(p, 'rb').read(), True))
        for p in extra_tex:
            self.tex_raw.update(tb.pack_read(open(p, 'rb').read(), False))
        self.meshes = {}
        self.thumbs = {}

    def mesh(self, oid):
        if oid not in self.meshes:
            b = self.mesh_raw.get(oid)
            try:
                self.meshes[oid] = tb.mesh_read(b) if b and b[0] == 0x61 else None
            except (struct.error, IndexError, ValueError):
                self.meshes[oid] = None
        return self.meshes[oid]

    def pixels(self, tid):
        if tid not in self.thumbs:
            e = self.tex_raw.get(tid)
            im = thumb(e) if e else None
            self.thumbs[tid] = im.load() if im else None
        return self.thumbs[tid]


def rotate(q, v):
    x, y, z, w = q
    vx, vy, vz = v
    tx = 2 * (y * vz - z * vy)
    ty = 2 * (z * vx - x * vz)
    tz = 2 * (x * vy - y * vx)
    return (vx + w * tx + (y * tz - z * ty), vy + w * ty + (z * tx - x * tz), vz + w * tz + (x * ty - y * tx))


def sample(px, uvs):
    got = []
    pts = list(uvs) + [(sum(u for u, _ in uvs) / 3, sum(v for _, v in uvs) / 3)]
    for u, v in pts:
        c = px[int((u % 1.0) * (THUMB - 0.001)), int((v % 1.0) * (THUMB - 0.001))]
        if c[3] >= ALPHA_MIN:
            got.append(c)
    if not got:
        return None
    return tuple(sum(c[i] for c in got) // len(got) for i in range(3))


def triangles(recs, assets):
    out = []
    for p in recs:
        if p['tail'][0] == ZONE_KIND:
            continue
        m = assets.mesh(p['id'])
        if m is None:
            continue
        w = [tuple(a + b for a, b in zip(rotate(p['q'], v), p['pos'])) for v in m['pos']]
        ids = m['ids']
        iuv = ids.index(0x0d) if 0x0d in ids else None
        icol = ids.index(0x0b) if 0x0b in ids else None
        for tex, tris in m['subs']:
            px = assets.pixels(tex[0]) if tex else None
            for t in tris:
                rgb = None
                if px is not None and iuv is not None and m['uv']:
                    rgb = sample(px, [m['uv'][c[iuv] % len(m['uv'])] for c in t])
                if rgb is None:
                    continue
                if icol is not None and m['col']:
                    vc = [m['col'][c[icol] % len(m['col'])] for c in t]
                    k = [sum(c[j] for c in vc) / (3 * 255.0) for j in range(3)]
                    rgb = tuple(min(255, int(rgb[j] * (0.35 + 0.65 * k[j]))) for j in range(3))
                out.append(((w[t[0][0]], w[t[1][0]], w[t[2][0]]), rgb))
    return out


def shade(tri, rgb):
    a, b, c = tri
    u = (b[0] - a[0], b[1] - a[1], b[2] - a[2])
    v = (c[0] - a[0], c[1] - a[1], c[2] - a[2])
    n = unit((u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]))
    k = 0.55 + 0.45 * abs(n[0] * L[0] + n[1] * L[1] + n[2] * L[2])
    return tuple(min(255, int(ch * k)) for ch in rgb)


def iso(p):
    x, y, z = p
    xr = x * math.cos(AZ) - y * math.sin(AZ)
    yr = x * math.sin(AZ) + y * math.cos(AZ)
    z *= ZX
    return xr, -(yr * math.sin(EL) + z * math.cos(EL)), yr * math.cos(EL) - z * math.sin(EL)


def top(p):
    return p[0], -p[1], -p[2]


class View:
    def __init__(self, proj, pts, pad=0.04, center=None, radius=None):
        self.proj = proj
        if center is not None:
            cx, cy, _ = proj(center)
            self.x0, self.x1, self.y0, self.y1 = cx - radius, cx + radius, cy - radius, cy + radius
        else:
            q = [proj(p) for p in pts]
            self.x0 = min(a for a, _, _ in q)
            self.x1 = max(a for a, _, _ in q)
            self.y0 = min(b for _, b, _ in q)
            self.y1 = max(b for _, b, _ in q)
        w = self.x1 - self.x0
        h = self.y1 - self.y0
        self.s = (1 - 2 * pad) * PANEL / max(w, h)
        self.ox = (PANEL - w * self.s) / 2 - self.x0 * self.s
        self.oy = (PANEL - h * self.s) / 2 - self.y0 * self.s

    def xy(self, p):
        a, b, d = self.proj(p)
        return a * self.s + self.ox, b * self.s + self.oy, d


def draw_tris(img, view, tris):
    dr = ImageDraw.Draw(img)
    items = []
    for t, rgb in tris:
        q = [view.xy(p) for p in t]
        xs = [a for a, _, _ in q]
        ys = [b for _, b, _ in q]
        if max(xs) < -50 or min(xs) > PANEL + 50 or max(ys) < -50 or min(ys) > PANEL + 50:
            continue
        items.append((sum(d for _, _, d in q) / 3, [(a, b) for a, b, _ in q], shade(t, rgb)))
    items.sort(key=lambda it: -it[0])
    for _, poly, col in items:
        dr.polygon(poly, fill=col)


def scale_bar(dr, view, metres, f):
    px = metres * tb.CM * view.s
    x0, y0 = 30, PANEL - 40
    dr.rectangle([x0 - 6, y0 - 26, x0 + px + 60, y0 + 14], fill=(0, 0, 0))
    dr.line([x0, y0, x0 + px, y0], fill=WHITE, width=4)
    dr.line([x0, y0 - 8, x0, y0 + 8], fill=WHITE, width=3)
    dr.line([x0 + px, y0 - 8, x0 + px, y0 + 8], fill=WHITE, width=3)
    dr.text((x0, y0 - 25), '%d m' % metres, fill=WHITE, font=f)


def label(dr, text, f):
    dr.rectangle([0, 0, PANEL, 34], fill=(0, 0, 0))
    dr.text((10, 5), text, fill=(255, 255, 0), font=f)


def poly_line(dr, view, pts, col, w, closed=False):
    q = [view.xy(p)[:2] for p in pts]
    if closed:
        q.append(q[0])
    dr.line(q, fill=col, width=w, joint='curve')


def ribbon_world(rb):
    out = []
    for x in rb['slices']:
        out.append([(-a * tb.RIBBON_UNIT, c * tb.RIBBON_UNIT, b * tb.RIBBON_UNIT) for a, b, c in x['pts']])
    return out


def bezier_pts(spline, steps=8):
    out = []
    for seg in spline:
        p = [seg[0:3], seg[3:6], seg[6:9], seg[9:12]]
        for k in range(steps):
            t = k / steps
            a, b, c, d = (1 - t) ** 3, 3 * t * (1 - t) ** 2, 3 * t * t * (1 - t), t ** 3
            out.append(tuple(a * p[0][i] + b * p[1][i] + c * p[2][i] + d * p[3][i] for i in range(3)))
    return out


def audit(secs, assets):
    rd = tb.rdver_read(secs[SEC_PLACE])
    rb = tb.ribbon_read(secs[SEC_RIBBON])
    recs = [p for p in rd['recs'] if p['tail'][0] != ZONE_KIND]
    uniq = sorted({p['id'] for p in recs})
    ms = {i: assets.mesh(i) for i in uniq}

    def nv(m):
        return len(m['pos'])

    def nt(m):
        return sum(len(t) for _, t in m['subs'])
    good = [i for i in uniq if ms[i]]
    tiles = [p for p in recs if p['tail'][0] == GROUND_KIND and ms[p['id']]]
    ext = []
    for p in tiles:
        w = [tuple(a + b for a, b in zip(rotate(p['q'], v), p['pos'])) for v in ms[p['id']]['pos']]
        ext.append(max(max(v[0] for v in w) - min(v[0] for v in w), max(v[1] for v in w) - min(v[1] for v in w)) / tb.CM)
    world = ribbon_world(rb)
    cen = [s[len(s) // 2] for s in world]
    n = len(cen)
    length = sum(math.dist(cen[i][:2], cen[(i + 1) % n][:2]) for i in range(n)) / tb.CM
    corner_n = straight_n = 0
    corner_m = straight_m = 0.0
    for i in range(n):
        p0, p1, p2 = cen[i - 1], cen[i], cen[(i + 1) % n]
        h1 = math.atan2(p1[1] - p0[1], p1[0] - p0[0])
        h2 = math.atan2(p2[1] - p1[1], p2[0] - p1[0])
        turn = abs((h2 - h1 + math.pi) % (2 * math.pi) - math.pi)
        seg = (math.dist(p0[:2], p1[:2]) + math.dist(p1[:2], p2[:2])) / (2 * tb.CM)
        d = math.dist(p1[:2], p2[:2]) / tb.CM
        if turn > 1e-6 and seg / turn < CORNER_RADIUS_M:
            corner_n += 1
            corner_m += d
        else:
            straight_n += 1
            straight_m += d
    cells = {c for p in recs for c in p['cells']}
    return dict(header_m=struct.unpack_from('<I', secs[0], 4)[0], length=length, placements=len(recs),
                zones=len(rd['recs']) - len(recs), unique=len(uniq),
                drawn_v=sum(nv(ms[p['id']]) for p in recs if ms[p['id']]), drawn_t=sum(nt(ms[p['id']]) for p in recs if ms[p['id']]),
                max_v=max(nv(ms[i]) for i in good), max_t=max(nt(ms[i]) for i in good),
                tiles=len(tiles), tile_max_t=max(nt(ms[p['id']]) for p in tiles), tile_max_m=max(ext), tile_avg_m=sum(ext) / len(ext),
                cells=len(cells), slices=n, per100=100 * n / length, corner=100 * corner_n / max(corner_m, 1e-6), corner_m=corner_m,
                straight=100 * straight_n / max(straight_m, 1e-6), straight_m=straight_m, rd_bytes=len(secs[SEC_PLACE]),
                rb_bytes=len(secs[SEC_RIBBON]), table_bytes=len(secs[SEC_TABLE]), file_bytes=sum(len(s) for s in secs),
                rd=rd, rb=rb)


def stat_lines(a, ref, names, files):
    def row(name, key, fmt='%d', limit=None):
        lim = '' if limit is None else '   limit %s' % (fmt % limit)
        return '%s: %s   (France %s)%s' % (name, fmt % a[key], fmt % ref[key], lim)
    lim = tb.LIMIT
    return [
        '#%s  (shown as "%s")' % (names[0], names[1]),
        'Length: ribbon %.0f m, header %d m   (France %.0f / %d)' % (a['length'], a['header_m'], ref['length'], ref['header_m']),
        row('Placed objects', 'placements', limit=lim['objects']),
        row('Unique meshes', 'unique'),
        row('Vertices drawn', 'drawn_v'),
        row('Triangles drawn', 'drawn_t', limit=lim['tris']),
        row('Max vertices per mesh', 'max_v', limit=lim['mesh_verts']),
        row('Max triangles per mesh', 'max_t', limit=lim['mesh_tris']),
        '#Ground tiles (road + terrain, kind 1)',
        row('Tiles', 'tiles'),
        row('Longest tile (m)', 'tile_max_m', '%.0f', limit=lim['tile_m']),
        row('Culling cells', 'cells', limit=lim['cells']),
        '#Ribbon (collision walls + driving surface)',
        row('Slices', 'slices', limit=lim['slices']),
        row('Slices per 100 m in corners', 'corner', '%.1f'),
        row('Slices per 100 m on straights', 'straight', '%.1f'),
        '#Block sizes (bytes)',
        row('Ribbon block', 'rb_bytes', limit=lim['ribbon_bytes']),
        row('Placement block', 'rd_bytes'),
        row('Start/grid/camera table', 'table_bytes'),
        row('Whole track file', 'file_bytes'),
        '#Add-on files',
    ] + ['%s: %d bytes' % kv for kv in sorted(files.items())]


def reference(app, assets):
    for path in glob.glob(os.path.join(app, '*.ba2')):
        if os.path.basename(path)[:-4] == tb.enc(REFERENCE):
            return audit(tb.ba2_read(open(path, 'rb').read()), assets)
    raise SystemExit('reference track not found')


def render(out, title, tris, a, spec, lines):
    f_big, f_mid, f_small = font(30), font(22), font(17)
    rb_world = ribbon_world(a['rb'])
    centre = [s[len(s) // 2] for s in rb_world]
    edge_r = [s[1] for s in rb_world]
    edge_l = [s[-2] for s in rb_world]
    wall_r = [s[0] for s in rb_world]
    wall_l = [s[-1] for s in rb_world]
    race = bezier_pts(a['rd']['splines'][0])
    road_fit = edge_r + edge_l
    sheet = Image.new('RGB', (2 * PANEL, 2 * PANEL + 50), (20, 20, 24))
    ImageDraw.Draw(sheet).text((12, 8), title, fill=WHITE, font=f_big)

    line = tb.Line([tuple(p) for p in spec['centreline']])
    s0 = spec['start']['s']
    half = spec['road']['width'] / 2

    def wpt(s, d):
        x, y = line.offset(s, d)
        z = tb.periodic_interp(spec['elevation'], s, line.length)
        return (x * tb.CM, y * tb.CM, z * tb.CM)

    pa = Image.new('RGB', (PANEL, PANEL), BG_A)
    va = View(top, road_fit, pad=0.08)
    draw_tris(pa, va, tris)
    da = ImageDraw.Draw(pa)
    poly_line(da, va, edge_r, RED, 2, closed=True)
    poly_line(da, va, edge_l, RED, 2, closed=True)
    poly_line(da, va, race, CYAN, 2, closed=True)
    da.line([va.xy(wpt(s0, half))[:2], va.xy(wpt(s0, -half))[:2]], fill=WHITE, width=6)
    a1 = va.xy(wpt(s0, 0))[:2]
    a2 = va.xy(wpt(s0 + 10, 0))[:2]
    ang = math.atan2(a2[1] - a1[1], a2[0] - a1[0])
    tip = (a1[0] + 70 * math.cos(ang), a1[1] + 70 * math.sin(ang))
    da.line([a1, tip], fill=WHITE, width=4)
    for sg in (-0.5, 0.5):
        da.line([tip, (tip[0] - 18 * math.cos(ang + sg), tip[1] - 18 * math.sin(ang + sg))], fill=WHITE, width=4)
    da.text((a1[0] - 120, a1[1] - 40), 'start line + direction', fill=WHITE, font=f_small)
    for k, s in enumerate(spec['sectors']):
        p = va.xy(wpt(s, half + 2))[:2]
        q = va.xy(wpt(s, -half - 2))[:2]
        da.line([p, q], fill=YELLOW, width=5)
        da.text((q[0] + 8, q[1] + 4), 'sector %d' % (k + 1), fill=YELLOW, font=f_small)
    for name, s in spec['landmarks'].items():
        c = va.xy(wpt(s, 0))[:2]
        da.text((c[0] + 10, c[1] - 10), name.replace('_', ' '), fill=WHITE, font=f_small)
    scale_bar(da, va, SCALE_A_M, f_small)
    label(da, 'A. Top-down: meshes, lake + pond + lawn, collision walls (red), AI racing line (cyan)', f_small)
    sheet.paste(pa, (0, 50))

    pb = Image.new('RGB', (PANEL, PANEL), BG_B)
    vb = View(iso, road_fit, pad=0.06)
    draw_tris(pb, vb, tris)
    label(ImageDraw.Draw(pb), 'B. Isometric 3D (azimuth 225, tilt 35, height x%.0f)' % ZX, f_small)
    sheet.paste(pb, (PANEL, 50))

    pit = spec['pit']
    side = 1 if pit['side'] == 'left' else -1
    mid = pit['range'][0] + ((pit['range'][1] - pit['range'][0]) % line.length) / 2
    pc = Image.new('RGB', (PANEL, PANEL), BG_B)
    vc = View(iso, None, center=wpt(mid, side * 10), radius=CLOSE_RADIUS_M * tb.CM * 0.75)
    draw_tris(pc, vc, tris)
    dc = ImageDraw.Draw(pc)
    lo = pit['range'][0] - CLOSE_MARGIN_M
    span = (pit['range'][1] - pit['range'][0]) % line.length + 2 * CLOSE_MARGIN_M
    samples = [wpt((lo + k * CLOSE_STEP_M) % line.length, 0)[:2] for k in range(int(span / CLOSE_STEP_M) + 1)]
    near = [k for k, c in enumerate(centre) if min(math.dist(c[:2], p) for p in samples) < tb.CM * CLOSE_SNAP_M]
    runs = []
    for k in near:
        if runs and k == runs[-1][-1] + 1:
            runs[-1].append(k)
        else:
            runs.append([k])
    for run in runs:
        poly_line(dc, vc, [wall_r[k] for k in run], RED, 4)
        poly_line(dc, vc, [wall_l[k] for k in run], RED, 4)
        poly_line(dc, vc, [centre[k] for k in run], CYAN, 2)
    dc.line([vc.xy(wpt(s0, half))[:2], vc.xy(wpt(s0, -half))[:2]], fill=WHITE, width=5)
    lane = [wpt(pit['range'][0] + k * ((pit['range'][1] - pit['range'][0]) % line.length) / 40, side * pit['lane_offset'])
            for k in range(41)]
    q = vc.xy(lane[20])[:2]
    dc.text((q[0] - 60, q[1] + 18), 'pit lane: scenery only, behind the wall', fill=WHITE, font=f_mid)
    scale_bar(dc, vc, SCALE_C_M, f_small)
    label(dc, 'C. Close-up: main straight and pit side, collision walls in red (no opening)', f_small)
    sheet.paste(pc, (0, PANEL + 50))

    pd = Image.new('RGB', (PANEL, PANEL), BG_D)
    dd = ImageDraw.Draw(pd)
    label(dd, 'D. Statistics (hires pack, variant 0) compared with France', f_small)
    y = 50
    for ln in lines:
        col = WHITE
        if ln.startswith('#'):
            ln = ln[1:]
            col = YELLOW
        dd.text((20, y), ln, fill=col, font=f_mid)
        y += 30
    sheet.paste(pd, (PANEL, PANEL + 50))
    sheet.save(out)


def pit_wall_check(a, spec):
    line = tb.Line([tuple(p) for p in spec['centreline']])
    pit = spec['pit']
    side = 1 if pit['side'] == 'left' else -1
    idx = 0 if side < 0 else -1
    world = ribbon_world(a['rb'])
    centre = [w[len(w) // 2] for w in world]
    span = (pit['range'][1] - pit['range'][0]) % line.length
    lane_in = pit['lane_offset'] - pit['lane_width'] / 2
    pit_pts = []
    for k in range(int(span) + 1):
        x, y = line.offset(pit['range'][0] + k, side * lane_in)
        pit_pts.append((x * tb.CM, y * tb.CM))
    near = sorted({min(range(len(centre)), key=lambda i: math.dist(centre[i][:2], p)) for p in pit_pts})
    wall = max(math.dist(world[i][idx][:2], centre[i][:2]) for i in near) / tb.CM
    return wall, lane_in, len(near)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('track', nargs='?', default='japan1')
    ap.add_argument('--app', default=tb.APP)
    ap.add_argument('--out', default=None)
    a = ap.parse_args()
    spec = tb.json.load(open(os.path.join(tb.TRACKS, a.track + '.json'), encoding='utf-8'))
    d = os.path.join(tb.OUT, a.track)
    secs = tb.ba2_read(open(os.path.join(d, a.track + '.ba2'), 'rb').read())
    assets = Assets(a.app, [os.path.join(d, a.track + tb.HIRES + '.ba5')], [os.path.join(d, a.track + tb.HIRES + '.ba4')])
    au = audit(secs, assets)
    ref = reference(a.app, assets)
    names = tb.name_read(secs[tb.NAME_FIRST])
    files = {f: os.path.getsize(os.path.join(d, f)) for f in sorted(os.listdir(d)) if f.startswith(a.track + '.') or f.startswith(a.track + tb.HIRES)}
    wall, lane_in, n = pit_wall_check(au, spec)
    lines = stat_lines(au, ref, [a.track, names[0]], files)
    lines.insert(1, 'Pit side: wall at most %.1f m from centre, pit lane starts at %.1f m (%d slices)' % (wall, lane_in, n))
    tris = triangles(au['rd']['recs'], assets)
    out = a.out or os.path.join(tb.ROOT, 'build', 'preview_%s.png' % a.track)
    render(out, '%s ("%s", add-on track, hires pack, variant 0): preview' % (a.track, names[0]), tris, au, spec, lines)
    print('saved', out, len(tris), 'triangles drawn')


if __name__ == '__main__':
    main()
