"""Foliage placement files (romfs Foliage/Placement/Scene/<folder>/*.flnt.zs) and their shape files (docs/graphics/foliage.md).

    work/venv/bin/python -I tools/dump/flnt.py <file.flnt[.zs]> [--records N]
    work/venv/bin/python -I tools/dump/flnt.py --check <romfs>        (every placement file: the grid invariants)

The game uploads every .flnt file to GPU memory as is and the FoliageShader compute programs parse it there (a 64-byte
header buffer holds the file's GPU address); the zoo does the same. This reader is for looking inside and for checks.

Grid kinds (<banc>.<scene>.{Moss,Turf,Stone,Undergrowth4,Undergrowth8}.flnt), checked on all files by --check:
  +0x00 u32 4 (version), +0x04 u32 n (cells), +0x08 f32[6] kind parameters (the shaders read copies of them from
  UboCtx cFoliageGlobalParam: Turf (0.01, 0.4, 0.2, 0.99997, 0, 0.29785) in Kokiri = UboCtx +0x130..+0x14f),
  +0x20 u8[4] key per cell (x, y, z, w): the cell's corner is (key - 127) * cell size (UboCtx +0x98, 4.0 m in the
  captures; the -127 is read in foliage_mesh_turf for one axis, the others are I), w is a per-cell value (0 except
  in Undergrowth),
  +0x20+4n u32 first record per cell (ascending), +0x20+8n u32 total records, then total x 12-byte records (word 0's
  bytes: position in the cell in 1/256 of a cell; the rest unorm8 values the shaders scale by the kind parameters).
Unit kinds (<banc>.{LowTree,Ornament}.flnt): +0x00 u32 kind count k, +0x04 u32 instances, +0x08 u32 2, +0x0c u32 0,
  +0x10 u32, +0x14 u32 (section sizes ?), +0x20 k x 0x100: u8 length + "Work/Foliage/ResShootBranch|ResShootLeaf/...gyml";
  the instance records after that are not decoded (variable size).
Shape files (Foliage/NodeTreeShootLeaf|NodeTreeShootBranch/<name>.foliage.flnt, ImpostorInfo/*.flnt) are copied byte
for byte into the SsboNodeTree pool (C: Land_Kokiri_Plant_B_01 at pool +0x29a40 in sample_kokiri_day).
"""
import os
import struct
import sys

_HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:] = [p for p in sys.path if os.path.abspath(p or '.') != _HERE] + [_HERE]

GRID_KINDS = ('Moss', 'Turf', 'Stone', 'Undergrowth4', 'Undergrowth8')
UNIT_KINDS = ('LowTree', 'Ornament')
RECORD = 12


def read(path):
    b = open(path, 'rb').read()
    if path.endswith('.zs'):
        import zs
        b = zs.decompress(b)
    return b


def kind_of(path):
    parts = os.path.basename(path).split('.')
    for p in parts:
        if p in GRID_KINDS or p in UNIT_KINDS:
            return p
    return None


def grid(b):
    """A grid kind file: dict(version, params, cells=[(x, y, z, w, first, count)], total, records offset)"""
    ver, n = struct.unpack_from('<II', b, 0)
    params = struct.unpack_from('<6f', b, 8)
    keys = [struct.unpack_from('<4B', b, 0x20 + 4 * i) for i in range(n)]
    first = struct.unpack_from('<%dI' % n, b, 0x20 + 4 * n)
    total, = struct.unpack_from('<I', b, 0x20 + 8 * n)
    rec = 0x24 + 8 * n
    cells = [k + (first[i], (first[i + 1] if i + 1 < n else total) - first[i]) for i, k in enumerate(keys)]
    return {'version': ver, 'params': params, 'cells': cells, 'total': total, 'records': rec}


def grid_errors(b):
    g = grid(b)
    err = []
    if g['version'] != 4: err.append('version %d' % g['version'])
    if g['records'] + RECORD * g['total'] != len(b): err.append('size %d != %d' % (len(b), g['records'] + RECORD * g['total']))
    if any(c[5] < 0 for c in g['cells']): err.append('first not ascending')
    if g['cells'] and g['cells'][0][4] != 0: err.append('first cell starts at %d' % g['cells'][0][4])
    return err


def unit(b):
    k, n, a, z, s0, s1 = struct.unpack_from('<6I', b, 0)
    kinds = []
    for i in range(k):
        o = 0x20 + 0x100 * i
        kinds.append(b[o + 1:o + 1 + b[o]].decode())
    return {'kinds': kinds, 'instances': n, 'words': (a, z, s0, s1), 'records': 0x20 + 0x100 * k}


def main():
    a = sys.argv[1:]
    if a and a[0] == '--check':
        root = os.path.join(a[1], 'Foliage/Placement/Scene')
        files = bad = 0
        for d, _, fs in os.walk(root):
            for f in sorted(fs):
                p = os.path.join(d, f)
                kd = kind_of(p)
                if kd not in GRID_KINDS: continue
                files += 1
                e = grid_errors(read(p))
                if e: bad += 1; print('BAD', p, e)
        print('grid files %d, bad %d' % (files, bad))
        return
    p = a[0]
    nrec = int(a[a.index('--records') + 1]) if '--records' in a else 4
    b = read(p)
    kd = kind_of(p)
    if kd in GRID_KINDS:
        g = grid(b)
        print('%s: grid kind %s, %d cells, %d records, params %s, errors %s' % (
            os.path.basename(p), kd, len(g['cells']), g['total'], ['%.6g' % x for x in g['params']], grid_errors(b)))
        ax = list(zip(*[c[:4] for c in g['cells']]))
        print(' key ranges x %d..%d y %d..%d z %d..%d, w values %s' % (min(ax[0]), max(ax[0]), min(ax[1]), max(ax[1]),
                                                                       min(ax[2]), max(ax[2]), sorted(set(ax[3]))[:16]))
        for c in g['cells'][:nrec]:
            o = g['records'] + RECORD * c[4]
            print(' cell', c[:4], 'records', c[5], 'first', b[o:o + RECORD].hex())
    elif kd in UNIT_KINDS:
        u = unit(b)
        print('%s: unit kind %s, %d instances, words %s, records from %#x' % (os.path.basename(p), kd, u['instances'], u['words'], u['records']))
        for i, k in enumerate(u['kinds']): print(' kind %2d %s' % (i, k))
    else:
        print('%s: %d bytes (shape file: uploaded as is)' % (os.path.basename(p), len(b)))


if __name__ == '__main__':
    main()
