import math
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from swfpatch_controls import tag  # noqa: E402
from swfpatch_exit import bitmap_shape, blur, build_place2, cover, lossless2, png, sd_round_rect  # noqa: E402

PX = 20
RES = 2
HALF = 53.0
TILE = 49.5
RADIUS, BORDER = 11.0, 4.0
SHADOW_AT = 2.0
GLYPH_WHITE = (255, 222)
ONE = 65536


def sd_segment(x, y, x0, y0, x1, y1, r):
    dx, dy = x1 - x0, y1 - y0
    t = min(max(((x - x0) * dx + (y - y0) * dy) / (dx * dx + dy * dy), 0.0), 1.0)
    return math.hypot(x - x0 - t * dx, y - y0 - t * dy) - r


def sd_ring(x, y, cx, cy, r, half):
    return abs(math.hypot(x - cx, y - cy) - r) - half


def sd_plus(x, y):
    return min(sd_round_rect(x, y, 0, 0, 27, 7, 2.5), sd_round_rect(x, y, 0, 0, 7, 27, 2.5))


def sd_cross(x, y):
    return min(sd_segment(x, y, -19, -19, 19, 19, 6.5), sd_segment(x, y, -19, 19, 19, -19, 6.5))


def sd_key(x, y):
    bow = sd_ring(x, y, -16, 0, 11.5, 5)
    shaft = sd_round_rect(x, y, 12, 0, 18, 4.5, 1.5)
    teeth = min(sd_round_rect(x, y, 26, 8, 4, 9, 1.5), sd_round_rect(x, y, 14, 6.5, 4, 7, 1.5))
    return min(bow, shaft, teeth)


def sd_lock(x, y):
    body = sd_round_rect(x, y, 0, 11, 22, 17, 4)
    hole = min(math.hypot(x, y - 8) - 5, sd_round_rect(x, y, 0, 14, 2.4, 7, 1))
    if y < -10:
        shackle = sd_ring(x, y, 0, -10, 13, 4)
    else:
        shackle = min(sd_round_rect(x, y, -13, -5, 4, 8, 0.5), sd_round_rect(x, y, 13, -5, 4, 8, 0.5))
    return max(min(body, shackle), -hole)


def sd_person(x, y):
    head = math.hypot(x, y + 14) - 12.5
    body = max(sd_round_rect(x, y, 0, 23, 26, 20, 18), y - 30)
    return min(head, body)


def sd_globe(x, y):
    r, half = 27.0, 2.6
    inside = math.hypot(x, y) - r
    rim = abs(inside) - half
    meridian = abs(math.hypot(x / 12.0, y / r) - 1) * 12.0 - half
    lines = min(abs(x) - half, abs(y) - half, meridian, abs(abs(y) - 14.5) - half)
    return min(rim, max(lines, inside))


GLYPHS = {'plus': sd_plus, 'key': sd_key, 'person': sd_person, 'globe': sd_globe, 'lock': sd_lock, 'cross': sd_cross}


def picture(glyph):
    n = int(round(2 * HALF * RES))
    px = 1.0 / RES
    at = [(-HALF + (i + 0.5) * px) for i in range(n)]
    sh = [cover(sd_round_rect(x, y, SHADOW_AT, SHADOW_AT, TILE, TILE, RADIUS), px) for y in at for x in at]
    sh = blur(sh, n, n, RES)
    out = bytearray()
    for j, y in enumerate(at):
        for i, x in enumerate(at):
            d = sd_round_rect(x, y, 0, 0, TILE, TILE, RADIUS)
            a = cover(d, px)
            t = min(max((y + TILE) / (2 * TILE), 0.0), 1.0)
            edge = 0.46 - 0.10 * x / TILE
            base = 62 - 28 * t if t < edge else 22 - 12 * t
            g = cover(glyph(x, y), px)
            white = GLYPH_WHITE[0] + (GLYPH_WHITE[1] - GLYPH_WHITE[0]) * t
            col = base * (1 - g) + white * g
            b = cover(d + BORDER, px)
            col = col * b + 250 * (1 - b)
            alpha = a + (1 - a) * sh[j * n + i] * 0.75
            v = int(round(col * a / alpha)) if alpha > 0 else 0
            out += bytes((v, v, v, int(round(alpha * 255))))
    return n, n, bytes(out)


def icon_sprite(first_id, names):
    defs, frames = [], b''
    for k, name in enumerate(names):
        w, h, rgba = picture(GLYPHS[name])
        bid, sid = first_id + 2 * k, first_id + 2 * k + 1
        half = int(HALF * PX)
        defs += [lossless2(bid, w, h, rgba), bitmap_shape(sid, bid, -half, -half, half, half, PX // RES)]
        frames += tag(43, b'Mode%d\0' % k) + tag(12, b'\x07\x00')
        place = {'flags': 0x06, 'depth': 1, 'char': sid, 'matrix': (ONE, ONE, 0, 0, 0, 0)}
        if k:
            place['flags'] |= 1
        frames += build_place2(place) + tag(1, b'')
    sprite = first_id + 2 * len(names)
    defs.append(tag(39, struct.pack('<HH', sprite, len(names)) + frames + tag(0, b'')))
    return defs, sprite


if __name__ == '__main__':
    for glyph_name, fn in GLYPHS.items():
        png('%s_%s.png' % (sys.argv[1], glyph_name), *picture(fn))
