# The env cube faces' model cull, model_cube_cull 0x8366c1d0, under unicorn on random guest objects; cull_cube_record_add
# 0x8360aa50 and cull_camera_aabb_test run from the image.
# Logging stubs: the query object's gate and adjust (it moves the sphere or the box copy), the model's shape getter
# (vfunc +0x1f0), the shapes' key vfunc (+0x60, unless the image's default).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/cull_cube_faces/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 box flag, u32 w0, the region's 0x8000 bytes before, after; u32 log length, log entries
# (8 u64: id, args; then 4 u64 out).
import math, random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B, D, REGION = 0x80000000, 0x10000000, 0x8000
STK, STUB = 0x20000000, 0x30000000
END = STUB + 0x800
LO, HI = 0x8366c1d0, 0x8366c590
ADD_LO, ADD_HI = 0x8360aa50, 0x8360ab4c
MODEL, MVT, QVT, PARAMS, MATS, INDICES, ISET = 0x0, 0x300, 0x600, 0x640, 0x680, 0x780, 0x800
SHAPES, SHAPE_PTRS, SVT, KEYSRC, SPHERE, SET = 0x900, 0xd00, 0xd80, 0xe00, 0x1400, 0x1500
BUF, RECS, LISTS, LISTE, COUNTER, CAMS = 0x1800, 0x1840, 0x1b00, 0x1c00, 0x1f00, 0x2000
DEFAULT_KEY = 0x800a8780
S_GATE, S_ADJ, S_SHAPE, S_KEY = range(4)

img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
PAC = {0xd503237f: 0xd503201f, 0xd503233f: 0xd503201f, 0xd50323ff: 0xd503201f, 0xd50323bf: 0xd503201f,
       0xd65f0fff: 0xd65f03c0, 0xd65f0bff: 0xd65f03c0}
for lo, hi in ((LO, HI), (ADD_LO, ADD_HI + 0x40), (0x8356d000, 0x8356e000)):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in PAC: struct.pack_into('<I', img, a - B, PAC[w])
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
for base, size in ((D, REGION), (STK, 0x10000), (STUB, 0x1000)): uc.mem_map(base, size)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
st = {}

def rd(a, fmt): return struct.unpack('<' + fmt, bytes(uc.mem_read(a, struct.calcsize('<' + fmt))))
def xr(i): return uc.reg_read(UC_ARM64_REG_X0 + i)
def f32(x): return struct.unpack('<I', struct.pack('<f', x))[0]

def hook(uc_, addr, size, ud):
    g, p, x0, x1 = st['g'], (addr - STUB) // 0x10, xr(0), xr(1)
    r, out, args = 0, [0] * 4, []
    if p == S_GATE:
        r = g.choice([0, 1, 1, 3, 2])
        args = [x0, r]
    elif p == S_ADJ:
        kind, = rd(x1, 'I'); face, = rd(x1 + 0x20, 'I')
        mdl, u10, u18 = rd(x1 + 8, 'QQQ'); cam, sph, mn, mx = rd(x1 + 0x28, 'QQQQ')
        args = [x0, kind | face << 32, mdl, cam]
        if kind == 2:
            args += list(rd(sph, 'QQ'))
            assert u10 == 0 and u18 == 0 and mn == 0 and mx == 0
            if g.random() < 0.7:
                out = list(rd(sph, 'QQ')) + [1, 0]
                out[0] = f32(g.uniform(-40, 40)) | f32(g.uniform(-40, 40)) << 32
                uc.mem_write(sph, struct.pack('<QQ', *out[:2]))
        else:
            assert sph == 0
            a, b = rd(mn, 'III'), rd(mx, 'III')
            args += [a[0] | a[1] << 32, a[2] | b[0] << 32, b[1] | b[2] << 32]
            if g.random() < 0.7:
                c = [g.uniform(-40, 40) for _ in range(3)]
                lo, hi = [f32(v - 5) for v in c], [f32(v + 5) for v in c]
                uc.mem_write(mn, struct.pack('<III', *lo)); uc.mem_write(mx, struct.pack('<III', *hi))
                out = [lo[0] | lo[1] << 32, lo[2] | hi[0] << 32, hi[1] | hi[2] << 32, 1]
    elif p == S_SHAPE:
        r, = rd(D + SHAPE_PTRS + 8 * (x1 & 7), 'Q')
        args = [x0, x1 & 0xffffffff, r]
    elif p == S_KEY:
        r = g.getrandbits(32)
        args = [x0, x1 & 0xffffffff, r]
    st['log'].append([p] + args + [0] * (7 - len(args)) + out)
    uc.reg_write(UC_ARM64_REG_X0, r)
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
uc.hook_add(UC_HOOK_CODE, hook, begin=STUB, end=STUB + 0x3f)
hits = set()
uc.hook_add(UC_HOOK_CODE, lambda u, a, s, d: hits.add(a), begin=LO, end=HI - 4)
uc.hook_add(UC_HOOK_CODE, lambda u, a, s, d: hits.add(a), begin=ADD_LO, end=ADD_HI - 4)

def case(rng):
    mem = bytearray(REGION)
    def put(off, fmt, *v): struct.pack_into('<' + fmt, mem, off, *v)
    sp = 0.02 if rng.random() < 0.3 else 0
    def fl(off, lo, hi):
        put(off, 'I', rng.choice([0x7fc00000, 0x7f800000, 0xff800000, 0, 0x80000000]) if rng.random() < sp else f32(rng.uniform(lo, hi)))
    put(MODEL, 'Q', D + MVT)
    put(MODEL + 0x12, 'H', rng.getrandbits(16))
    put(MODEL + 0x17, 'B', rng.randint(0, 6))
    n = rng.randint(0, 6)
    put(MODEL + 0x24, 'H', n)
    put(MODEL + 0x30, 'Q', D + INDICES)
    put(MODEL + 0x38, 'Q', D + PARAMS)
    put(MODEL + 0x48, 'Q', D + ISET if rng.random() < 0.5 else 0)
    put(MODEL + 0x60, 'Q', D + SPHERE)
    put(MODEL + 0x90, 'Q', D + QVT)
    put(MVT + 0x1f0, 'Q', STUB + 0x10 * S_SHAPE)
    put(QVT, 'QQQ', STUB + 0x10 * S_ADJ, 0, STUB + 0x10 * S_GATE)
    put(PARAMS + 8, 'Q', D + MATS)
    put(PARAMS + 0x18, 'I', rng.getrandbits(32) & ~0x60)
    for i in range(8):
        put(MATS + 0x14 * i, 'I', rng.getrandbits(32))
        put(MATS + 0x14 * i + 0x10, 'I', rng.getrandbits(32))
        put(INDICES + 2 * i, 'H', rng.randint(0, 7))
        s = SHAPES + 0x80 * i
        put(SHAPE_PTRS + 8 * i, 'Q', D + s)
        put(s, 'QQ', D + SVT + 0, D + MODEL)
        put(s + 0x1a, 'HHHBBH', rng.randint(0, 7), 0, rng.getrandbits(16), rng.getrandbits(8), 0, rng.getrandbits(16))
        put(s + 0x68, 'Q', D + KEYSRC + 4 * i)
        put(KEYSRC + 4 * i + 0x1f8, 'I', rng.getrandbits(32))
    put(SVT + 0x60, 'Q', DEFAULT_KEY if rng.random() < 0.6 else STUB + 0x10 * S_KEY)
    rot = [[rng.gauss(0, 1) for _ in range(3)] for _ in range(3)]
    for j in range(3):
        fl(SPHERE + 4 * j, -40, 40)
        c, h = rng.uniform(-60, 60), rng.uniform(0, 12)
        put(ISET + 0x74 + 4 * j, 'I', f32(c - h)); put(ISET + 0x80 + 4 * j, 'I', f32(c + h))
    fl(SPHERE + 12, 0, 12)
    faces = rng.choice([0, 1, 2, 3, 6, 6, 6, 0x80000001])
    put(SET, 'Ii', faces, rng.randint(-1, 6))
    for k in range(6): put(SET + 8 + 8 * k, 'Q', D + CAMS + 0x300 * k)
    put(SET + 0x208, 'QQQQ', D + COUNTER, D + BUF, D + LISTS, D + LISTS + 0x40)
    put(COUNTER, 'I', rng.choice([0, 0, 3, 20, 24]))
    put(BUF + 8, 'I', rng.choice([0x1c, 0x1c, 2, 0, 5]))
    put(BUF + 0x10, 'Q', D + RECS)
    for l in range(2):
        put(LISTS + 0x40 * l + 0x20, 'Q', D + LISTE + 0x100 * l)
        put(LISTS + 0x40 * l + 0x2c, 'I', rng.randint(0, 10))
    for k in range(6):
        c = CAMS + 0x300 * k
        h, v = rng.uniform(0.3, 1.2), rng.uniform(0.3, 1.2)
        for j, pl in enumerate([(math.cos(h), 0, math.sin(h)), (-math.cos(h), 0, math.sin(h)),
                                (0, math.cos(v), math.sin(v)), (0, -math.cos(v), math.sin(v))]):
            for e in range(3): put(c + 8 + 16 * j + 4 * e, 'I', f32(pl[e]))
            fl(c + 8 + 16 * j + 12, -3, 3)
        for col in range(4):
            for row in range(4): fl(c + 0x108 + 16 * col + 4 * row, *((-1, 1) if col < 3 else (-30, 30)))
        fl(c + 0x1c8, 0.05, 3); fl(c + 0x1cc, 10, 90)
        for j in range(6):
            for e in range(3): fl(c + 0x1f0 + 16 * j + 4 * e, -1, 1)
            fl(c + 0x1f0 + 16 * j + 12, -80, 10)
        for e in range(3):
            fl(c + 0x250 + 4 * e, -80, -20); fl(c + 0x25c + 4 * e, 20, 80)
    return bytes(mem), int(rng.random() < 0.85) | rng.getrandbits(8) << 8

def main():
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 5000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    with open(sys.argv[1], 'wb') as out:
        out.write(struct.pack('<I', n))
        for _ in range(n):
            mem, box = case(rng)
            uc.mem_write(D, mem)
            st['log'], st['g'] = [], random.Random(rng.getrandbits(64))
            for i, v in enumerate((D + MODEL, D + SET, box)): uc.reg_write(UC_ARM64_REG_X0 + i, v)
            uc.reg_write(UC_ARM64_REG_SP, STK + 0x8000)
            uc.reg_write(UC_ARM64_REG_X30, END)
            uc.emu_start(LO, END, count=1000000)
            assert uc.reg_read(UC_ARM64_REG_PC) == END
            out.write(struct.pack('<II', box, xr(0) & 0xffffffff) + mem + bytes(uc.mem_read(D, REGION)))
            out.write(struct.pack('<I', len(st['log'])))
            for l in st['log']: out.write(struct.pack('<12Q', *l))
    code = [a for lo, hi in ((LO, HI), (ADD_LO, ADD_HI)) for a in range(lo, hi, 4) if struct.unpack_from('<I', img, a - B)[0]]
    miss = [a for a in code if a not in hits]
    print('coverage: %d / %d' % (len(code) - len(miss), len(code)), file=sys.stderr)
    print('unreached: ' + (' '.join('%x' % a for a in miss[:60]) or 'none'), file=sys.stderr)

if __name__ == '__main__':
    main()
