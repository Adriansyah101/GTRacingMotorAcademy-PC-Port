import hashlib
import os
import sys
import zipfile

ROOT_FOLDER = 'add-on'
SHIPPED = ('track',)
IGNORED = ('.part', '.bak', '.txt')


def sha256(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for b in iter(lambda: f.read(1 << 20), b''):
            h.update(b)
    return h.hexdigest()


def collect(folder):
    found = []
    for sub in SHIPPED:
        found += walk(folder, os.path.join(folder, sub))
    return sorted(found)


def walk(folder, top):
    found = []
    for d, dirs, names in os.walk(top):
        dirs.sort()
        for n in sorted(names):
            path = os.path.join(d, n)
            rel = os.path.relpath(path, folder).replace(os.sep, '/')
            if d == folder or n.startswith('.') or n.lower().endswith(IGNORED):
                continue
            if not rel.isascii() or any(c in rel for c in '|:*?"<>' + chr(92)):
                raise SystemExit('%s: use plain letters, digits, spaces, dots, dashes in file names' % rel)
            if not os.path.getsize(path):
                raise SystemExit('%s: an empty file' % rel)
            found.append((ROOT_FOLDER + '/' + rel, path))
    return found


def header(rows):
    key = hashlib.sha256('\n'.join('%s|%d|%s' % r for r in rows).encode('ascii')).hexdigest()
    out = ['#ifndef GT_ADDON_MANIFEST_GEN_H', '#define GT_ADDON_MANIFEST_GEN_H', '', '#define ADDON_FILES %d' % len(rows)]
    if rows:
        out += ['#define ADDON_ID "%s"' % key, '#define ADDON_ROWS(X) ' + chr(92)]
        out += ['    X("%s", %dull, "%s")%s' % (r + ('' if r == rows[-1] else ' ' + chr(92),)) for r in rows]
    return '\n'.join(out + ['', '#endif', ''])


def main():
    args, pack = sys.argv[1:], None
    if args[:1] == ['--zip'] and len(args) > 1:
        pack, args = args[1], args[2:]
    if len(args) != 2:
        raise SystemExit('usage: make_manifest.py [--zip PACK.zip] ADD_ON_FOLDER HEADER')
    folder, out = args
    files = collect(folder) if os.path.isdir(folder) else []
    text = header([(rel, os.path.getsize(path), sha256(path)) for rel, path in files])
    if not os.path.exists(out) or open(out, encoding='ascii').read() != text:
        with open(out, 'w', encoding='ascii', newline='\n') as f:
            f.write(text)
    print('add-on table: %d files, %d bytes' % (len(files), sum(os.path.getsize(p) for _, p in files)))
    if pack and files:
        with zipfile.ZipFile(pack, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
            for rel, path in files:
                z.write(path, rel)
        print('%s: %d bytes' % (os.path.basename(pack), os.path.getsize(pack)))


if __name__ == '__main__':
    main()
