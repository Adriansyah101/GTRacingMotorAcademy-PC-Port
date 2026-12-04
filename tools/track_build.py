import argparse
import bisect
import json
import math
import os
import random
import struct
import sys
import zlib

from PIL import Image, ImageDraw

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TRACKS = os.path.join(ROOT, 'tools', 'tracks')
OUT = os.path.join(ROOT, 'build', 'track')
APP = os.path.join(ROOT, 'GTRacingFreemiumHD.app')

CM = 100.0
RIBBON_UNIT = 8.0
SECTIONS = 39
QUALITIES = 2
VARIANTS = 4
REVERSE_BIT = 1
GROUP = 3
SPRITE_MENU = 25
SPRITE_MAP = 26
NAME_FIRST = 27
LANGUAGES = 11
TAIL_SECTION = 38
FILE_ALIGN = 32
LAST_INDEX = 0xffff
TEXT_ALIGN = 32
TEX_RGBA = 0x0c

LIMIT = dict(tris=20056, mesh_tris=1378, mesh_verts=753, objects=419, tile_m=251.0, cells=112, slices=189,
             ribbon_bytes=17967)

TEX = dict(asphalt=2400, kerb=14004, grass=2019, gravel=2404, barrier=2411, concrete=11404, water=11401)
SURF = dict(asphalt=0, wall=1, gravel=2, grass=3, kerb=6)
OBJ = dict(grandstand_large=4005, grandstand_small=4005, pit_building=4002, footbridge=1024, light_pole=4203,
           concrete_block=13040, cone=13010, crowd=3000, chevron=4019, hill_a=4046, hill_b=4047,
           control_tower=1027, billboard=4478, floodlight=5100, paddock_building=1028, truck=1484, van=1386,
           gantry=1020, flags=2296, marshal_tower=1030, power_line=8326)
FRONT = {4002: -1, 4005: 1}
TREES = (4204, 4205, 4206, 4300, 4301, 4302)
HIRES = 'HIK0TAEZUK'

KIND_GRID = 0
KIND_START = 1
KIND_SECTOR = 2
KIND_CAMERA = 5
KIND_SWITCH = 6
KIND_HIGH_CAMERA = 8
KIND_GRID_BACK = 9
KIND_FLYBY = 10
WP_BOX = 500.0
WP_DROP_Z = 9000.0
LINK_LEFT = 2
LINK_RIGHT = 3
CAMERA_ZOOM = 500
SKY_SET = (1496, 20701, 20700)
SKY_SET_LIT = (2496, 20000, 20001)
FOG_DEFAULT = -2

PLACE_SCENERY = 0
PLACE_GROUND = 1
MESH_FLAGS = 3
STRIP = 0x98
RIBBON_SURFACE_POINTS = 7
RIBBON_POINTS = RIBBON_SURFACE_POINTS + 2
RIBBON_WALL_TOP = 0.7
SHADE = (250, 250, 250)
SHADE_BRIDGE = (168, 168, 176)
RDVER_VERSION = 5
RDVER_VEC = 4
RDVER_SPLINES = 3
SPLINES = 4
RDVER_NO_CELLS = 2
SUN_DISTANCE = 1500.0

SLICE_MIN_M = 4.5
SLICE_MAX_M = 16.0
SLICE_RADIUS_K = 0.2
SLICE_TARGET = 185
VIS_MIN_M = 3.0
VIS_MAX_M = 9.0
VIS_RADIUS_K = 0.16
TILE_SAMPLES = 32
TERRAIN_SPAN = 15
SHORE_M = 4.0
GROUND_BAND_M = 0.3
LEVEL_STEP_M = 5
REFINE = 3
SHORE_SNAP_K = 0.5
SNAP_MIN_CROSS = 0.5
CORRIDOR_M = 12.0
BED_START = 0.15
BED_SLOPE = 0.2
WATER_SKIRT = 2.0
WATER_MITRE = 0.5
WATER_TOLERANCE = 0.5
OWN_SEARCH_M = 60
OWN_GAP_M = 40.0
TILE_MAX_M = 215.0
RAMP_M = 15.0
DENSE_M = 0.5
SPLINE_SEGMENTS = 48
RACING_SHIFT_MAX = 3.6
RACING_SMOOTH_M = 30.0
CAMERA_SPACING_M = 110.0
CAMERA_SHIFTS_M = (0.0, 10.0, -10.0, 20.0, -20.0, 30.0)
CAMERA_OUT_M = (4.0, 10.0, 16.0)
CAMERA_CLEAR_M = 10.0
OBJECT_BLOCK_SIZE = 1000
SWITCH_LEAD_M = 45.0
CAMERA_HEIGHT = 4.0
HIGH_CAMERAS = 8
HIGH_CAMERA_HEIGHT = 28.0
FLYBY_HEIGHT = 38.0
BACK_GRID_M = 100.0
UV_ROAD_M = 12.0
UV_KERB_M = 4.0
UV_GROUND_M = 8.0
UV_WATER_M = 24.0
KERB_V = (0.30, 0.48)
EDGE_V = (0.0, 0.10)
ROAD_V = (0.10, 0.46)
LINE_V = (0.78, 0.92)
LINE_WIDTH = 1.0
LINE_LIFT = 0.02
KERB_LIFT = 0.03
WALL_THICK = 0.4
COL_GROUND = (255, 255, 255)
COL_WALL = (226, 226, 232)
COL_WATER = (235, 240, 255)
PIT_LIFT = 0.02
BRIDGE_CLEAR_M = 13.8
BRIDGE_ZONE_M = 10.0
BRIDGE_SHADE_M = 3.0
PIT_END_BLOCKS = 2
PIT_END_CONES = 3

MENU_SIZE = 512
MAP_SIZE = 128
MENU_PICTURE = (4, 3, 480, 290)
MENU_OUTLINE = (200, 129)
MENU_SMALL = (47, 63)
MENU_DOT = 14
MENU_FLAG = (80, 47)
MENU_FRAMES = 120
MAP_TOP = 20
MAP_DOTS = ((0, 0, 1, 1), (0, 0, 7, 7), (0, 10, 9, 9))
SPRITE_VERSION = 0x03df
SPRITE_FLAGS = 0x10531
ANIM_STEP = 2

COLOR_CLEAR = (0, 0, 0, 0)
MAP_GLOW_ALPHA = 90
MAP_GLOW_WIDTH = 5
MAP_LINE_WIDTH = 3
MAP_TICK = 5.0
COLOR_DOT = (255, 196, 0)
COLOR_DOT2 = (214, 0, 24)
COLOR_GRASS = (112, 168, 72)
COLOR_GRASS2 = (96, 150, 62)
COLOR_WATER = (78, 146, 214)
COLOR_ROAD = (88, 88, 94)
COLOR_KERB = (220, 40, 40)
COLOR_WHITE = (255, 255, 255)
COLOR_FLAG = (188, 0, 45)


def enc(name):
    code = dict(a='BU', b='BW', c='C4', d='DS', e='EZ', f='FA', g='GO', h='HI', i='K0', j='LO', k='MP', l='NN', m='QY',
                n='RA', o='RE', p='RO', q='SI', r='TA', s='UK', t='VW', u='WU', v='WV', w='XA', x='Y3', y='ZX', z='ZZ')
    return ''.join(code[c] for c in name)


def pack_write(items, wide):
    items = sorted(items.items())
    fmt = '<II' if wide else '<IH'
    out = bytearray(struct.pack('<H', len(items) + 1))
    off = 0
    for key, data in items:
        out += struct.pack(fmt, off, key)
        off += len(data)
    out += struct.pack(fmt, off, 0xffffffff if wide else 0xffff)
    for _, data in items:
        out += data
    return bytes(out)


def pack_read(b, wide):
    n, = struct.unpack_from('<H', b, 0)
    fmt = '<II' if wide else '<IH'
    size = 8 if wide else 6
    es = [struct.unpack_from(fmt, b, 2 + size * i) for i in range(n)]
    hdr = 2 + size * n
    return {key: b[hdr + off:hdr + es[i + 1][0]] for i, (off, key) in enumerate(es[:-1])}


def align(b, n):
    return b + b'\0' * (-len(b) % n)


def tex_entry(rgba_rows_top_down, w, h):
    rows = [rgba_rows_top_down[y * w * 4:(y + 1) * w * 4] for y in range(h)]
    data = b''.join(reversed(rows))
    inner = struct.pack('<HHHHI', w, h, 8, 1, len(data)) + data
    z = zlib.compress(inner, 9)
    return align(struct.pack('<II', len(z), len(data) | TEX_RGBA) + z, TEXT_ALIGN)


def ba2_read(b):
    n, = struct.unpack_from('<H', b, 0)
    es = [struct.unpack_from('<IH', b, 2 + 6 * k) for k in range(n)]
    hdr = 2 + 6 * n
    return [b[hdr + es[k][0]:hdr + (es[k + 1][0] if k + 1 < n else len(b) - hdr)] for k in range(n)]


def ba2_write(secs):
    out = bytearray(struct.pack('<H', len(secs)))
    off = 0
    for k, s in enumerate(secs):
        out += struct.pack('<IH', off, k if k + 1 < len(secs) else LAST_INDEX)
        off += len(s)
    return bytes(out) + b''.join(secs)


class Reader:
    def __init__(self, b, o=0):
        self.b = b
        self.o = o

    def take(self, fmt):
        v = struct.unpack_from(fmt, self.b, self.o)
        self.o += struct.calcsize(fmt)
        return v if len(v) > 1 else v[0]

    def raw(self, n):
        v = self.b[self.o:self.o + n]
        self.o += n
        return v


def be_read(b):
    r = Reader(b)
    assert r.raw(2) == b'be'
    head = [r.take('<I') for _ in range(6)]
    n = [r.take('<H') for _ in range(14)]
    assert r.raw(2) == b'wp'
    wps = []
    for _ in range(n[0]):
        w = dict(id=r.take('<H'), f10=r.take('<h'), kind=r.take('<H'), pos=r.take('<3f'), f24=r.take('<H'),
                 f1a=r.take('<H'), w1=r.take('<f'), w2=r.take('<f'))
        w['links'] = [r.take('<h') for _ in range(r.take('<H'))]
        w['c'] = [r.take('<h') for _ in range(r.take('<H'))]
        w['d'] = [(r.take('<h'), r.take('<3f')) for _ in range(r.take('<H'))]
        wps.append(w)
    assert r.raw(2) == b'ca'
    ca = []
    for _ in range(n[4]):
        a, k = r.take('<h'), r.take('<h')
        ca.append((a, k, [r.take('<h') for _ in range(n[5])]))
    assert r.raw(2) == b'sc'
    sc = []
    for _ in range(n[7]):
        e = [r.take('<h') for _ in range(5)]
        subs = []
        for _ in range(e[4]):
            key, m = r.take('<h'), r.take('<H')
            subs.append((key, [r.take('<h') for _ in range(m)]))
        sc.append((e, subs))
    assert r.raw(2) == b'cs'
    return dict(head=head, n=n, wps=wps, ca=ca, sc=sc, rest=b[r.o:])


SC_SIZE = {1: 8, 3: 16, 12: 32}
SC_BASE = 16
WP_BASE = 60
WP_INDEX = 4
WP_TAIL = 32


def be_sizes(wps, sc):
    h1 = sum(WP_BASE + (2 * len(w['links']) + 3) // 4 * 4 for w in wps)
    h4 = SC_BASE + sum(SC_SIZE[len(v)] for _, subs in sc for _, v in subs)
    return h1 + h4 + WP_INDEX * len(wps) + WP_TAIL, h1, h4


def be_write(t):
    wps, ca, sc = t['wps'], t['ca'], t['sc']
    h0, h1, h4 = be_sizes(wps, sc)
    head = t.get('head') or [h0, h1, 8, 0, h4, 0]
    n = t.get('n') or [len(wps), sum(len(w['links']) for w in wps), 0, 0, len(ca), len(ca[0][2]) if ca else 0, 0, len(sc),
                       sum(len(s) for _, s in sc), sum(len(v) for _, s in sc for _, v in s), 0, 0, 0, 0]
    out = bytearray(b'be' + struct.pack('<6I', *head) + struct.pack('<14H', *n) + b'wp')
    for w in wps:
        out += struct.pack('<HhH3fHHff', w['id'], w['f10'], w['kind'], *w['pos'], w['f24'], w['f1a'], w['w1'], w['w2'])
        for key in ('links', 'c'):
            out += struct.pack('<H', len(w[key])) + b''.join(struct.pack('<h', v) for v in w[key])
        out += struct.pack('<H', len(w['d'])) + b''.join(struct.pack('<h3f', a, *v) for a, v in w['d'])
    out += b'ca'
    for a, k, vals in ca:
        out += struct.pack('<hh', a, k) + b''.join(struct.pack('<h', v) for v in vals)
    out += b'sc'
    for e, subs in sc:
        out += struct.pack('<5h', *e)
        for key, vals in subs:
            out += struct.pack('<hH', key, len(vals)) + b''.join(struct.pack('<h', v) for v in vals)
    return bytes(out) + b'cs' + t.get('rest', b'')


LIGHT_SIZE = {0: 16, 2: 28}


def rdver_read(s):
    r = Reader(s)
    assert r.raw(5) == b'RDVER'
    ver, a, b = r.take('<3B')
    n1, n2 = r.take('<HH')
    pad = r.raw(2)
    recs = []
    for _ in range(n1):
        oid = r.take('<I' if ver >= RDVER_VERSION else '<H')
        pos = r.take('<3f')
        q = r.take('<4f')
        tail = r.raw(5)
        cells = [r.take('<I') for _ in range(r.take('<B'))]
        recs.append(dict(id=oid, pos=pos, q=q, tail=tail, cells=cells))
    k = r.take('<B')
    types = list(r.raw(k))
    lights = [(t, r.raw(LIGHT_SIZE[t])) for t in types]
    splines = []
    for _ in range(SPLINES if ver >= RDVER_SPLINES else 1):
        m = r.take('<H')
        splines.append([r.take('<12f') for _ in range(m)])
    vec = r.take('<ii') if ver >= RDVER_VEC else None
    m = r.take('<H')
    ids = [(r.take('<I' if ver >= RDVER_VERSION else '<H'), r.take('<B')) for _ in range(m)]
    return dict(ver=ver, a=a, b=b, n2=n2, pad=pad, recs=recs, lights=lights, splines=splines, vec=vec, ids=ids,
                rest=s[r.o:])


def rdver_write(t):
    recs = t['recs']
    out = bytearray(b'RDVER' + struct.pack('<3BHH', t['ver'], t['a'], t['b'], len(recs), t.get('n2', len(recs))))
    out += t.get('pad', b'\0\0')
    wide = t['ver'] >= RDVER_VERSION
    for p in recs:
        out += struct.pack('<I7f' if wide else '<H7f', p['id'], *p['pos'], *p['q']) + p['tail'] + struct.pack('<B', len(p['cells']))
        out += b''.join(struct.pack('<I', c) for c in p['cells'])
    out += struct.pack('<B', len(t['lights'])) + bytes(k for k, _ in t['lights']) + b''.join(v for _, v in t['lights'])
    for sp in t['splines']:
        out += struct.pack('<H', len(sp)) + b''.join(struct.pack('<12f', *seg) for seg in sp)
    if t['vec'] is not None:
        out += struct.pack('<ii', *t['vec'])
    out += struct.pack('<H', len(t['ids'])) + b''.join(struct.pack('<IB' if wide else '<HB', i, f) for i, f in t['ids'])
    return bytes(out) + t.get('rest', b'')


def ribbon_read(s):
    w, n = struct.unpack_from('<II', s)
    n2, = struct.unpack_from('<H', s, 8)
    pts = [struct.unpack_from('<3h', s, 10 + 6 * i) for i in range(n)]
    per = w + 2
    o = 10 + 6 * n
    slices = []
    for k in range(n // per):
        segs = []
        for _ in range(per - 1):
            segs.append((s[o], s[o + 1], tuple(s[o + 2:o + 5])))
            o += 5
        slices.append(dict(pts=pts[k * per:(k + 1) * per], segs=segs, flag=s[o]))
        o += 1
    return dict(width=w, n2=n2, slices=slices, tail=s[o:])


def ribbon_write(t):
    slices = t['slices']
    n = sum(len(x['pts']) for x in slices)
    out = bytearray(struct.pack('<IIH', t['width'], n, t.get('n2', n)))
    for x in slices:
        out += b''.join(struct.pack('<3h', *p) for p in x['pts'])
    for x in slices:
        for a, b, rgb in x['segs']:
            out += bytes((a, b) + tuple(rgb))
        out += bytes((x['flag'],))
    return bytes(out) + t.get('tail', b'\0\0')


def sprite_read(s):
    r = Reader(s)
    ver, flags, img, nm = r.take('<HIIH')
    mods = [r.take('<4H') for _ in range(nm)]
    fms = [r.take('<BhhB') for _ in range(r.take('<H'))]
    frames = [r.take('<HH') for _ in range(r.take('<H'))]
    rects = [r.take('<bbBB') for _ in frames]
    afs = [r.take('<BBbbB') for _ in range(r.take('<H'))]
    anims = [r.take('<HH') for _ in range(r.take('<H'))]
    return dict(ver=ver, flags=flags, img=img, mods=mods, fms=fms, frames=frames, rects=rects, afs=afs, anims=anims,
                rest=s[r.o:])


def sprite_write(t):
    out = bytearray(struct.pack('<HIIH', t['ver'], t['flags'], t['img'], len(t['mods'])))
    out += b''.join(struct.pack('<4H', *m) for m in t['mods'])
    out += struct.pack('<H', len(t['fms'])) + b''.join(struct.pack('<BhhB', *f) for f in t['fms'])
    out += struct.pack('<H', len(t['frames'])) + b''.join(struct.pack('<HH', *f) for f in t['frames'])
    out += b''.join(struct.pack('<bbBB', *r) for r in t['rects'])
    out += struct.pack('<H', len(t['afs'])) + b''.join(struct.pack('<BBbbB', *a) for a in t['afs'])
    out += struct.pack('<H', len(t['anims'])) + b''.join(struct.pack('<HH', *a) for a in t['anims'])
    return bytes(out) + t.get('rest', b'')


NAME_HEAD = (3, 0, 6)


def name_write(full, short):
    strs = [full, short]
    body = b''
    ends = []
    for s in strs:
        body += (s + '\0').encode('utf-16-le')
        ends.append(len(body))
    data = struct.pack('<H', len(strs)) + b''.join(struct.pack('<H', e) for e in ends) + body
    inner = struct.pack('<IHII', NAME_HEAD[0], NAME_HEAD[1], NAME_HEAD[2], len(data)) + data
    z = zlib.compress(inner, 9)
    return align(struct.pack('<II', len(z), len(inner)) + z, TEXT_ALIGN)


def name_read(s):
    zl, size = struct.unpack_from('<II', s)
    inner = zlib.decompress(s[8:8 + zl])
    k, = struct.unpack_from('<H', inner, 14)
    body = inner[16 + 2 * k:]
    return body.decode('utf-16-le').split('\0')[:k]


def header_write(h):
    return (struct.pack('<II', h['track_number'], h['length_m']) + bytes(h['flags']) + struct.pack('<i', h['target_ms'])
            + struct.pack('<9I', *(list(h['unlock']) + list(h['text_ids']))))


def mesh_write(m):
    nv = len(m['pos'])
    tris = sum(len(t) for _, t in m['subs'])
    xs, ys, zs = zip(*m['pos'])
    c = ((min(xs) + max(xs)) / 2, (min(ys) + max(ys)) / 2, (min(zs) + max(zs)) / 2)
    rad = max(math.dist(c, p) for p in m['pos'])
    out = bytearray(b'a\0' + struct.pack('<HHH', nv, tris, len(m['subs'])) + struct.pack('<4f', *c, rad))
    out += bytes((9, 1, 4, 0, 13, 1, 4, 0, 11, 0, 1, 0, 10, 0, 4, 0, 0xff, 0, 0, 0))
    out += b''.join(struct.pack('<3f', *p) for p in m['pos'])
    out += struct.pack('<H', nv) + b''.join(struct.pack('<3f', *v) for v in m['nrm'])
    out += struct.pack('<H', nv) + b''.join(struct.pack('<2f', *v) for v in m['uv'])
    out += struct.pack('<H', nv) + b''.join(bytes(v) for v in m['col'])
    wide = nv > 255
    code = 3 if wide else 2
    out += bytes((4, 9, code, 10, code, 11, code, 13, code))
    fmt = '<4H' if wide else '<4B'
    for tex, tl in m['subs']:
        body = bytearray()
        for a, b, cc in tl:
            body += struct.pack('<BH', STRIP, 3)
            for i in (a, b, cc):
                body += struct.pack(fmt, i, i, i, i)
        out += struct.pack('<BBII', MESH_FLAGS, 1, tex, len(body)) + body
    return bytes(out)


def mesh_read_counts(b):
    nv, nt = struct.unpack_from('<HH', b, 2)
    return nv, nt


def mesh_read(b):
    nv, nt, ns = struct.unpack_from('<HHH', b, 2)
    o = 24
    desc = []
    while b[o] != 0xff:
        desc.append(b[o])
        o += 4
    o += 4
    pos = [struct.unpack_from('<3f', b, o + 12 * i) for i in range(nv)]
    o += 12 * nv
    uv, col = [], []
    if 0x0d in desc:
        k, = struct.unpack_from('<H', b, o)
        o += 2 + 12 * k
    if 0x0a in desc:
        k, = struct.unpack_from('<H', b, o)
        uv = [struct.unpack_from('<2f', b, o + 2 + 8 * i) for i in range(k)]
        o += 2 + 8 * k
    if 0x0e in desc:
        k, = struct.unpack_from('<H', b, o)
        o += 2 + 8 * k
    if 0x0b in desc:
        k, = struct.unpack_from('<H', b, o)
        col = [tuple(b[o + 2 + 3 * i:o + 5 + 3 * i]) for i in range(k)]
        o += 2 + 3 * k
    na = b[o]
    attrs = [tuple(b[o + 1 + 2 * i:o + 3 + 2 * i]) for i in range(na)]
    o += 1 + 2 * na
    widths = [1 if w == 2 else 2 for _, w in attrs]
    ids = [a for a, _ in attrs]
    subs = []
    for _ in range(ns):
        ntex = b[o + 1]
        tex = list(struct.unpack_from('<%dI' % ntex, b, o + 2))
        o += 2 + 4 * ntex
        size, = struct.unpack_from('<I', b, o)
        o += 4
        end = o + size
        tris = []
        while o < end:
            cnt, = struct.unpack_from('<H', b, o + 1)
            o += 3
            corners = []
            for _ in range(cnt):
                vals = []
                for w in widths:
                    vals.append(b[o] if w == 1 else struct.unpack_from('<H', b, o)[0])
                    o += w
                corners.append(vals)
            for i in range(cnt - 2):
                t = (corners[i], corners[i + 1], corners[i + 2]) if i % 2 == 0 else (corners[i + 1], corners[i], corners[i + 2])
                tris.append(t)
        subs.append((tex, tris))
    return dict(pos=pos, uv=uv, col=col, ids=ids, subs=subs)


def catmull(p0, p1, p2, p3, t):
    t2, t3 = t * t, t * t * t
    return tuple(0.5 * (2 * b + (-a + c) * t + (2 * a - 5 * b + 4 * c - d) * t2 + (-a + 3 * b - 3 * c + d) * t3)
                 for a, b, c, d in zip(p0, p1, p2, p3))


class Line:
    def __init__(self, pts):
        n = len(pts)
        dense = []
        for i in range(n):
            p0, p1, p2, p3 = pts[i - 1], pts[i], pts[(i + 1) % n], pts[(i + 2) % n]
            k = max(1, int(math.dist(p1, p2) / DENSE_M))
            for j in range(k):
                dense.append(catmull(p0, p1, p2, p3, j / k))
        self.p = dense
        self.s = [0.0]
        for a, b in zip(dense, dense[1:]):
            self.s.append(self.s[-1] + math.dist(a, b))
        self.length = self.s[-1] + math.dist(dense[-1], dense[0])

    def at(self, s):
        s %= self.length
        i = bisect.bisect_right(self.s, s) - 1
        a = self.p[i]
        b = self.p[(i + 1) % len(self.p)]
        seg = (self.s[i + 1] if i + 1 < len(self.s) else self.length) - self.s[i]
        u = (s - self.s[i]) / seg if seg else 0.0
        return (a[0] + (b[0] - a[0]) * u, a[1] + (b[1] - a[1]) * u)

    def tangent(self, s, h=2.0):
        a, b = self.at(s - h), self.at(s + h)
        d = math.dist(a, b) or 1.0
        return ((b[0] - a[0]) / d, (b[1] - a[1]) / d)

    def left(self, s):
        tx, ty = self.tangent(s)
        return (-ty, tx)

    def curvature(self, s, h=6.0):
        t0, t1 = self.tangent(s - h), self.tangent(s + h)
        cross = t0[0] * t1[1] - t0[1] * t1[0]
        dot = t0[0] * t1[0] + t0[1] * t1[1]
        return math.atan2(cross, dot) / (2 * h)

    def offset(self, s, d):
        p = self.at(s)
        n = self.left(s)
        return (p[0] + n[0] * d, p[1] + n[1] * d)


def smoothstep(x):
    x = min(1.0, max(0.0, x))
    return x * x * (3 - 2 * x)


def periodic_interp(points, s, length):
    pts = sorted(points)
    pts = pts + [[pts[0][0] + length, pts[0][1]]]
    s %= length
    if s < pts[0][0]:
        s += length
    for (a, za), (b, zb) in zip(pts, pts[1:]):
        if a <= s <= b:
            u = (s - a) / (b - a) if b > a else 0.0
            return za + (zb - za) * (1 - math.cos(math.pi * u)) / 2
    return pts[0][1]


def in_range(s, r, length):
    a, b = r
    s %= length
    a %= length
    b %= length
    return a <= s <= b if a <= b else s >= a or s <= b


def range_weight(s, r, length, ramp=RAMP_M):
    a, b = r
    span = (b - a) % length
    d = (s - a) % length
    if d > span:
        before = length - d
        after = d - span
        edge = min(before, after)
        return max(0.0, 1.0 - edge / ramp)
    return 1.0


def inside(pt, poly):
    x, y = pt
    c = False
    for i in range(len(poly)):
        x1, y1 = poly[i]
        x2, y2 = poly[i - 1]
        if (y1 > y) != (y2 > y) and x < (x2 - x1) * (y - y1) / (y2 - y1) + x1:
            c = not c
    return c


def seg_closest(p, a, b):
    dx, dy = b[0] - a[0], b[1] - a[1]
    L2 = dx * dx + dy * dy
    u = 0.0 if L2 == 0 else max(0.0, min(1.0, ((p[0] - a[0]) * dx + (p[1] - a[1]) * dy) / L2))
    return (a[0] + dx * u, a[1] + dy * u)


def seg_dist(p, a, b):
    return math.dist(p, seg_closest(p, a, b))


def poly_dist(p, poly):
    return min(seg_dist(p, poly[i - 1], poly[i]) for i in range(len(poly)))


def ray_hit(p, d, poly, far):
    best = far
    for i in range(len(poly)):
        a, b = poly[i - 1], poly[i]
        ex, ey = b[0] - a[0], b[1] - a[1]
        den = d[0] * ey - d[1] * ex
        if abs(den) < 1e-9:
            continue
        t = ((a[0] - p[0]) * ey - (a[1] - p[1]) * ex) / den
        u = ((a[0] - p[0]) * d[1] - (a[1] - p[1]) * d[0]) / den
        if 0 < t < best and 0 <= u <= 1:
            best = t
    return best


def quat_yaw(a):
    return (0.0, 0.0, math.sin(a / 2), math.cos(a / 2))


class Track:
    def __init__(self, spec, app):
        self.spec = spec
        self.app = app
        self.line = Line([tuple(p) for p in spec['centreline']])
        self.length = self.line.length
        w = spec['water']
        self.lake, self.pond, self.lawn = w['lake'], w['pond'], w['lawn']
        self.water_polys = [self.lake, self.pond]
        self.half = spec['road']['width'] / 2
        self.level = min(self.z(s) for s in range(0, int(self.length), LEVEL_STEP_M)) - w['level_below_track']
        self.grid = {}
        step = 2.0
        s = 0.0
        while s < self.length:
            p = self.line.at(s)
            self.grid.setdefault((int(p[0] // 20), int(p[1] // 20)), []).append((p, s))
            s += step
        self.cache = {}
        self.objects = {}
        if app:
            o = pack_read(open(os.path.join(app, enc('objects') + HIRES + '.ba5'), 'rb').read(), True)
            extra = {i for q in spec['props'] + spec.get('backdrop', []) for i in q.get('ids', [])}
            for oid in set(OBJ.values()) | set(TREES) | extra:
                self.objects[oid] = mesh_read(o[oid])

    def z(self, s):
        return periodic_interp(self.spec['elevation'], s, self.length)

    def nearest(self, p, radius=4):
        bx, by = int(p[0] // 20), int(p[1] // 20)
        best = (1e18, 0.0, p)
        for dx in range(-radius, radius + 1):
            for dy in range(-radius, radius + 1):
                for q, s in self.grid.get((bx + dx, by + dy), ()):
                    d = (q[0] - p[0]) ** 2 + (q[1] - p[1]) ** 2
                    if d < best[0]:
                        best = (d, s, q)
        if best[0] >= 1e18:
            for q, s in (x for v in self.grid.values() for x in v):
                d = (q[0] - p[0]) ** 2 + (q[1] - p[1]) ** 2
                if d < best[0]:
                    best = (d, s, q)
        return math.sqrt(best[0]), best[1]

    def is_water(self, p):
        return (inside(p, self.lake) or inside(p, self.pond)) and not inside(p, self.lawn)

    def shore_dist(self, p):
        return min(poly_dist(p, self.lake), poly_dist(p, self.pond), poly_dist(p, self.lawn))

    def shore_point(self, p):
        best = (1e18, p)
        for poly in (self.lake, self.pond, self.lawn):
            for i in range(len(poly)):
                q = seg_closest(p, poly[i - 1], poly[i])
                d = math.dist(p, q)
                if d < best[0]:
                    best = (d, q)
        return best

    def own_dist(self, s, side):
        p = self.line.at(s)
        n = self.line.left(s)
        d = (n[0] * side, n[1] * side)
        for k in range(1, OWN_SEARCH_M):
            q = (p[0] + d[0] * k, p[1] + d[1] * k)
            dist, s2 = self.nearest(q)
            gap = min((s2 - s) % self.length, (s - s2) % self.length)
            if gap > OWN_GAP_M and dist < k:
                return (k + dist) / 2
        return 1e9

    def verge(self, s, side):
        key = (round(s, 3), side)
        if key not in self.cache:
            self.cache[key] = self.verge_calc(s, side)
        return self.cache[key]

    def verge_calc(self, s, side):
        v = self.spec['verge']
        width = v['width']
        surface = v['surface']
        name = 'left' if side > 0 else 'right'
        for r in v['ranges']:
            if r['side'] == name:
                wgt = range_weight(s, r['range'], self.length)
                if wgt > 0:
                    width = width + (r['width'] - width) * smoothstep(wgt)
                    if wgt >= 0.5:
                        surface = r['surface']
        fixed = None
        for r in self.spec['walls']['ranges']:
            if r['side'] == name and 'offset' in r and in_range(s, r['range'], self.length):
                fixed = r['offset'] - self.half
        if fixed is not None:
            width = fixed
        p = self.line.at(s)
        n = self.line.left(s)
        d = (n[0] * side, n[1] * side)
        far = 200.0
        hit = min(ray_hit(p, d, poly, far) for poly in self.water_polys + [self.lawn])
        if inside(p, self.lake) or inside(p, self.pond):
            hit = far
        limit = hit - v['water_gap'] - self.half
        width = min(width, limit, self.own_dist(s, side) - self.half - 1.0)
        bridge = self.prop_s('footbridge')
        if bridge is not None and min((s - bridge) % self.length, (bridge - s) % self.length) < BRIDGE_ZONE_M:
            width = min(width, BRIDGE_CLEAR_M - self.half)
        return max(v['min_width'], width), surface

    def prop_s(self, name):
        for p in self.spec['props']:
            if p['object'] == name and 'at' in p:
                return p['at']
        return None

    def wall_style(self, s, side):
        name = 'left' if side > 0 else 'right'
        w = self.spec['walls']
        tex, h = w['texture'], w['height']
        for r in w['ranges']:
            if r['side'] == name and in_range(s, r['range'], self.length):
                tex, h = r.get('texture', tex), r.get('height', h)
        return TEX[tex], h

    def kerb(self, s, side):
        name = 'left' if side > 0 else 'right'
        return any(k['side'] == name and in_range(s, k['range'], self.length) for k in self.spec['kerbs'])

    def samples(self, lo, hi, k, target=None):
        while True:
            out = []
            s = 0.0
            while s < self.length - lo / 2:
                out.append(s)
                r = 1.0 / max(abs(self.line.curvature(s)), 1e-6)
                s += min(hi, max(lo, k * r))
            if not target or len(out) <= target:
                return out
            k *= 1.08
            hi *= 1.04

    def cross(self, s):
        wr, sr = self.verge(s, -1)
        wl, sl = self.verge(s, 1)
        return dict(s=s, z=self.z(s), right=self.half + wr, left=self.half + wl, surf_r=sr, surf_l=sl)


def world_cm(p, z):
    return (p[0] * CM, p[1] * CM, z * CM)


def ribbon_build(tr, slices):
    out = []
    kw = tr.spec['road']['kerb_width']
    bridge = tr.prop_s('footbridge')
    for s in slices:
        c = tr.cross(s)
        z = c['z']
        lat = [-c['right'], -c['right'], -tr.half, -tr.half + kw, 0.0, tr.half - kw, tr.half, c['left'], c['left']]
        lift = [RIBBON_WALL_TOP, 0, 0, 0, 0, 0, 0, 0, RIBBON_WALL_TOP]
        pts = []
        for d, h in zip(lat, lift):
            x, y = tr.line.offset(s, d)
            X, Y, Z = world_cm((x, y), z + h)
            pts.append((round(-X / RIBBON_UNIT), round(Z / RIBBON_UNIT), round(Y / RIBBON_UNIT)))
        kr = SURF['kerb'] if tr.kerb(s, -1) else SURF['asphalt']
        kl = SURF['kerb'] if tr.kerb(s, 1) else SURF['asphalt']
        types = [SURF['wall'], SURF[c['surf_r']], kr, SURF['asphalt'], SURF['asphalt'], kl, SURF[c['surf_l']], SURF['wall']]
        shade = SHADE
        if bridge is not None and min((s - bridge) % tr.length, (bridge - s) % tr.length) < BRIDGE_SHADE_M:
            shade = SHADE_BRIDGE
        out.append(dict(pts=pts, segs=[(t, 0, shade) for t in types], flag=0))
    return dict(width=RIBBON_SURFACE_POINTS, slices=out)


class Mesh:
    def __init__(self):
        self.pos, self.uv, self.col, self.nrm = [], [], [], []
        self.subs = {}
        self.keys = {}

    def vert(self, key, p, uv, col, nrm):
        if key is not None and key in self.keys:
            return self.keys[key]
        self.pos.append(p)
        self.uv.append(uv)
        self.col.append(col)
        self.nrm.append(nrm)
        i = len(self.pos) - 1
        if key is not None:
            self.keys[key] = i
        return i

    def tri(self, tex, a, b, c, front):
        pa, pb, pc = self.pos[a], self.pos[b], self.pos[c]
        u = [pb[k] - pa[k] for k in range(3)]
        v = [pc[k] - pa[k] for k in range(3)]
        n = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
        if n[0] * front[0] + n[1] * front[1] + n[2] * front[2] > 0:
            b, c = c, b
        self.subs.setdefault(tex, []).append((a, b, c))

    def quad(self, tex, a, b, c, d, front):
        self.tri(tex, a, b, c, front)
        self.tri(tex, b, d, c, front)

    def tris(self):
        return sum(len(v) for v in self.subs.values())

    def localise(self):
        xs, ys, zs = zip(*self.pos)
        o = ((min(xs) + max(xs)) / 2, (min(ys) + max(ys)) / 2, min(zs))
        local = [(p[0] - o[0], p[1] - o[1], p[2] - o[2]) for p in self.pos]
        return o, dict(pos=local, uv=self.uv, col=self.col, nrm=self.nrm, subs=sorted(self.subs.items()))


UP = (0.0, 0.0, 1.0)


def road_tiles(tr, samples):
    tiles = []
    kw = tr.spec['road']['kerb_width']
    sf = tr.spec['start']['s']
    start = 0
    while start < len(samples):
        end = start
        while end < len(samples) and end - start < TILE_SAMPLES:
            span = samples[end] - samples[start] if end < len(samples) else 0
            if span > TILE_MAX_M:
                break
            end += 1
        idx = list(range(start, min(end + 1, len(samples) + 1)))
        m = Mesh()
        sec = [tr.cross(samples[i % len(samples)]) if i < len(samples) else tr.cross(tr.length) for i in idx]
        for j in range(len(idx) - 1):
            a, b = sec[j], sec[j + 1]
            sa, sb = a['s'], (b['s'] if b['s'] > a['s'] else tr.length)
            mid = (sa + sb) / 2
            for side in (-1, 1):
                key = 'l' if side > 0 else 'r'
                kerb = tr.kerb(mid, side)
                strips = [
                    ('verge' + key, TEX[a['surf_' + key]] if a['surf_' + key] == b['surf_' + key] else TEX[tr.cross(mid)['surf_' + key]],
                     lambda c: c[{'l': 'left', 'r': 'right'}[key]], lambda c: tr.half, 0.0, UV_GROUND_M, None),
                    ('edge' + key, TEX['kerb'] if kerb else TEX['asphalt'], lambda c: tr.half, lambda c: tr.half - kw,
                     KERB_LIFT if kerb else 0.0, UV_KERB_M if kerb else UV_ROAD_M, KERB_V if kerb else EDGE_V),
                ]
                for name, tex, fa, fb, lift, um, vband in strips:
                    vs = []
                    for cc, sv in ((a, sa), (b, sb)):
                        for f, k in ((fa, 0), (fb, 1)):
                            d = f(cc) * side
                            x, y = tr.line.offset(sv, d)
                            if vband:
                                v = vband[k]
                            else:
                                v = d / UV_GROUND_M
                            vs.append(m.vert((name, tex, round(sv, 3), k), world_cm((x, y), cc['z'] + lift),
                                             (sv / um, v), COL_GROUND, UP))
                    m.quad(tex, vs[0], vs[1], vs[2], vs[3], UP)
            vs = []
            for cc, sv in ((a, sa), (b, sb)):
                for d in (tr.half - kw, 0.0, -(tr.half - kw)):
                    x, y = tr.line.offset(sv, d)
                    v = ROAD_V[1] if d == 0.0 else ROAD_V[0]
                    vs.append(m.vert(('road', round(sv, 3), d), world_cm((x, y), cc['z']), (sv / UV_ROAD_M, v), COL_GROUND, UP))
            m.quad(TEX['asphalt'], vs[0], vs[1], vs[3], vs[4], UP)
            m.quad(TEX['asphalt'], vs[1], vs[2], vs[4], vs[5], UP)
            for side in (-1, 1):
                key = 'left' if side > 0 else 'right'
                tex, h = tr.wall_style(mid, side)
                for face, off in ((1, 0.0), (-1, WALL_THICK)):
                    vs = []
                    for cc, sv in ((a, sa), (b, sb)):
                        d = (cc[key] + off) * side
                        x, y = tr.line.offset(sv, d)
                        n = tr.line.left(sv)
                        nrm = (-n[0] * side * face, -n[1] * side * face, 0.0)
                        for k, hz in ((0, 0.0), (1, h)):
                            vs.append(m.vert(('wall', key, face, tex, round(sv, 3), k), world_cm((x, y), cc['z'] + hz),
                                             (sv / (h * 2), 1.0 - k), COL_WALL, nrm))
                    m.quad(tex, vs[0], vs[1], vs[2], vs[3], nrm)
                vs = []
                for cc, sv in ((a, sa), (b, sb)):
                    for off in (0.0, WALL_THICK):
                        d = (cc[key] + off) * side
                        x, y = tr.line.offset(sv, d)
                        vs.append(m.vert(('top', key, tex, round(sv, 3), off), world_cm((x, y), cc['z'] + h), (sv / (h * 2), off),
                                         COL_WALL, UP))
                m.quad(tex, vs[0], vs[1], vs[2], vs[3], UP)
            if sa <= sf < sb:
                vs = []
                for off in (0.0, LINE_WIDTH):
                    for d in (tr.half, -tr.half):
                        x, y = tr.line.offset(sf + off, d)
                        vs.append(m.vert(None, world_cm((x, y), tr.z(sf) + LINE_LIFT), (off / LINE_WIDTH, LINE_V[0] if d > 0 else LINE_V[1]),
                                         COL_GROUND, UP))
                m.quad(TEX['kerb'], vs[0], vs[1], vs[2], vs[3], UP)
        tiles.append(m)
        start = end
    return tiles


def ground_z(tr, p, level):
    t = tr.spec['terrain']
    w = tr.spec['water']
    d, s = tr.nearest(p, 6)
    land = tr.z(s) - (t['corridor_drop'] if d < tr.half + CORRIDOR_M else t['below_track'])
    sd = tr.shore_dist(p)
    if tr.is_water(p):
        return level - min(w['bed_below_water'], BED_START + sd * BED_SLOPE)
    if sd < SHORE_M:
        return level + (land - level) * sd / SHORE_M
    return land


def terrain(tr):
    t = tr.spec['terrain']
    w = tr.spec['water']
    pts = tr.spec['centreline']
    x0 = min(p[0] for p in pts) - t['margin']
    x1 = max(p[0] for p in pts) + t['margin']
    y0 = min(p[1] for p in pts) - t['margin']
    y1 = max(p[1] for p in pts) + t['margin']
    cell = t['cell']
    fine = cell / REFINE
    nx = int(math.ceil((x1 - x0) / cell))
    ny = int(math.ceil((y1 - y0) / cell))
    level = tr.level
    refined = set()
    for j in range(ny):
        for i in range(nx):
            c = (x0 + (i + 0.5) * cell, y0 + (j + 0.5) * cell)
            if tr.shore_dist(c) < cell:
                refined.add((i, j))
    snap = shore_snap(tr, refined, x0, y0, fine)
    zs = {}

    def node(I, J):
        if (I, J) in zs:
            return zs[(I, J)]
        p = (x0 + I * fine, y0 + J * fine)
        i, j = I // REFINE, J // REFINE
        if I % REFINE and J % REFINE == 0:
            if not ((i, j - 1) in refined and (i, j) in refined):
                a, b = node(i * REFINE, J)[1], node((i + 1) * REFINE, J)[1]
                u = (I % REFINE) / REFINE
                zs[(I, J)] = (p, a + (b - a) * u)
                return zs[(I, J)]
        if J % REFINE and I % REFINE == 0:
            if not ((i - 1, j) in refined and (i, j) in refined):
                a, b = node(I, j * REFINE)[1], node(I, (j + 1) * REFINE)[1]
                u = (J % REFINE) / REFINE
                zs[(I, J)] = (p, a + (b - a) * u)
                return zs[(I, J)]
        zs[(I, J)] = (snap[(I, J)], level) if snap.get((I, J)) else (p, ground_z(tr, p, level))
        return zs[(I, J)]

    def quad(m, I0, J0, step):
        v = []
        for a, b in ((I0, J0), (I0 + step, J0), (I0, J0 + step), (I0 + step, J0 + step)):
            p, z = node(a, b)
            v.append(m.vert(('n', a, b), world_cm(p, z), (p[0] / UV_GROUND_M, p[1] / UV_GROUND_M), COL_GROUND, UP))
        m.quad(TEX['grass'], v[0], v[1], v[2], v[3], UP)
    chunks = []
    span = TERRAIN_SPAN
    for cj in range(0, ny, span):
        for ci in range(0, nx, span):
            m = Mesh()
            for j in range(cj, min(cj + span, ny)):
                for i in range(ci, min(ci + span, nx)):
                    if (i, j) in refined:
                        for b in range(REFINE):
                            for a in range(REFINE):
                                quad(m, i * REFINE + a, j * REFINE + b, 1)
                    else:
                        quad(m, i * REFINE, j * REFINE, REFINE)
            chunks.extend(split_mesh(m))
    wm = Mesh()
    for poly in tr.water_polys:
        water_poly(wm, poly, level)
    return chunks, split_mesh(wm), level


def shore_snap(tr, refined, x0, y0, fine):
    def raw(n):
        return (x0 + n[0] * fine, y0 + n[1] * fine)

    def at(n):
        return snap.get(n) or raw(n)

    def cross(a, b, c):
        return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])
    snap = {}
    quads = []
    for i, j in sorted(refined):
        for b in range(REFINE + 1):
            for a in range(REFINE + 1):
                n = (i * REFINE + a, j * REFINE + b)
                if n not in snap:
                    d, q = tr.shore_point(raw(n))
                    snap[n] = q if d <= fine * SHORE_SNAP_K else None
                if a < REFINE and b < REFINE:
                    quads.append([n, (n[0] + 1, n[1]), (n[0], n[1] + 1), (n[0] + 1, n[1] + 1)])
    changed = True
    while changed:
        changed = False
        for c in quads:
            for t in ((c[0], c[1], c[2]), (c[1], c[3], c[2])):
                moved = [n for n in t if snap.get(n)]
                if moved and cross(*(at(n) for n in t)) < SNAP_MIN_CROSS:
                    worst = max(moved, key=lambda n: math.dist(snap[n], raw(n)))
                    snap[worst] = None
                    changed = True
    return snap


def signed_area(poly):
    return sum(poly[i - 1][0] * poly[i][1] - poly[i][0] * poly[i - 1][1] for i in range(len(poly))) / 2


def ear_clip(poly):
    idx = list(range(len(poly)))
    if signed_area(poly) < 0:
        idx.reverse()
    out = []
    guard = 0
    while len(idx) > 3 and guard < 10000:
        guard += 1
        for k in range(len(idx)):
            a, b, c = idx[k - 1], idx[k], idx[(k + 1) % len(idx)]
            pa, pb, pc = poly[a], poly[b], poly[c]
            if (pb[0] - pa[0]) * (pc[1] - pa[1]) - (pb[1] - pa[1]) * (pc[0] - pa[0]) <= 0:
                continue
            if any(inside(poly[o], [pa, pb, pc]) for o in idx if o not in (a, b, c)):
                continue
            out.append((a, b, c))
            idx.pop(k)
            break
    out.append(tuple(idx))
    return out


def water_poly(m, poly, level):
    n = len(poly)
    sign = 1 if signed_area(poly) > 0 else -1
    ring = []
    for i in range(n):
        p0, p1, p2 = poly[i - 1], poly[i], poly[(i + 1) % n]
        e1 = unit2((p1[0] - p0[0], p1[1] - p0[1]))
        e2 = unit2((p2[0] - p1[0], p2[1] - p1[1]))
        n1 = (e1[1] * sign, -e1[0] * sign)
        n2 = (e2[1] * sign, -e2[0] * sign)
        bis = unit2((n1[0] + n2[0], n1[1] + n2[1]))
        cos = max(WATER_MITRE, bis[0] * n1[0] + bis[1] * n1[1])
        ring.append((p1[0] + bis[0] * WATER_SKIRT / cos, p1[1] + bis[1] * WATER_SKIRT / cos))

    def v(p):
        return m.vert(None, world_cm(p, level), (p[0] / UV_WATER_M, p[1] / UV_WATER_M), COL_WATER, UP)
    for a, b, c in ear_clip(ring):
        m.tri(TEX['water'], v(ring[a]), v(ring[b]), v(ring[c]), UP)


def unit2(v):
    d = math.hypot(v[0], v[1]) or 1.0
    return (v[0] / d, v[1] / d)


def split_mesh(m):
    if len(m.pos) <= LIMIT['mesh_verts'] and m.tris() <= LIMIT['mesh_tris']:
        return [m] if m.pos else []
    out = []
    cur = Mesh()
    for tex, tl in sorted(m.subs.items()):
        for t in tl:
            if len(cur.pos) + 3 > LIMIT['mesh_verts'] - 3 or cur.tris() >= LIMIT['mesh_tris'] - 1:
                out.append(cur)
                cur = Mesh()
            idx = [cur.vert(('v', i), m.pos[i], m.uv[i], m.col[i], m.nrm[i]) for i in t]
            cur.subs.setdefault(tex, []).append(tuple(idx))
    if cur.pos:
        out.append(cur)
    return out


def pit_lane(tr):
    p = tr.spec['pit']
    side = 1 if p['side'] == 'left' else -1
    a, b = p['range']
    span = (b - a) % tr.length
    m = Mesh()
    k = max(2, int(span / 6.0))
    prev = None
    for i in range(k + 1):
        s = a + span * i / k
        z = tr.z(s) + PIT_LIFT
        row = []
        for d in (p['lane_offset'] - p['lane_width'] / 2, p['lane_offset'] + p['lane_width'] / 2):
            x, y = tr.line.offset(s, d * side)
            row.append(m.vert(None, world_cm((x, y), z), (s / UV_ROAD_M, (d - p['lane_offset']) / p['lane_width'] + 0.5), COL_GROUND, UP))
        if prev:
            m.quad(TEX['asphalt'], prev[0], prev[1], row[0], row[1], UP)
        prev = row
    return m


def place_rec(oid, pos, yaw, kind):
    return dict(id=oid, pos=pos, q=quat_yaw(yaw), tail=bytes((kind, 0, 0, 0, 0)), cells=[])


def ground_place(tr, oid, c, yaw):
    m = tr.objects.get(oid)
    if not m:
        return ground_at(tr, c)
    bottom = min(p[2] for p in m['pos'])
    cy, sy = math.cos(yaw), math.sin(yaw)
    low = [(c[0] + (p[0] * cy - p[1] * sy) / CM, c[1] + (p[0] * sy + p[1] * cy) / CM)
           for p in m['pos'] if p[2] <= bottom + GROUND_BAND_M * CM]
    return min(ground_z(tr, q, tr.level) for q in low) - bottom / CM


def ground_at(tr, c):
    return ground_z(tr, c, tr.level)


def prop_base(tr, oid):
    m = tr.objects.get(oid)
    if not m:
        return 0.0
    return -min(p[2] for p in m['pos'])


def props(tr):
    recs = []
    foot = []
    for p in tr.spec['props']:
        oid = OBJ[p['object']]
        if 'at' in p:
            s = p['at']
            c = tr.line.at(s)
            t = tr.line.tangent(s)
            yaw = math.atan2(t[1], t[0]) + (math.pi / 2 if p.get('across') else 0.0) + math.radians(p.get('turn', 0.0))
            recs.append(place_rec(oid, world_cm(c, min(tr.z(s) + prop_base(tr, oid) / CM, ground_place(tr, oid, c, yaw))), yaw,
                                  PLACE_SCENERY))
            foot.append((c, 16.0))
            continue
        if p.get('pit_ends'):
            pit = tr.spec['pit']
            side = 1 if pit['side'] == 'left' else -1
            for k, s in enumerate(pit['range']):
                t = tr.line.tangent(s)
                yaw = math.atan2(t[1], t[0])
                inward = 1 if k == 0 else -1
                if p['object'] == 'concrete_block':
                    for j in range(PIT_END_BLOCKS):
                        d = (pit['lane_offset'] - pit['lane_width'] / 4 + j * pit['lane_width'] / 2) * side
                        c = tr.line.offset(s, d)
                        recs.append(place_rec(oid, world_cm(c, tr.z(s) + prop_base(tr, oid) / CM), yaw, PLACE_SCENERY))
                else:
                    for j in range(PIT_END_CONES):
                        d = (pit['lane_offset'] - pit['lane_width'] / 3 + j * pit['lane_width'] / 3) * side
                        c = tr.line.offset(s + inward * 3.0, d)
                        recs.append(place_rec(oid, world_cm(c, tr.z(s) + prop_base(tr, oid) / CM), yaw, PLACE_SCENERY))
            continue
        a, b = p['range']
        span = (b - a) % tr.length
        side = 1 if p['side'] == 'left' else -1
        if 'spacing' in p:
            k = max(1, int(span / p['spacing']))
            spots = [a + span * (i + 0.5) / k for i in range(k)]
        else:
            k = p['repeat']
            spots = [a + span * (i + 0.5) / k for i in range(k)]
        for i, s in enumerate(spots):
            oid = p['ids'][i % len(p['ids'])] if 'ids' in p else oid
            base = tr.cross(s)['left' if side > 0 else 'right'] if p.get('from_wall') else 0.0
            c = tr.line.offset(s, (base + p['offset']) * side)
            t = tr.line.tangent(s)
            yaw = math.atan2(t[1], t[0]) - math.pi / 2
            front = FRONT.get(oid, 1)
            if front * side < 0:
                yaw += math.pi
            if p.get('along'):
                yaw = math.atan2(t[1], t[0]) + (math.pi if p.get('flip') else 0.0)
            recs.append(place_rec(oid, world_cm(c, ground_place(tr, oid, c, yaw)), yaw, PLACE_SCENERY))
            m = tr.objects.get(oid)
            r = 10.0
            if m:
                r = max(math.hypot(q[0], q[1]) for q in m['pos']) / CM
            foot.append((c, r))
    for p in tr.spec.get('backdrop', []):
        oid = p['ids'][0] if 'ids' in p else OBJ[p['object']]
        c = tuple(p['xy'])
        recs.append(place_rec(oid, world_cm(c, tr.z(tr.nearest(c, 6)[1]) - tr.spec['terrain']['below_track']),
                              math.radians(p['yaw']), PLACE_SCENERY))
        m = tr.objects.get(oid)
        foot.append((c, max(math.hypot(q[0], q[1]) for q in m['pos']) / CM if m else 50.0))
    pit = tr.spec['pit']
    side = 1 if pit['side'] == 'left' else -1
    a, b = pit['range']
    span = (b - a) % tr.length
    for i in range(int(span / 10) + 1):
        foot.append((tr.line.offset(a + i * 10, pit['lane_offset'] * side), pit['lane_width']))
    tc = tr.spec['trees']
    rnd = random.Random(tc['seed'])
    pts = tr.spec['centreline']
    x0 = min(q[0] for q in pts) - tc['margin']
    x1 = max(q[0] for q in pts) + tc['margin']
    y0 = min(q[1] for q in pts) - tc['margin']
    y1 = max(q[1] for q in pts) + tc['margin']
    trees = []
    tries = 0
    while len(trees) < tc['count'] and tries < tc['count'] * 200:
        tries += 1
        c = (rnd.uniform(x0, x1), rnd.uniform(y0, y1))
        d, s = tr.nearest(c, 6)
        cs = tr.cross(s)
        if d < max(tc['track_gap'], max(cs['left'], cs['right']) + tc['wall_gap']):
            continue
        if tr.is_water(c) or tr.shore_dist(c) < tc['water_gap'] and not inside(c, tr.lawn):
            continue
        if inside(c, tr.lawn) and tr.shore_dist(c) < tc['water_gap']:
            continue
        if any(math.dist(c, f) < r + tc['building_gap'] for f, r in foot):
            continue
        if any(math.dist(c, q) < 9.0 for q in trees):
            continue
        trees.append(c)
        oid = TREES[len(trees) % len(TREES)]
        yaw = rnd.uniform(0, 2 * math.pi)
        recs.append(place_rec(oid, world_cm(c, ground_place(tr, oid, c, yaw)), yaw, PLACE_SCENERY))
    return recs


def racing_line(tr, n=1000):
    ss = [tr.length * i / n for i in range(n)]
    k = [tr.line.curvature(s) for s in ss]
    w = max(1, int(RACING_SMOOTH_M / (tr.length / n)))
    ks = [sum(k[(i + j) % n] for j in range(-w, w + 1)) / (2 * w + 1) for i in range(n)]
    out = []
    for s, kk in zip(ss, ks):
        shift = max(-RACING_SHIFT_MAX, min(RACING_SHIFT_MAX, kk * 120.0))
        out.append((s, shift))
    return out


def bezier_loop(tr, offsets):
    n = SPLINE_SEGMENTS
    marks = [0.0]
    total = sum(1.0 + 40.0 * abs(tr.line.curvature(tr.length * i / 400)) for i in range(400))
    acc = 0.0
    target = total / n
    for i in range(400):
        acc += 1.0 + 40.0 * abs(tr.line.curvature(tr.length * i / 400))
        if acc >= target * len(marks) and len(marks) < n:
            marks.append(tr.length * (i + 1) / 400)
    pts = []
    for s in marks:
        d = offsets(s)
        x, y = tr.line.offset(s, d)
        pts.append(world_cm((x, y), tr.z(s)))
    segs = []
    m = len(pts)
    for i in range(m):
        p0, p1, p2, p3 = pts[i - 1], pts[i], pts[(i + 1) % m], pts[(i + 2) % m]
        c1 = tuple(p1[k] + (p2[k] - p0[k]) / 6 for k in range(3))
        c2 = tuple(p2[k] - (p3[k] - p1[k]) / 6 for k in range(3))
        segs.append(p1 + c1 + c2 + p2)
    return segs


def lookup(table, s, length):
    n = len(table)
    i = int((s % length) / length * n) % n
    return table[i][1]


def waypoints(tr, cams):
    wps = []

    def wp(i, kind, p, z, links=(), f10=-1):
        wps.append(dict(id=i, f10=f10, kind=kind, pos=(p[0] * CM, p[1] * CM, z), f24=0, f1a=0, w1=WP_BOX, w2=WP_BOX,
                        links=list(links), c=[], d=[]))
    st = tr.spec['start']
    wp(1, KIND_START, tr.line.at(st['s']), WP_DROP_Z, f10=0)
    for k, s in enumerate(tr.spec['sectors']):
        wp(11 + k, KIND_SECTOR, tr.line.at(s), WP_DROP_Z)
    rows = st['grid_rows']
    for k in range(rows * 2):
        back = BACK_GRID_M + 6.0 + (k // 2) * st['grid_spacing'] + (k % 2) * st['grid_spacing'] / 2
        side = 1 if k % 2 == 0 else -1
        wp(201 + k, KIND_GRID_BACK, tr.line.offset(st['s'] - back, side * st['grid_lateral']), WP_DROP_Z,
           [LINK_LEFT if side > 0 else LINK_RIGHT])
    for k, (s, side, d) in enumerate(cams):
        c = tr.line.offset(s, side * d)
        wp(30 + k, KIND_CAMERA, c, (tr.z(s) + CAMERA_HEIGHT) * CM, [CAMERA_ZOOM if k % 2 == 0 else 0, 0, 0])
    for k, (s, side, d) in enumerate(cams):
        wp(51 + k, KIND_SWITCH, tr.line.at(s - SWITCH_LEAD_M), WP_DROP_Z, [30 + k, 0, 0])
    for k in range(HIGH_CAMERAS):
        s = tr.length * (k + 0.5) / HIGH_CAMERAS
        c = tr.cross(s)
        side = 1 if k % 2 == 0 else -1
        p = tr.line.offset(s, side * ((c['left'] if side > 0 else c['right']) + 8.0))
        wp(73 + k, KIND_HIGH_CAMERA, p, (tr.z(s) + HIGH_CAMERA_HEIGHT) * CM)
    for k in range(rows * 2):
        back = 6.0 + (k // 2) * st['grid_spacing'] + (k % 2) * st['grid_spacing'] / 2
        side = 1 if k % 2 == 0 else -1
        wp(101 + k, KIND_GRID, tr.line.offset(st['s'] - back, side * st['grid_lateral']), WP_DROP_Z,
           [LINK_LEFT if side > 0 else LINK_RIGHT])
    pts = tr.spec['centreline']
    mid = (sum(p[0] for p in pts) / len(pts), sum(p[1] for p in pts) / len(pts))
    wp(90, KIND_FLYBY, mid, (FLYBY_HEIGHT + tr.z(0)) * CM)
    return wps


def cameras(tr, recs):
    block = tr.spec['object_block']
    obstacles = [(r['pos'][0] / CM, r['pos'][1] / CM) for r in recs
                 if r['id'] not in TREES and not block <= r['id'] < block + OBJECT_BLOCK_SIZE]
    cams = []
    n = int(tr.length / CAMERA_SPACING_M)
    for k in range(n):
        s0 = tr.length * (k + 0.3) / n
        best = None
        for ds in CAMERA_SHIFTS_M:
            s = (s0 + ds) % tr.length
            kk = tr.line.curvature(s + 20)
            side = -1 if kk > 0 else 1
            c = tr.cross(s)
            for out in CAMERA_OUT_M:
                d = (c['left'] if side > 0 else c['right']) + out
                p = tr.line.offset(s, d * side)
                clear = min((math.dist(p, o) for o in obstacles), default=1e9)
                if best is None or clear > best[0]:
                    best = (clear, s, side, d)
                if clear >= CAMERA_CLEAR_M:
                    break
            if best[0] >= CAMERA_CLEAR_M:
                break
        cams.append(best[1:])
    return cams


class ReverseLine:
    def __init__(self, line):
        self.fwd = line
        self.length = line.length

    def back(self, s):
        return (self.length - s) % self.length

    def at(self, s):
        return self.fwd.at(self.back(s))

    def tangent(self, s, h=2.0):
        tx, ty = self.fwd.tangent(self.back(s), h)
        return (-tx, -ty)

    def left(self, s):
        nx, ny = self.fwd.left(self.back(s))
        return (-nx, -ny)

    def curvature(self, s, h=6.0):
        return -self.fwd.curvature(self.back(s), h)

    def offset(self, s, d):
        return self.fwd.offset(self.back(s), -d)


class ReverseTrack:
    def __init__(self, tr):
        self.fwd = tr
        self.line = ReverseLine(tr.line)
        self.length = tr.length
        spec = dict(tr.spec)
        spec['start'] = dict(tr.spec['start'], s=self.line.back(tr.spec['start']['s']))
        spec['sectors'] = sorted(self.line.back(s) for s in tr.spec['sectors'])
        self.spec = spec

    def z(self, s):
        return self.fwd.z(self.line.back(s))

    def cross(self, s):
        c = self.fwd.cross(self.line.back(s))
        return dict(c, s=s, left=c['right'], right=c['left'], surf_l=c['surf_r'], surf_r=c['surf_l'])


def ribbon_reverse(rb):
    sl = rb['slices']
    out = [dict(pts=list(reversed(x['pts'])), segs=list(reversed(x['segs'])), flag=x['flag']) for x in sl[:1] + sl[:0:-1]]
    return dict(rb, slices=out)


def drive_group(tr, recs, rb):
    wps = waypoints(tr, cameras(tr, recs))
    race = racing_line(tr)
    shift = (lambda s: lookup(race, s, tr.length))
    lanes = [shift, lambda s: 0.0, lambda s: shift(s) + 2.0, lambda s: shift(s) - 2.0]
    return wps, [bezier_loop(tr, f) for f in lanes], rb


def environment(spec):
    e = spec['environment']
    subs = [(205, [e['sky_texture']]), (203, list(e['fog_rgb'])), (202, list(e['haze_rgb'])), (200, list(SKY_SET)),
            (206, [e['sky_texture_lit']]), (207, list(SKY_SET_LIT)), (208, [FOG_DEFAULT]),
            (520, list(e['light_day']) + [0, 0]), (521, list(e['light_dusk']) + [0, 0])]
    return [([0, 1, 0, 0, len(subs)], subs)]


def draw_outline(tr, size, pad, width, color, bg, dot=None):
    img = Image.new('RGBA', size, bg)
    d = ImageDraw.Draw(img)
    pts = tr.spec['centreline']
    xs = [p[0] for p in pts]
    ys = [p[1] for p in pts]
    sc = min((size[0] - 2 * pad) / (max(xs) - min(xs)), (size[1] - 2 * pad) / (max(ys) - min(ys)))
    ox = (size[0] - (max(xs) - min(xs)) * sc) / 2
    oy = (size[1] - (max(ys) - min(ys)) * sc) / 2

    def px(p):
        return (ox + (p[0] - min(xs)) * sc, oy + (max(ys) - p[1]) * sc)
    line = [px(p) for p in pts]
    d.line(line + [line[0]], fill=color, width=width, joint='curve')
    return img, px, sc


def plan_view(tr, size, pad):
    w, h = size
    pic = Image.new('RGBA', size, COLOR_GRASS + (255,))
    d = ImageDraw.Draw(pic)
    pts = tr.spec['centreline']
    xs = [p[0] for p in pts]
    ys = [p[1] for p in pts]
    sc = min((w - 2 * pad) / (max(xs) - min(xs)), (h - 2 * pad) / (max(ys) - min(ys)))
    ox = (w - (max(xs) - min(xs)) * sc) / 2 - min(xs) * sc
    oy = (h - (max(ys) - min(ys)) * sc) / 2 + max(ys) * sc

    def px(p):
        return (ox + p[0] * sc, oy - p[1] * sc)
    for k in range(0, h, 24):
        d.rectangle([0, k, w, k + 11], fill=COLOR_GRASS2 + (255,))
    for poly in (tr.lake, tr.pond):
        d.polygon([px(p) for p in poly], fill=COLOR_WATER + (255,))
    d.polygon([px(p) for p in tr.lawn], fill=COLOR_GRASS + (255,))
    road = max(3, int(tr.spec['road']['width'] * sc))
    line = [px(p) for p in pts]
    d.line(line + [line[0]], fill=COLOR_KERB + (255,), width=road + 4, joint='curve')
    d.line(line + [line[0]], fill=COLOR_ROAD + (255,), width=road, joint='curve')
    s0 = tr.spec['start']['s']
    a = px(tr.line.offset(s0, tr.half))
    b = px(tr.line.offset(s0, -tr.half))
    d.line([a, b], fill=COLOR_WHITE + (255,), width=3)
    return pic


def menu_texture(tr):
    img = Image.new('RGBA', (MENU_SIZE, MENU_SIZE), COLOR_CLEAR)
    x, y, w, h = MENU_PICTURE
    photo = tr.spec.get('menu_photo')
    if photo:
        img.paste(Image.open(os.path.join(TRACKS, photo)).convert('RGBA').resize((w, h), Image.LANCZOS), (x, y))
    else:
        img.paste(plan_view(tr, (w, h), 14), (x, y))
    ow, oh = MENU_OUTLINE
    full, px, _ = draw_outline(tr, (ow, oh * 2), 18, 7, COLOR_WHITE + (255,), COLOR_CLEAR)
    y1 = y + h + 10
    img.paste(full.crop((0, 0, ow, oh)), (4, y1))
    img.paste(full.crop((0, oh, ow, oh * 2)), (4 + ow + 8, y1))
    small, _, _ = draw_outline(tr, MENU_SMALL, 4, 2, COLOR_WHITE + (255,), COLOR_CLEAR)
    sx = 4 + 2 * ow + 16
    img.paste(small, (sx, y1))
    dot = Image.new('RGBA', (MENU_DOT, MENU_DOT), (0, 0, 0, 0))
    ImageDraw.Draw(dot).ellipse([1, 1, MENU_DOT - 2, MENU_DOT - 2], fill=COLOR_DOT + (255,))
    img.paste(dot, (sx, y1 + MENU_SMALL[1] + 6))
    flag = Image.new('RGBA', MENU_FLAG, COLOR_WHITE + (255,))
    fd = ImageDraw.Draw(flag)
    r = MENU_FLAG[1] * 0.3
    fd.ellipse([MENU_FLAG[0] / 2 - r, MENU_FLAG[1] / 2 - r, MENU_FLAG[0] / 2 + r, MENU_FLAG[1] / 2 + r], fill=COLOR_FLAG + (255,))
    fd.rectangle([0, 0, MENU_FLAG[0] - 1, MENU_FLAG[1] - 1], outline=(200, 200, 200, 255))
    fx = MENU_SIZE - MENU_FLAG[0] - 4
    fy = MENU_SIZE - MENU_FLAG[1] - 4
    img.paste(flag, (fx, fy))
    mods = [MENU_PICTURE, (4, y1, ow, oh), (4 + ow + 8, y1, ow, oh), (sx, y1) + MENU_SMALL,
            (sx, y1 + MENU_SMALL[1] + 6, MENU_DOT, MENU_DOT), (fx, fy) + MENU_FLAG]
    pts = tr.spec['centreline']
    trail = []
    for k in range(MENU_FRAMES):
        p = pts[int(k * len(pts) / MENU_FRAMES)]
        q = px(p)
        trail.append((int(round(q[0] - MENU_DOT / 2)), int(round(q[1] - MENU_DOT / 2))))
    return img, mods, trail


def rect_of(items, mods):
    x0 = min(x for _, x, _ in items)
    y0 = min(y for _, _, y in items)
    x1 = max(x + mods[m][2] for m, x, _ in items)
    y1 = max(y + mods[m][3] for m, _, y in items)
    return (x0, y0, (x1 - x0) & 0xff, (y1 - y0) & 0xff)


def sprite_build(img_id, mods, frames_items, anims):
    fms, frames, rects = [], [], []
    for items in frames_items:
        frames.append((len(items), len(fms)))
        for m, x, y in items:
            fms.append((m, x, y, 0))
        rects.append(rect_of(items, mods))
    afs = []
    an = []
    for seq in anims:
        an.append((len(seq), len(afs)))
        afs.extend((f, ANIM_STEP, 0, 0, 0) for f in seq)
    return dict(ver=SPRITE_VERSION, flags=SPRITE_FLAGS, img=img_id, mods=mods, fms=fms, frames=frames, rects=rects,
                afs=afs, anims=an)


def menu_sprite(tr, img_id):
    img, mods, trail = menu_texture(tr)
    oh = MENU_OUTLINE[1]
    frames = [[(0, 0, 0)], [(1, 0, 0), (2, 0, oh)], [(3, 0, 0)], [(5, 0, 0)]]
    trail_y = []
    for x, y in trail:
        frames.append([(1, 0, 0), (2, 0, oh), (4, x, y)])
        trail_y.append(len(frames) - 1)
    seq = trail_y
    return img, sprite_build(img_id, mods, frames, [seq, list(reversed(seq))])


def minimap(tr, img_id):
    pts = tr.spec['centreline']
    xs = [p[0] for p in pts]
    ys = [p[1] for p in pts]
    w = MAP_SIZE
    h = MAP_SIZE - MAP_TOP
    pad = 6
    sc = min((w - 2 * pad) / (max(xs) - min(xs)), (h - 2 * pad) / (max(ys) - min(ys)))
    iw = w
    ih = int(math.ceil((max(ys) - min(ys)) * sc + 2 * pad))
    top = MAP_SIZE - ih
    ox = (iw - (max(xs) - min(xs)) * sc) / 2 - min(xs) * sc
    oy = (ih - (max(ys) - min(ys)) * sc) / 2 + max(ys) * sc
    img = Image.new('RGBA', (MAP_SIZE, MAP_SIZE), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    line = [(ox + p[0] * sc, top + oy - p[1] * sc) for p in pts]
    d.line(line + [line[0]], fill=COLOR_WHITE + (MAP_GLOW_ALPHA,), width=MAP_GLOW_WIDTH, joint='curve')
    d.line(line + [line[0]], fill=COLOR_WHITE + (255,), width=MAP_LINE_WIDTH, joint='curve')
    hx, hy = line[1][0] - line[0][0], line[1][1] - line[0][1]
    hl = math.hypot(hx, hy) or 1.0
    nx, ny = -hy / hl * MAP_TICK, hx / hl * MAP_TICK
    d.line([(line[0][0] - nx, line[0][1] - ny), (line[0][0] + nx, line[0][1] + ny)], fill=COLOR_WHITE + (255,),
           width=MAP_LINE_WIDTH - 1)
    d.rectangle([0, 0, 6, 6], fill=(0, 0, 0, 0))
    d.ellipse([0, 0, 6, 6], fill=COLOR_DOT + (255,))
    d.ellipse([0, 10, 8, 18], fill=COLOR_DOT2 + (255,))
    origin = (int(round(ox)), int(round(oy)))
    vx = (2 - origin[0]) / sc
    vy = -((ih - 3) - origin[1]) / sc
    vec = (int(round(vx * CM)), int(round(vy * CM)))
    vpx = (origin[0] + int(round(vec[0] / CM * sc)), origin[1] - int(round(vec[1] / CM * sc)))
    mods = [(0, top, iw, ih)] + list(MAP_DOTS)
    frames = [[(0, 0, 0), (1, origin[0], origin[1]), (1, vpx[0], vpx[1])], [(2, -3, -3)], [(3, -4, -4)]]
    return img, sprite_build(img_id, mods, frames, []), vec, sc


def compile_track(spec, app, out_dir, quiet=False):
    tr = Track(spec, app)
    slices_s = tr.samples(SLICE_MIN_M, SLICE_MAX_M, SLICE_RADIUS_K, SLICE_TARGET)
    rb = ribbon_build(tr, slices_s)
    vis = tr.samples(VIS_MIN_M, VIS_MAX_M, VIS_RADIUS_K)
    tiles = road_tiles(tr, vis)
    ground, waters, level = terrain(tr)
    pit = pit_lane(tr)
    base = spec['object_block']
    meshes = {}
    recs = []
    nid = base
    for kind, group in ((PLACE_GROUND, tiles), (PLACE_GROUND, ground), (PLACE_SCENERY, waters), (PLACE_SCENERY, [pit])):
        for m in group:
            for part in split_mesh(m):
                o, data = part.localise()
                meshes[nid] = data
                recs.append(dict(id=nid, pos=o, q=(0.0, 0.0, 0.0, 1.0), tail=bytes((kind, 0, 0, 0, 0)), cells=[]))
                nid += 1
    recs += props(tr)
    tex_menu, tex_map = spec['texture_block'], spec['texture_block'] + 1
    menu_img, menu_spr = menu_sprite(tr, tex_menu)
    map_img, map_spr, vec, map_sc = minimap(tr, tex_map)
    e = spec['environment']
    sun = struct.pack('<4B3f', *e['sun_rgba'], *(v * SUN_DISTANCE * CM for v in e['sun_dir']))
    ids = sorted({r['id'] for r in recs})
    groups = []
    for wps, splines, ribbon in (drive_group(tr, recs, rb), drive_group(ReverseTrack(tr), recs, ribbon_reverse(rb))):
        rd = dict(ver=RDVER_VERSION, a=0, b=RDVER_NO_CELLS, recs=recs, lights=[(0, sun)], splines=splines, vec=vec,
                  ids=[(i, 0) for i in ids])
        be = dict(wps=wps, ca=[(0, 0, [])], sc=environment(spec))
        groups.append([be_write(be), rdver_write(rd), ribbon_write(ribbon)])
    group = groups[0]
    h = spec['header']
    secs = [header_write(dict(track_number=spec['track_number'], length_m=spec['length_m'], flags=h['flags'],
                              target_ms=h['target_ms'], unlock=h['unlock'], text_ids=h['text_ids']))]
    secs += [sec for _ in range(QUALITIES) for v in range(VARIANTS) for sec in groups[v >> REVERSE_BIT & 1]]
    secs += [sprite_write(menu_spr), sprite_write(map_spr)]
    secs += [name_write(spec['name'], spec['short_name'])] * LANGUAGES
    secs += [b'']
    secs[-1] = b'\0' * (-len(ba2_write(secs)) % FILE_ALIGN or FILE_ALIGN)
    assert len(secs) == SECTIONS
    mesh_bytes = {k: mesh_write(v) for k, v in meshes.items()}
    tex = {tex_menu: tex_entry(menu_img.tobytes(), MENU_SIZE, MENU_SIZE),
           tex_map: tex_entry(map_img.tobytes(), MAP_SIZE, MAP_SIZE)}
    stats = budget(tr, recs, meshes, rb, group, slices_s, tiles)
    os.makedirs(out_dir, exist_ok=True)
    name = spec['id']
    files = {name + '.ba2': ba2_write(secs), name + '.ba5': align(pack_write(mesh_bytes, True), FILE_ALIGN),
             name + HIRES + '.ba5': align(pack_write(mesh_bytes, True), FILE_ALIGN),
             name + '.ba4': align(pack_write(tex, False), FILE_ALIGN),
             name + HIRES + '.ba4': align(pack_write(tex, False), FILE_ALIGN)}
    assert all(len(b) % FILE_ALIGN == 0 for b in files.values())
    for f, b in files.items():
        with open(os.path.join(out_dir, f), 'wb') as fh:
            fh.write(b)
    menu_img.save(os.path.join(out_dir, name + '_menu.png'))
    map_img.save(os.path.join(out_dir, name + '_minimap.png'))
    stats['files'] = {f: len(b) for f, b in files.items()}
    stats['water_level'] = level
    stats['minimap_cm_per_px'] = CM / map_sc
    with open(os.path.join(out_dir, name + '_stats.json'), 'w', newline='\n') as fh:
        json.dump(stats, fh, indent=1)
    return stats


def budget(tr, recs, meshes, rb, group, slices_s, tiles):
    counts = {}
    for oid, m in tr.objects.items():
        counts[oid] = (len(m['pos']), sum(len(t) for _, t in m['subs']))
    for oid, m in meshes.items():
        counts[oid] = (len(m['pos']), sum(len(t) for _, t in m['subs']))
    drawn_t = sum(counts[r['id']][1] for r in recs if r['id'] in counts)
    drawn_v = sum(counts[r['id']][0] for r in recs if r['id'] in counts)
    own = [counts[k] for k in meshes]
    tile_ext = []
    for r in recs:
        if r['tail'][0] == PLACE_GROUND and r['id'] in meshes:
            ps = meshes[r['id']]['pos']
            tile_ext.append(max(max(p[0] for p in ps) - min(p[0] for p in ps), max(p[1] for p in ps) - min(p[1] for p in ps)) / CM)
    cells = {c for r in recs for c in r['cells']}
    gaps = [((b - a) % tr.length) for a, b in zip(slices_s, slices_s[1:] + slices_s[:1])]
    road_len = 0.0
    for a, b in zip(rb['slices'], rb['slices'][1:] + rb['slices'][:1]):
        road_len += math.dist(a['pts'][4][::2], b['pts'][4][::2]) * RIBBON_UNIT / CM
    st = dict(length_m=round(tr.length, 1), ribbon_length_m=round(road_len, 1), objects=len(recs),
              unique_meshes=len(set(r['id'] for r in recs)), own_meshes=len(meshes), drawn_tris=drawn_t, drawn_verts=drawn_v,
              max_mesh_tris=max(t for _, t in own), max_mesh_verts=max(v for v, _ in own),
              road_tiles=len(tiles), ground_objects=len(tile_ext), max_tile_m=round(max(tile_ext), 1),
              avg_tile_m=round(sum(tile_ext) / len(tile_ext), 1), cells=len(cells), slices=len(rb['slices']),
              slice_gap_min_m=round(min(gaps), 1), slice_gap_max_m=round(max(gaps), 1),
              ribbon_bytes=len(group[2]), placement_bytes=len(group[1]), table_bytes=len(group[0]),
              missing_meshes=sorted({r['id'] for r in recs if r['id'] not in counts}))
    checks = [('tris', drawn_t), ('mesh_tris', st['max_mesh_tris']), ('mesh_verts', st['max_mesh_verts']),
              ('objects', len(recs)), ('tile_m', st['max_tile_m']), ('cells', len(cells)), ('slices', st['slices']),
              ('ribbon_bytes', st['ribbon_bytes'])]
    st['checks'] = {k: dict(value=v, limit=LIMIT[k], ok=v <= LIMIT[k]) for k, v in checks}
    clear = 1e9
    for x in rb['slices']:
        for i in (1, RIBBON_POINTS - 2):
            a, _, c = x['pts'][i]
            p = (-a * RIBBON_UNIT / CM, c * RIBBON_UNIT / CM)
            d = min(poly_dist(p, poly) for poly in tr.water_polys)
            clear = min(clear, -d if tr.is_water(p) else d)
    st['wall_to_water_m'] = round(clear, 1)
    st['ok'] = (all(c['ok'] for c in st['checks'].values()) and not st['missing_meshes']
                and clear >= tr.spec['verge']['water_gap'] - WATER_TOLERANCE)
    return st


def selftest(app):
    import glob
    fails = 0
    n = 0
    for path in sorted(glob.glob(os.path.join(app, '*.ba2'))):
        b = open(path, 'rb').read()
        secs = ba2_read(b)
        ok = ba2_write(secs) == b
        for k in range(1, 1 + QUALITIES * VARIANTS * GROUP, GROUP):
            ok &= be_write(be_read(secs[k])) == secs[k]
            t = be_read(secs[k])
            h0, h1, h4 = be_sizes(t['wps'], t['sc'])
            ok &= t['head'][:2] == [h0, h1] and t['head'][4] == h4
            t.pop('head')
            t.pop('n')
            ok &= be_write(t) == secs[k]
            ok &= rdver_write(rdver_read(secs[k + 1])) == secs[k + 1]
            ok &= ribbon_write(ribbon_read(secs[k + 2])) == secs[k + 2]
        for k in (SPRITE_MENU, SPRITE_MAP):
            ok &= sprite_write(sprite_read(secs[k])) == secs[k]
        n += 1
        fails += not ok
        print('%-40s %s' % (os.path.basename(path), 'ok' if ok else 'MISMATCH'))
    print('round trip: %d files, %d mismatches' % (n, fails))
    return fails == 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('track', nargs='?', default='japan1')
    ap.add_argument('--app', default=APP)
    ap.add_argument('--out', default=None)
    ap.add_argument('--selftest', action='store_true')
    a = ap.parse_args()
    if a.selftest:
        sys.exit(0 if selftest(a.app) else 1)
    spec = json.load(open(os.path.join(TRACKS, a.track + '.json'), encoding='utf-8'))
    out = a.out or os.path.join(OUT, a.track)
    st = compile_track(spec, a.app, out)
    for k, c in st['checks'].items():
        print('%-13s %9s / %-9s %s' % (k, c['value'], c['limit'], 'ok' if c['ok'] else 'OVER'))
    print('%-13s %9s m' % ('wall_to_water', st['wall_to_water_m']))
    print('files:', ', '.join('%s %d' % kv for kv in st['files'].items()))
    if not st['ok']:
        print('budget check failed')
        sys.exit(1)


if __name__ == '__main__':
    main()
