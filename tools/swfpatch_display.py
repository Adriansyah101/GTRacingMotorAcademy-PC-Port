import math
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from swfpatch_controls import BR, Swf, tag, tags  # noqa: E402
from swfpatch_exit import (bitmap_shape, build_place2, lossless2, parse_place2, png,  # noqa: E402
                           sd_round_rect, cover, blur)

PX = 20


def sprite_tags(body):
    return tags(body, 4, len(body))


def first_place(s, sid, depth):
    for c, b, _ in sprite_tags(s.sprites[sid]):
        if c == 26 and b[0] & 2 and parse_place2(b)['depth'] == depth:
            return parse_place2(b)
    raise SystemExit('no depth %d in sprite %d' % (depth, sid))


def shape_box(s, sid):
    for c, b, _ in s.top:
        if c in (2, 22, 32) and struct.unpack_from('<H', b)[0] == sid:
            r = BR(b, 2)
            n = r.u(5)
            return [r.sg(n) for _ in range(4)]
    raise SystemExit('no shape %d' % sid)


SLAB = ((86, 103), (291, 103), (298, 111), (285, 194), (272, 208), (3, 208), (3, 203))
SLAB_TOP, SLAB_BOTTOM = 103.0, 208.0
SLAB_LIP = 6.0
BACK = 103.0
STAND_X = 167.0
W, H = 300, 212


def sd_convex(x, y, pts):
    d = -1e9
    for k, (x0, y0) in enumerate(pts):
        x1, y1 = pts[(k + 1) % len(pts)]
        dx, dy = x1 - x0, y1 - y0
        d = max(d, ((x - x0) * dy - (y - y0) * dx) / math.hypot(dx, dy))
    return d


def smooth(a, b, v):
    t = min(max((v - a) / (b - a), 0.0), 1.0)
    return t * t * (3 - 2 * t)


def slab_colour(x, y, d):
    v = (y - SLAB_TOP) / (SLAB_BOTTOM - SLAB_TOP)
    slant = x + 0.62 * (y - SLAB_TOP)
    u = smooth(90, 320, slant)
    c = [10 + 16 * u, 34 + 92 * u, 92 + 138 * u]
    shade = 0.78 * smooth(190, 150, slant) * smooth(0.05, 0.45, v)
    band = 0.40 * smooth(214, 222, slant) * smooth(262, 254, slant)
    c = [k * (1 - max(shade, band)) for k in c]
    haze = 0.30 * smooth(0.40, 0.0, v) * smooth(200, 120, slant)
    c = [k + (150 - k) * haze for k in c]
    lip = smooth(SLAB_BOTTOM - SLAB_LIP - 1, SLAB_BOTTOM - SLAB_LIP + 1, y)
    c = [k * (1 - lip) + n * lip for k, n in zip(c, (4, 14, 120))]
    edge = smooth(-2.2, -0.6, d)
    return [k + (n - k) * 0.55 * edge for k, n in zip(c, (120, 170, 235))]


def picture():
    w, h = W, H
    out = []
    for y in range(h):
        for x in range(w):
            d = sd_convex(x + 0.5, y + 0.5, SLAB)
            a = cover(d, 1.0)
            out.append(slab_colour(x + 0.5, y + 0.5, d) + [255 * a] if a > 0 else [0, 0, 0, 0])
    back = BACK
    cx = STAND_X
    sw, sh_ = 170.0, 112.0
    sy0 = back - 92
    bez = (cx, sy0 + sh_ / 2, sw / 2, sh_ / 2)
    scr = (cx, sy0 + sh_ / 2 - 2, sw / 2 - 7, sh_ / 2 - 9)
    base_y = back + 40
    shadow = [0.0] * (w * h)
    for y in range(h):
        for x in range(w):
            d = math.hypot((x - cx) / 62.0, (y - base_y - 4) / 11.0) - 1
            shadow[y * w + x] = cover(d * 10, 1.0)
    shadow = blur(shadow, w, h, 4)
    for y in range(h):
        for x in range(w):
            p = out[y * w + x]
            k = shadow[y * w + x] * 0.55
            out[y * w + x] = [p[0] * (1 - k), p[1] * (1 - k), p[2] * (1 - k), p[3]]

    def put(x, y, col, a):
        if a <= 0:
            return
        p = out[y * w + x]
        pa = p[3] / 255.0
        na = a + pa * (1 - a)
        if na <= 0:
            return
        out[y * w + x] = [(col[k] * a + p[k] * pa * (1 - a)) / na for k in range(3)] + [na * 255]

    for y in range(h):
        for x in range(w):
            fx, fy = x + 0.5, y + 0.5
            d = sd_round_rect(fx, fy, cx, base_y, 44, 6, 6)
            a = cover(d, 1.0)
            if a > 0:
                t = (fy - (base_y - 6)) / 12
                g = 150 - 70 * t
                put(x, y, (g, g, g + 6), a)
            if sy0 + sh_ - 4 <= fy <= base_y:
                t = (fy - (sy0 + sh_)) / max(base_y - sy0 - sh_, 1)
                hwid = 11 + 5 * t
                d = abs(fx - cx) - hwid
                a = cover(d, 1.0)
                g = 120 + 50 * (1 - abs(fx - cx) / hwid) if hwid else 120
                put(x, y, (g, g, g + 6), a)
            d = sd_round_rect(fx, fy, *bez, 8)
            a = cover(d, 1.0)
            if a > 0:
                inner = cover(d + 1.6, 1.0)
                c = [28 * inner + 125 * (1 - inner)] * 3
                c[2] += 6
                put(x, y, c, a)
            d = sd_round_rect(fx, fy, *scr, 3)
            a = cover(d, 1.0)
            if a > 0:
                u = (fx - (scr[0] - scr[2])) / (2 * scr[2])
                v = (fy - (scr[1] - scr[3])) / (2 * scr[3])
                c = [10 + 30 * u, 60 + 90 * (1 - v) + 40 * u, 150 + 90 * (1 - v)]
                glow = math.exp(-((u - 0.35) ** 2 * 6 + (v - 0.3) ** 2 * 8))
                c = [c[k] + (255 - c[k]) * 0.35 * glow for k in range(3)]
                if u + v * 0.6 < 0.62:
                    c = [c[k] + (255 - c[k]) * 0.12 for k in range(3)]
                put(x, y, c, a)
    rgba = bytearray()
    for p in out:
        rgba += bytes(int(round(min(max(v, 0), 255))) for v in p)
    return bytes(rgba)


def main():
    src, dst = sys.argv[1], sys.argv[2]
    s = Swf(open(src, 'rb').read())
    aom, _ = s.child(None, 'AllOptionsMenu')
    cc, _ = s.child(aom, 'btnCustomSupport')
    ctl, _ = s.child(aom, 'btnControls')
    cc_tile, ctl_tile = first_place(s, cc, 1), first_place(s, ctl, 1)
    box = shape_box(s, cc_tile['char'])
    sc = PX
    x0 = int(round((box[0] + box[1]) / 2 - W * sc / 2))
    y0 = int(round((box[2] + box[3]) / 2 - H * sc / 2))
    w, h, rgba = W, H, picture()
    if '--png' in sys.argv:
        png(sys.argv[sys.argv.index('--png') + 1], w, h, rgba)

    ids = set(s.sprites) | set(s.texts)
    for c, b, _ in s.top:
        if c in (2, 6, 10, 11, 14, 20, 21, 22, 32, 33, 34, 35, 36, 37, 39, 46, 48, 60, 75, 83, 84, 90, 200) \
                and len(b) >= 2:
            ids.add(struct.unpack_from('<H', b)[0])
    nbid, nshid, nbtn = (max(ids) + k for k in range(1, 4))
    defs = [lossless2(nbid, w, h, rgba),
            bitmap_shape(nshid, nbid, x0, y0, x0 + int(w * sc), y0 + int(h * sc), int(sc))]
    dx = cc_tile['matrix'][4] - ctl_tile['matrix'][4]
    dy = cc_tile['matrix'][5] - ctl_tile['matrix'][5]
    sid, frames = struct.unpack_from('<HH', s.sprites[ctl])
    new = []
    for c, b, r in sprite_tags(s.sprites[ctl]):
        if c == 26:
            p = parse_place2(b)
            if p['flags'] & 2 and p['char'] == ctl_tile['char']:
                p['char'] = nshid
            if p['flags'] & 4:
                m = p['matrix']
                p['matrix'] = m[:4] + (m[4] + dx, m[5] + dy)
            new.append(build_place2(p))
            continue
        if c == 70:
            raise SystemExit('btnControls: PlaceObject3 not handled')
        new.append(r)
    defs.append(tag(39, struct.pack('<HH', nbtn, frames) + b''.join(new)))

    out, placed = [], 0
    for code, body, raw in s.top:
        if code == 39 and struct.unpack_from('<H', body)[0] == aom:
            out += defs
            usid, uframes = struct.unpack_from('<HH', body)
            nb = []
            for c, b, r in sprite_tags(body):
                if c == 26 and b[0] & 2 and parse_place2(b)['char'] == cc:
                    p = parse_place2(b)
                    p['char'] = nbtn
                    nb.append(build_place2(p))
                    placed += 1
                    continue
                nb.append(r)
            out.append(tag(39, struct.pack('<HH', usid, uframes) + b''.join(nb)))
        else:
            out.append(raw)
    if not placed:
        raise SystemExit('btnCustomSupport not placed in AllOptionsMenu')
    body = s.d[8:s.start] + b''.join(out)
    open(dst, 'wb').write(b'FWS' + s.d[3:4] + struct.pack('<I', 8 + len(body)) + body)
    print('%s: Display tile %dx%d (bitmap %d, shape %d) on a copy of btnControls %d as button %d, '
          'moved %d,%d twips' % (os.path.basename(dst), w, h, nbid, nshid, ctl, nbtn, dx, dy))


if __name__ == '__main__':
    main()
