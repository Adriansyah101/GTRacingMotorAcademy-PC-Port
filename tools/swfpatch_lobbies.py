import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from swfpatch_controls import Swf, tag  # noqa: E402
from swfpatch_exit import build_place2, parse_place2, sprite_tags  # noqa: E402
from swfpatch_lobby_icons import icon_sprite  # noqa: E402

PX = 20
ONE = 65536
STOP = tag(12, b'\x07\x00')
BAR = (('btnLobbyCreate', 682, ('plus', 'globe')), ('btnLobbyCode', 482, ('key', 'lock')),
       ('btnLobbyName', 282, ('person', 'cross')))
ART_DEPTH = 1
HIT_DEPTH = 6
COLUMN_X = 758
TITLE_SCALE = 0.85
ARROW_SCALE = 0.33
ROWS = (('Slots', 0), ('AI', 116))


def sid_of(body):
    return struct.unpack_from('<H', body)[0]


def placements(body):
    out = []
    for c, b, _ in sprite_tags(body):
        if c == 26:
            p = parse_place2(b)
            if p['flags'] & 2:
                out.append(p)
    return out


def named(body, name):
    for p in placements(body):
        if p.get('name') == name.encode():
            return p
    raise SystemExit('no %s placement' % name)


def free_depths(body, n):
    used = {parse_place2(b)['depth'] for c, b, _ in sprite_tags(body) if c == 26}
    out, d = [], max(used) + 1
    while len(out) < n:
        if d not in used:
            out.append(d)
        d += 1
    return out


def add_places(body, places):
    head = body[:4]
    out, done = [], False
    for c, b, raw in sprite_tags(body):
        if c == 1 and not done:
            out += places
            done = True
        out.append(raw)
    return head + b''.join(out)


def quiet_copy(body, new_id, icon_id):
    out, cut, art = [], 0, 0
    for c, b, raw in sprite_tags(body):
        if c == 12 and (b'_root' in b or b'_parent' in b or b'ConnectionPopup' in b):
            out.append(STOP)
            cut += 1
            continue
        if c == 26:
            p = parse_place2(b)
            if p['depth'] == ART_DEPTH and p['flags'] & 2:
                p['char'] = icon_id
                p['flags'] |= 0x20
                p['name'] = b'Icon'
                out.append(build_place2(p))
                art += 1
                continue
            if p['depth'] == HIT_DEPTH and not p['flags'] & 2 and p['flags'] & 4:
                continue
        out.append(raw)
    return tag(39, struct.pack('<HH', new_id, struct.unpack_from('<HH', body)[1]) + b''.join(out)), cut, art


def field_center(s, p):
    box = s.texts.get(p['char'])
    m = p['matrix']
    if not box:
        return m[4] / PX
    return (m[4] + (box[0] + box[1]) / 2 * m[0] / ONE) / PX


def main():
    src, dst = sys.argv[1], sys.argv[2]
    s = Swf(open(src, 'rb').read())
    join, _ = s.child(None, 'JoinMenu')
    host, _ = s.child(None, 'HostMenu')
    jbody = s.sprites[join]
    if any(p.get('name') == BAR[0][0].encode() for p in placements(jbody)):
        print('%s: lobbies bar already there' % os.path.basename(dst))
        return
    btn = named(jbody, 'btnJoin')
    ids = set(s.sprites) | set(s.texts) | set(s.shapes)
    for c, b, _ in s.top:
        if c in (2, 6, 10, 11, 14, 20, 21, 22, 32, 33, 34, 35, 36, 37, 39, 46, 48, 60, 75, 83, 84, 90) and len(b) >= 2:
            ids.add(sid_of(b))
    next_id = max(ids) + 1
    bar_defs, bar_ids = [], []
    for _, _, glyphs in BAR:
        icon_defs, icon_id = icon_sprite(next_id, glyphs)
        bar_def, cut, art = quiet_copy(s.sprites[btn['char']], icon_id + 1, icon_id)
        if cut < 4 or art != 1:
            raise SystemExit('btnJoin (sprite %d): %d menu actions (4 or more expected), %d pictures (1 expected)'
                             % (btn['char'], cut, art))
        bar_defs += icon_defs + [bar_def]
        bar_ids.append(icon_id + 1)
        next_id = icon_id + 2
    m = btn['matrix']
    depths = free_depths(jbody, len(BAR))
    bar = [build_place2({'flags': 0x26, 'depth': d, 'char': i, 'name': n.encode(),
                         'matrix': (m[0], m[1], m[2], m[3], x * PX, m[5])}) for (n, x, _), d, i in zip(BAR, depths, bar_ids)]
    new_join = add_places(jbody, bar)

    file1 = named(s.sprites[host], 'File1')['char']
    fbody = s.sprites[file1]
    title = named(fbody, 'txtLapsTitle')
    value = named(fbody, 'txtLapsNbr')
    arrows = named(fbody, 'LapsNumber')
    tm, vm, am = title['matrix'], value['matrix'], arrows['matrix']
    t_dx = COLUMN_X - field_center(s, title)
    v_dx = COLUMN_X - field_center(s, value)
    a_center = (am[4] + 16.5 * PX * am[0] / ONE) / PX
    a_mid_y = (am[5] + 173 * PX * am[1] / ONE) / PX
    k = ARROW_SCALE / (am[0] / ONE)
    places = []
    depths = free_depths(fbody, 3 * len(ROWS))
    for i, (row, dy) in enumerate(ROWS):
        d0, d1, d2 = depths[3 * i:3 * i + 3]
        tw = field_center(s, title)
        tx = COLUMN_X - (tw - tm[4] / PX) * TITLE_SCALE
        places.append(build_place2({'flags': 0x26, 'depth': d0, 'char': title['char'], 'name': b'txt%sTitle' % row.encode(),
                                    'matrix': (int(tm[0] * TITLE_SCALE), int(tm[1] * TITLE_SCALE), 0, 0,
                                               int(tx * PX), int(tm[5] + dy * PX))}))
        places.append(build_place2({'flags': 0x26, 'depth': d1, 'char': value['char'], 'name': b'txt%sNbr' % row.encode(),
                                    'matrix': (vm[0], vm[1], 0, 0, int(vm[4] + v_dx * PX), int(vm[5] + dy * PX))}))
        ax = COLUMN_X - 16.5 * ARROW_SCALE
        ay = a_mid_y + dy - 173 * ARROW_SCALE
        places.append(build_place2({'flags': 0x26, 'depth': d2, 'char': arrows['char'], 'name': b'%sNumber' % row.encode(),
                                    'matrix': (int(am[0] * k), int(am[1] * k), 0, 0, int(ax * PX), int(ay * PX))}))
    new_file1 = add_places(fbody, places)

    out = []
    for code, body, raw in s.top:
        if code == 39 and sid_of(body) == join:
            out += bar_defs
            out.append(tag(39, new_join))
            continue
        if code == 39 and sid_of(body) == file1:
            out.append(tag(39, new_file1))
            continue
        out.append(raw)
    body = s.d[8:s.start] + b''.join(out)
    open(dst, 'wb').write(b'FWS' + s.d[3:4] + struct.pack('<I', 8 + len(body)) + body)
    print('%s: JoinMenu (sprite %d) bar %s from btnJoin %d as sprites %s (%d actions cut); HostMenu.File1 (sprite %d) '
          'rows %s at x %d (title %+.0f, value %+.0f, arrows %.0f -> %d)'
          % (os.path.basename(dst), join, '/'.join(b[0] for b in BAR), btn['char'], '/'.join(map(str, bar_ids)), cut, file1,
             '/'.join(r for r, _ in ROWS), COLUMN_X, t_dx, v_dx, a_center, COLUMN_X))


if __name__ == '__main__':
    main()
