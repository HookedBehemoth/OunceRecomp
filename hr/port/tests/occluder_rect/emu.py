# The occluder's sphere rectangles under unicorn on random grids: kind 0 the perspective box 0x834bc390, kind 1
# cull_occluder_rect_mode1 0x834bc250 (cull_occluder_rect_points and math_vec3_normalize from the image), kind 2
# cull_occluder_rect_mode2 0x834bc460 (with the perspective box).
# The reciprocal estimates (frecpe) are replaced by exact reciprocals: libs divides.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/occluder_rect/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 kind, the region's 0x1000 bytes before, the rectangle's 4 s32 after.
import math, random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B, D, SIZE, STK, END = 0x80000000, 0x10000000, 0x1000, 0x20000000, 0x30000000
PROJ, RECT, CENTER, RADIUS, COLS, ROWS = 0x0, 0x100, 0x110, 0x120, 0x200, 0x800
FN = [0x834bc390, 0x834bc250, 0x834bc460]
COVER = [(0x834bc390, 0x834bc45c), (0x834bc250, 0x834bc384), (0x834bc460, 0x834bc678)]

img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
PAC = {0xd503237f: 0xd503201f, 0xd503233f: 0xd503201f, 0xd50323ff: 0xd503201f, 0xd50323bf: 0xd503201f,
       0xd65f0fff: 0xd65f03c0, 0xd65f0bff: 0xd65f03c0}
recp = {}
for lo, hi in COVER + [(0x800a7f00, 0x800a8000), (0x8002b0a0, 0x8002b160)]:
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in PAC: struct.pack_into('<I', img, a - B, PAC[w])
        if w & 0xbffffc00 == 0x0ea1d800: recp[a] = (w & 31, w >> 5 & 31, 2)         # frecpe v.2s
        if w & 0xfffffc00 == 0x5ea1d800: recp[a] = (w & 31, w >> 5 & 31, 1)         # frecpe s
        if a in recp: struct.pack_into('<I', img, a - B, 0xd503201f)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
for base, size in ((D, SIZE), (STK, 0x10000), (END, 0x1000)): uc.mem_map(base, size)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)

def inv(x):
    if math.isnan(x): return x
    if x == 0: return math.copysign(math.inf, x)
    try: return struct.unpack('<f', struct.pack('<f', 1.0 / x))[0]
    except OverflowError: return math.copysign(math.inf, x)
def on_recp(uc, a, sz, ud):
    d, s, n = recp[a]
    v = uc.reg_read(UC_ARM64_REG_V0 + s)
    x = struct.unpack('<4f', v.to_bytes(16, 'little'))[:n]
    r = struct.pack('<%df' % n, *(inv(y) for y in x)).ljust(16, b'\0')
    uc.reg_write(UC_ARM64_REG_V0 + d, int.from_bytes(r, 'little'))
for a in recp: uc.hook_add(UC_HOOK_CODE, on_recp, begin=a, end=a)
hits, cover = set(), {a for lo, hi in COVER for a in range(lo, hi, 4)}
uc.hook_add(UC_HOOK_CODE, lambda uc, a, sz, ud: hits.add(a) if a in cover else None, begin=0x834bc250, end=0x834bc680)

def make(rng, kind):
    d = bytearray(rng.getrandbits(8) for _ in range(SIZE))
    def f(o, *v): struct.pack_into('<%df' % len(v), d, o, *v)
    nx, ny = rng.randint(1, 24), rng.randint(1, 16)
    near = rng.choice((0.05, 0.1, 1.0, rng.uniform(0.01, 5)))
    tx, ty = rng.uniform(0.2, 1.6), rng.uniform(0.2, 1.2)
    ox, oy = (0.0, 0.0) if rng.random() < 0.6 else (rng.uniform(-1, 1), rng.uniform(-1, 1))
    cols, rows = (nx, ny) if rng.random() < 0.9 else (rng.randint(1, nx), rng.randint(1, ny))
    struct.pack_into('<IIQIIQii', d, PROJ, cols, 0, D + COLS, rows, 0, D + ROWS, nx, ny)
    f(0x28, near, 1000.0)
    struct.pack_into('<HH', d, 0x30, nx - 1, ny - 1)
    f(0x34, nx / (2 * tx), ny / (2 * ty), nx * 0.5 * (1 + ox), ny * 0.5 * (1 + oy))
    inset = rng.choice((0, 0, 0.1, -0.2))
    def slope(i, n, t, o): return (2.0 * i / n - 1 - o) * t
    def plane(x, flip, axis):
        # The plane through the eye and the line at slope x; its normal points to smaller (flip: larger) values.
        s = (1 if flip else -1) / math.hypot(1, x)
        n = [0, 0, x * s]; n[axis] = s
        return (*n, 0.0 if rng.random() < 0.8 else rng.uniform(-.2, .2))
    real = rng.random() < 0.8
    for i in range(nx):
        a = plane(slope(i + inset, nx, tx, ox), False, 0); b = plane(slope(i + 1 - inset, nx, tx, ox), True, 0)
        if not real: a, b = ([rng.uniform(-2, 2) for _ in range(4)] for _ in range(2))
        f(COLS + 0x30 * i + 0x10, *a, *b)
    for j in range(ny):
        top = ny - j
        a = plane(slope(top - inset, ny, ty, oy), True, 1); b = plane(slope(top - 1 + inset, ny, ty, oy), False, 1)
        if not real: a, b = ([rng.uniform(-2, 2) for _ in range(4)] for _ in range(2))
        f(ROWS + 0x30 * j + 0x10, *a, *b)
    z = -math.exp(rng.uniform(-2, 5)) if rng.random() < 0.9 else rng.uniform(-3, 3)
    f(CENTER, rng.uniform(-1.3, 1.3) * abs(z) * tx, rng.uniform(-1.3, 1.3) * abs(z) * ty, z)
    r = math.exp(rng.uniform(-3, 2)) * rng.choice((0.1, 1, 1))
    if rng.random() < 0.6: f(RADIUS, r, r, r)
    else: f(RADIUS, *(r * rng.uniform(0.2, 2) for _ in range(3)))
    if rng.random() < 0.02: f(CENTER, 0, 0, 0)
    if rng.random() < 0.02: f(CENTER, 0, rng.uniform(-4, 4), 0)
    return bytes(d)

out, n, seed = sys.argv[1], int(sys.argv[2]) if len(sys.argv) > 2 else 3000, int(sys.argv[3]) if len(sys.argv) > 3 else 1
rng = random.Random(seed)
with open(out, 'wb') as fo:
    fo.write(struct.pack('<I', n))
    for c in range(n):
        kind = c % 3
        d = make(rng, kind)
        uc.mem_write(D, d)
        for r, v in ((UC_ARM64_REG_X0, D + PROJ), (UC_ARM64_REG_X1, D + RECT), (UC_ARM64_REG_X2, D + CENTER),
                     (UC_ARM64_REG_X3, D + RADIUS), (UC_ARM64_REG_X30, END), (UC_ARM64_REG_SP, STK + 0x8000)):
            uc.reg_write(r, v)
        if kind == 1: uc.reg_write(UC_ARM64_REG_V0, struct.unpack_from('<I', d, RADIUS)[0])
        uc.emu_start(FN[kind], END, count=100000)
        assert uc.reg_read(UC_ARM64_REG_PC) == END, hex(uc.reg_read(UC_ARM64_REG_PC))
        fo.write(struct.pack('<I', kind) + d + bytes(uc.mem_read(D + RECT, 16)))
miss = sorted(cover - hits)
print('coverage: %d / %d' % (len(hits), len(cover)), file=sys.stderr)
if miss: print('unreached:', ' '.join(hex(a) for a in miss[:40]), file=sys.stderr)
