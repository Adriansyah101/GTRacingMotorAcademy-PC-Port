import hashlib
import os
import struct
import sys
import zlib

MAGIC = b'GTPD'
VERSION = 1
BLOCK = 24
STEP = 8
COMPARE = 1 << 20
BYTES_PER_LINE = 24


def match_length(src, at, dst, i):
    n, limit, step = 0, min(len(src) - at, len(dst) - i), COMPARE
    while n < limit:
        a, b = src[at + n:at + n + step], dst[i + n:i + n + step]
        if a == b:
            n += len(a)
        elif step == 1:
            break
        else:
            step = max(1, step // 16)
    return n


def delta(src, dst):
    index = {}
    for i in range(0, len(src) - BLOCK, STEP):
        index.setdefault(src[i:i + BLOCK], i)
    ops, literals, i, last, shift = [], bytearray(), 0, 0, 0
    while i < len(dst):
        want, at = dst[i:i + BLOCK], i + shift
        if not (0 <= at < len(src) and src[at:at + BLOCK] == want):
            at = index.get(want)
        if at is None or len(want) < BLOCK:
            i += 1
            continue
        back = 0
        while i - back > last and at - back > 0 and dst[i - back - 1] == src[at - back - 1]:
            back += 1
        n = match_length(src, at, dst, i)
        ops.append((i - back - last, at - back, n + back))
        literals += dst[last:i - back]
        i += n
        last, shift = i, at + n - i
    if last < len(dst):
        ops.append((len(dst) - last, 0, 0))
        literals += dst[last:]
    return ops, bytes(literals)


def rebuild(src, ops, literals):
    out, k = bytearray(), 0
    for lit, at, n in ops:
        out += literals[k:k + lit] + src[at:at + n]
        k += lit
    return bytes(out)


def packed(app, patch):
    files = b''
    names = sorted(n for n in os.listdir(patch) if os.path.exists(os.path.join(app, n)))
    for name in names:
        src = open(os.path.join(app, name), 'rb').read()
        dst = open(os.path.join(patch, name), 'rb').read()
        ops, literals = delta(src, dst)
        if rebuild(src, ops, literals) != dst:
            raise SystemExit('%s: the delta does not rebuild the file' % name)
        files += struct.pack('<H', len(name)) + name.encode('ascii')
        files += struct.pack('<I', len(src)) + hashlib.sha256(src).digest()
        files += struct.pack('<I', len(dst)) + hashlib.sha256(dst).digest()
        files += struct.pack('<II', len(ops), len(literals))
        files += b''.join(struct.pack('<III', *op) for op in ops) + literals
        print('%s: %d parts, %d new bytes' % (name, len(ops), len(literals)))
    return MAGIC + struct.pack('<III', VERSION, len(names), len(files)) + zlib.compress(files, 9)


def main():
    if len(sys.argv) != 4:
        raise SystemExit('usage: make_patch_delta.py GAME_FOLDER PATCH_FOLDER OUT.c')
    app, patch, out = sys.argv[1:]
    data = packed(app, patch) if os.path.isdir(patch) else MAGIC + struct.pack('<III', VERSION, 0, 0)
    lines = [','.join(str(b) for b in data[i:i + BYTES_PER_LINE]) for i in range(0, len(data), BYTES_PER_LINE)]
    text = ('#include <stddef.h>\n\nextern const unsigned char gt_patch_delta[];\nextern const size_t gt_patch_delta_n;\n'
            'const unsigned char gt_patch_delta[] = {\n%s\n};\nconst size_t gt_patch_delta_n = sizeof gt_patch_delta;\n'
            % ',\n'.join(lines))
    if not os.path.exists(out) or open(out).read() != text:
        open(out, 'w', newline='\n').write(text)
    print('patch delta: %d bytes' % len(data))


if __name__ == '__main__':
    main()
