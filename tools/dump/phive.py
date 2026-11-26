"""Phive static collision (Phive/StaticCompoundBody/<map>/<map>_X<i>_Z<j>.Nin_Ounce_NVN2.bphsc.zs): the Havok tagfiles
inside a tile, its mesh shapes as world-space triangles, and a vertical ray against them (docs/graphics/vfx-sim.md "EmissionSettings").

  work/venv/bin/python tools/dump/phive.py info <tile.bphsc[.zs]>        tagfiles, root types, compound instances
  work/venv/bin/python tools/dump/phive.py ray <romfs> <map> <prefix> X Y Z
        e.g. ray work/dump/romfs HyruleField HyruleField_Child 12.3 152 -40
        every mesh hit of the ray (X, Y+1, Z) -> (X, Y-600, Z) in the tile holding (X, Z), top first, with its layer
  work/venv/bin/python tools/dump/phive.py ray --mask 0x364 <romfs> <map> <prefix> X Y Z   only layers in the mask

What is read (C: checked against captured Env_Fog particle heights, Deep RE 10):
- A tile file is a "Phive" container (magic, version 2): a header of section offsets at +0x10 and section sizes at
  +0x280, and one or more Havok tagfiles (TAG0 / SDKV 20250200 / DATA / TYPE / INDX). The tagfiles are found by their
  TAG0 + SDKV chunks.
- Tile placement: the tile (i, j) lies at x = -2000 + 250 i, z = -2000 + 250 j for HyruleField (16 x 16 tiles); the
  shapes are in tile-local coordinates (the stand-alone shapes' 0x2c-byte records hold the tile translation, e.g.
  500 / 0 for Adult X10_Z8; `wrapped_records`).
- hknpMeshShape: geometry sections (64 bytes: rel-array views for the section BVH, primitives, vertex buffer, interior
  bits; sectionOffset u32[3]); vertices are u16[3], position = (sectionOffset + v) * bitScale16Inv (mesh +0x50; sectionOffset is s32, negative in
  compound children);
  primitives are u8[4] (a, b, c, d): triangle (a, b, c) and, when d != c, (a, c, d).
- hknpCompoundShape: instances (64 bytes: quaternion, translation, leafIdAndFlags, scale, shapeTag, shape rel-ptr).
- Outer sections (Deep RE 11; C for the bytes): the header's u32 at +0x10 + 4k is the END of section k (section 0
  starts at 0x510), u32 at +0x28c + 4k its size (16-padded). Section 4 is an array of 20-byte records {u32 index,
  u8 type, u8 layer, u8, u8, u16, u16, u32, u32}; a compound instance's shapeTag (+0x2c) is the index of its record
  (record[tag].index == tag in all 174 HyruleField compounds) and every instance of one compound has the same
  (type, layer): type 0 layers 6 / 7 / 8 / 2, type 1 layers 13 / 14 / 23. I: (type 0, layer) is the body's
  collision layer (the coincident 7 / 8 compound pair mirrors the stand-alone terrain words 7 / 8) and type 1 a
  sensor-layer body (23 is past the 22-entry layer enum), which no ground query hits. The game's reader is not
  traced.
  ray --mask M (e.g. 0x364): keep only hits whose layer is type 0 with bit set in M (stand-alone meshes: the record
  word as the layer).
"""
import os, re, struct, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)


def _vint(d, o):
    b0 = d[o]
    if b0 & 0x80 == 0: return b0, o + 1
    if b0 & 0xC0 == 0x80: return ((b0 & 0x3f) << 8) | d[o + 1], o + 2
    if b0 & 0xE0 == 0xC0: return ((b0 & 0x1f) << 16) | (d[o + 1] << 8) | d[o + 2], o + 3
    if b0 & 0xF8 == 0xE0: return ((b0 & 0x07) << 24) | int.from_bytes(d[o + 1:o + 4], 'big'), o + 4
    if b0 & 0xF8 == 0xE8: return ((b0 & 0x07) << 32) | int.from_bytes(d[o + 1:o + 5], 'big'), o + 5
    raise ValueError('vint 0x%x at 0x%x' % (b0, o))


def _chunks(d, o, end):
    out = {}
    while o < end:
        n = struct.unpack_from('>I', d, o)[0] & 0x3fffffff
        out[d[o + 4:o + 8].decode('latin1')] = (o + 8, o + n)
        o += n
    return out


class Tagfile:
    """One Havok tagfile: type names (TNA1 / TST1) and the item table (INDX/ITEM: type, flags, DATA offset, count)."""

    def __init__(self, d, o):
        self.d = d
        top = _chunks(d, o, o + (struct.unpack_from('>I', d, o)[0] & 0x3fffffff))
        sec = _chunks(d, *top['TAG0'])
        ty = _chunks(d, *sec['TYPE'])
        self.data = sec['DATA'][0]
        tst = [x.decode('latin1') for x in d[ty['TST1'][0]:ty['TST1'][1]].split(b'\0')]
        p, _ = ty['TNA1']
        n, p = _vint(d, p)
        self.names = [None] * n
        for i in range(1, n):
            nm, p = _vint(d, p)
            nt, p = _vint(d, p)
            for _ in range(nt):
                _, p = _vint(d, p)
                _, p = _vint(d, p)
            self.names[i] = tst[nm]
        p, e = _chunks(d, *sec['INDX'])['ITEM']
        self.items = []
        while p < e:
            a, b, c = struct.unpack_from('<III', d, p)
            p += 12
            self.items.append((a & 0xffffff, a >> 24, b, c))

    def root(self):
        t, _, off, _ = self.items[1]
        return self.names[t], self.data + off


def tagfiles(d):
    return [m.start() - 4 for m in re.finditer(b'TAG0', d) if d[m.start() + 8:m.start() + 12] == b'SDKV']


def mesh_triangles(d, m):
    """hknpMeshShape at file offset m -> [(section, primitive, (v0, v1, v2))] in shape space."""
    inv = struct.unpack_from('<3f', d, m + 0x50)
    gso, gsn = struct.unpack_from('<2i', d, m + 0x88)
    out = []
    for s in range(gsn):
        g = m + 0x88 + gso + 64 * s
        po, pn = struct.unpack_from('<2i', d, g + 8)
        vo, vn = struct.unpack_from('<2i', d, g + 16)
        off = struct.unpack_from('<3i', d, g + 0x20)   # signed (negative in compound children)
        vb, pb = g + 16 + vo, g + 8 + po
        V = []
        for i in range(vn // 6):
            q = struct.unpack_from('<3H', d, vb + 6 * i)
            V.append(tuple((off[k] + q[k]) * inv[k] for k in range(3)))
        for p in range(pn):
            a, b, c, e = d[pb + 4 * p:pb + 4 * p + 4]
            out.append((s, p, (V[a], V[b], V[c])))
            if e != c: out.append((s, p, (V[a], V[c], V[e])))
    return out


def _qrot(q, v):
    x, y, z, w = q
    tx, ty, tz = 2 * (y * v[2] - z * v[1]), 2 * (z * v[0] - x * v[2]), 2 * (x * v[1] - y * v[0])
    return (v[0] + w * tx + (y * tz - z * ty), v[1] + w * ty + (z * tx - x * tz), v[2] + w * tz + (x * ty - y * tx))


def wrapped_records(d):
    """The stand-alone shapes ("Phive" v1 wrappers, 0x30-byte header before their tagfile) and their placement records:
    {tagfile offset: (translation, word +0x24)}. The n records (0x2c bytes: scale f32[3], 0, ..., translation f32[3] at
    +0x18, word at +0x24) end 16-aligned right before the first wrapper. The word is 8 / 7 for the two terrain copies
    (I: the body's layer, GroundHighResRough / GroundHighResSmooth)."""
    w = [m.start() for m in re.finditer(b'Phive\0\x01\0', d)]
    if not w: return {}
    r0 = w[0] - (len(w) * 0x2c + 15) // 16 * 16
    return {o + 0x30: (struct.unpack_from('<3f', d, r0 + 0x2c * k + 0x18), struct.unpack_from('<I', d, r0 + 0x2c * k + 0x24)[0])
            for k, o in enumerate(w)}


def shape_tag_layers(d):
    """Section 4's records: [(type, layer)] indexed by compound-instance shapeTag (see the module doc; I for meaning)."""
    ends = struct.unpack_from('<4I', d, 0x10)
    start, size = ends[3], struct.unpack_from('<I', d, 0x28c + 16)[0]
    out = []
    for i in range(size // 20):
        idx, ty, layer = struct.unpack_from('<IBB', d, start + 20 * i)
        if idx != i: break
        out.append((ty, layer))
    return out


def tile_meshes(d, origin=(0.0, 0.0, 0.0)):
    """Every mesh in a tile in world space: [(name, triangles, (type, layer))], name = 'tagfile offset' (+ ' word N' for
    a wrapped stand-alone mesh) or 'offset/instance shapeTag'; layer None when unknown."""
    res = []
    rec = wrapped_records(d)
    tags = shape_tag_layers(d)
    for b in tagfiles(d):
        try:
            tf = Tagfile(d, b)
            kind, r = tf.root()
        except (ValueError, KeyError, IndexError):
            continue
        if kind == 'hknpMeshShape':
            name = '0x%x' % b + (' word %d' % rec[b][1] if b in rec else '')
            res.append((name, [tuple((v[0] + origin[0], v[1] + origin[1], v[2] + origin[2]) for v in t[2])
                               for t in mesh_triangles(d, r)], (0, rec[b][1]) if b in rec else None))
        elif kind == 'hknpCompoundShape':
            eo = struct.unpack_from('<q', d, r + 0x38)[0]
            en = struct.unpack_from('<i', d, r + 0x40)[0]
            for k in range(en):
                ins = r + 0x38 + eo + 64 * k
                so = struct.unpack_from('<q', d, ins + 0x30)[0]
                if so == 0 or d[ins + 0x30 + so + 0x18] != 7: continue  # hknpShapeType 7: mesh
                q = struct.unpack_from('<4f', d, ins)
                t = struct.unpack_from('<3f', d, ins + 0x10)
                s = struct.unpack_from('<3f', d, ins + 0x20)
                tag = struct.unpack_from('<H', d, ins + 0x2c)[0]
                tris = []
                for tri in mesh_triangles(d, ins + 0x30 + so):
                    tris.append(tuple(tuple(a + b + o for a, b, o in zip(_qrot(q, (v[0] * s[0], v[1] * s[1], v[2] * s[2])), t, origin))
                                      for v in tri[2]))
                res.append(('0x%x/0x%x' % (b, tag), tris, tags[tag] if tag < len(tags) else None))
    return res


def vertical_hits(tris, x, z):
    """[(y, |normal y|)] of the triangles under (x, z)."""
    out = []
    for (ax, ay, az), (bx, by, bz), (cx, cy, cz) in tris:
        det = (bz - cz) * (ax - cx) + (cx - bx) * (az - cz)
        if det == 0: continue
        l1 = ((bz - cz) * (x - cx) + (cx - bx) * (z - cz)) / det
        l2 = ((cz - az) * (x - cx) + (ax - cx) * (z - cz)) / det
        if l1 < 0 or l2 < 0 or l1 + l2 > 1: continue
        ny = (bz - az) * (cx - ax) - (bx - ax) * (cz - az)
        nx = (by - ay) * (cz - az) - (bz - az) * (cy - ay)
        nz = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax)
        L = (nx * nx + ny * ny + nz * nz) ** 0.5
        out.append((l1 * ay + l2 * by + (1 - l1 - l2) * cy, abs(ny) / L if L else 0.0))
    return out


def read(path):
    d = open(path, 'rb').read()
    if path.endswith('.zs'):
        import zs
        d = zs.decompress(d)
    return d


def main(a):
    if a[:1] == ['info']:
        d = read(a[1])
        print('sections', [hex(x) for x in struct.unpack_from('<12I', d, 0x10)])
        for b in tagfiles(d):
            try:
                kind, r = Tagfile(d, b).root()
            except (ValueError, KeyError, IndexError) as e:
                print('0x%x' % b, 'unread:', e)
                continue
            print('0x%x' % b, kind, 'shape type', d[r + 0x18])
            if kind == 'hknpCompoundShape':
                n = struct.unpack_from('<i', d, r + 0x40)[0]
                print('   instances', n)
    elif a[:1] == ['ray']:
        a = a[1:]
        mask = None
        if a[:1] == ['--mask']:
            mask, a = int(a[1], 0), a[2:]
        romfs, mp, prefix = a[0:3]
        x, y, z = map(float, a[3:6])
        i, j = int((x + 2000) // 250), int((z + 2000) // 250)
        path = os.path.join(romfs, 'Phive/StaticCompoundBody', mp, '%s_X%d_Z%d.Nin_Ounce_NVN2.bphsc.zs' % (prefix, i, j))
        d = read(path)
        hits = []
        for name, tris, lay in tile_meshes(d, (-2000.0 + 250 * i, 0.0, -2000.0 + 250 * j)):
            if mask is not None and not (lay and lay[0] == 0 and mask >> lay[1] & 1): continue
            hits += [(h, n, name, lay) for h, n in vertical_hits(tris, x, z) if y - 600 <= h <= y + 1]
        print(os.path.basename(path))
        for h, n, name, lay in sorted(hits, reverse=True):
            print('  y %.5f  normal y %.4f  %s  layer %s' % (h, n, name, '?' if lay is None else '%d:%d' % lay))
    else:
        print(__doc__)


if __name__ == '__main__':
    main(sys.argv[1:])
