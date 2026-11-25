"""Terrain files (the layouts: zoo/render/terrain.cpp parse_tscb / the TARB loader): TerrainArc/*.tscb scenes and their TARB tiles.

python3 -I tools/dump/tera.py tscb <file.tscb> [n_areas]      # header, image kinds, first materials, areas
python3 -I tools/dump/tera.py tile <tile file> [out.npy]       # TARB header, parts, the GPU part made linear (numpy array)
"""
import struct, sys, os
import numpy as np
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '.'))
import zs

KINDS = {0: 'height', 0x100: 'normal', 0x2000: 'material', 0x5100: 'bake_ao', 0x5200: 'bake_gi', 0x5300: 'custom'}

class Tscb:
    """Offsets are self-relative u32 (target = field address + value)."""
    def __init__(s, b):
        assert b[:4] == b'TSCB'
        s.b = b
        s.version, s.w8 = s.u(4), s.u(8)
        s.world_scale, s.max_height = s.f(0x10), s.f(0x14)       # 500, 800
        s.nimg, s.nmat, s.narea = s.u(0x30), s.u(0x34), s.u(0x38)
        s.root_size = s.f(0x58)                                    # the root area's size in scale units (world = x 500)
        s.images = [s.image(s.rel(0x7c + 4 * i)) for i in range(s.nimg)]
        mb = 0x74 + s.u(0x74); s.materials = [s.material(s.rel(mb + 4 * i)) for i in range(s.nmat)]
        ab = 0x78 + s.u(0x78); s.areas = [s.area(s.rel(ab + 4 * i)) for i in range(s.narea)]
    def u(s, o): return struct.unpack_from('<I', s.b, o)[0]
    def f(s, o): return struct.unpack_from('<f', s.b, o)[0]
    def rel(s, o): return o + s.u(o)
    def str(s, o): return s.b[o:s.b.index(b'\0', o)].decode()
    def image(s, p):   # 0x80-byte "ShareImageInfo"
        u = s.u
        return dict(kind=KINDS.get(u(p), hex(u(p))), size=u(p + 0x10), border=u(p + 0x14), layers=u(p + 0x18), mips=u(p + 0x1c),
                    fmt=u(p + 0x20), name=s.str(s.rel(p + 0x60)), ext=s.str(s.rel(p + 0x64)))
    def material(s, p):   # 0x40-byte "ShareMaterialInfo"
        f = s.f
        return dict(index=s.u(p), u_scale=f(p + 0x10), v_scale=f(p + 0x14), f20=f(p + 0x20), f24=f(p + 0x24),
                    color=(f(p + 0x30), f(p + 0x34), f(p + 0x38)))
    def area(s, p):
        u, f = s.u, s.f
        a = dict(x=f(p), z=f(p + 4), size=f(p + 8), name=s.str(s.rel(p + 0x60)), w40=u(p + 0x40), w64=u(p + 0x64))
        a['files'] = []
        for i in range(u(p + 0x20)):
            q = s.rel(p + 0x68 + 4 * i)
            a['files'].append(dict(kind=KINDS.get(u(q), hex(u(q))), lo=f(q + 0x20), hi=f(q + 0x24)))
        return a

def tarb(path):
    """TARB: 'TARB', u32 1, u16 1, u16 header size (0x14), u32 unpacked size, u32 packed size, zstd (game dictionaries)."""
    b = open(path, 'rb').read()
    assert b[:4] == b'TARB'
    _, _, hs, usize, csize = struct.unpack_from('<IHHII', b, 4)
    return zs.decompress(b[hs:hs + csize])

def parts(d):
    """Unpacked tile: 0x1c-byte header, then two self-relative {u32 offset, u32 size} parts at 0x1c (CPU copy) and 0x2c (GPU)."""
    w = struct.unpack_from('<16I', d, 0)
    e0 = d[0x1c + w[7]:0x1c + w[7] + w[8]]
    e1 = d[0x2c + w[11]:0x2c + w[11] + w[12]]
    return d[:0x1c], e0, e1

def gob(x, y):   # byte offset of (x bytes, y rows) in a 64x8 GOB, as the tiles are stored (byte-exact against the texdumps)
    return ((x % 64) // 32) * 256 + ((y % 8) // 4) * 128 + ((x % 32) // 16) * 64 + ((y % 4) // 2) * 32 + (y % 2) * 16 + (x % 16)

def deswizzle(data, wb, rows, bh):
    gw = -(-wb // 64)
    X, Y = np.meshgrid(np.arange(0, wb, 16), np.arange(rows))
    off = ((Y // (8 * bh)) * gw + X // 64) * (512 * bh) + ((Y % (8 * bh)) // 8) * 512 + gob(X, Y)
    src = np.frombuffer(data, np.uint8)
    return src[(off[..., None] + np.arange(16)).ravel()].reshape(rows, -1)[:, :wb].tobytes()

# kind -> (bytes per block, block size, GOB block height, numpy dtype, channels) for the GPU part, level 0, 260x260
GPU = {'hght': (4, 1, 16, '<f4', 1),          # R32F, height / max_height (0..1)
       'mate': (4, 1, 16, 'u1', 4),           # RGBA8 x 2 layers: layer 0 = 4 material indices (127 none), layer 1 = their weights
       'custom.extm': (4, 1, 16, 'u1', 4),    # RGBA8
       'bake_ao.extm': (16, 4, 8, 'u1', 16),  # BC5 (RGTC2), 65x65 blocks
       'bake_gi.extm': (16, 4, 8, 'u1', 16)}  # BC6H (BPTC float) x 6 layers

def gpu_layers(path, W=260, H=260):
    ext = os.path.basename(path).split('.', 1)[1].replace('adult.', '').replace('child.', '')
    bpb, blk, bh, dt, ch = GPU[ext]
    _, _, e1 = parts(tarb(path))
    wb, rows = -(-W // blk) * bpb, -(-H // blk)
    lay = -(-wb // 64) * 512 * bh * -(-rows // (8 * bh))
    n = len(e1) // lay
    out = [np.frombuffer(deswizzle(e1[i * lay:(i + 1) * lay], wb, rows, bh), dt) for i in range(n)]
    return [o.reshape(rows, -(-W // blk), -1) if blk == 1 else o.reshape(rows, -1) for o in out]

if __name__ == '__main__':
    if sys.argv[1] == 'tscb':
        t = Tscb(open(sys.argv[2], 'rb').read())
        print('version %#x world_scale %g max_height %g root_size %g images %d materials %d areas %d' %
              (t.version, t.world_scale, t.max_height, t.root_size, t.nimg, t.nmat, t.narea))
        for i in t.images: print(' image', i)
        for m in t.materials[:4]: print(' material', m)
        for a in t.areas[:int(sys.argv[3]) if len(sys.argv) > 3 else 8]:
            print(' area %s centre (%g, %g) m, size %g m:' % (a['name'], a['x'] * t.world_scale, a['z'] * t.world_scale, a['size'] * t.world_scale),
                  ', '.join('%s %.4g..%.4g' % (f['kind'], f['lo'], f['hi']) for f in a['files']))
    else:
        h, e0, e1 = parts(tarb(sys.argv[2]))
        print('header', h.hex(), 'cpu part', len(e0), 'gpu part', len(e1))
        L = gpu_layers(sys.argv[2])
        print('layers', len(L), 'shape', L[0].shape, L[0].dtype)
        if len(sys.argv) > 3: np.save(sys.argv[3], np.stack(L))
