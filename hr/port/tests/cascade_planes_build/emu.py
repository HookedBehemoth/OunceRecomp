# Runs the engine's cascade_planes_build 0x80731c40 (a leaf) under unicorn on random views (rotations with
# translations, sometimes random or singular), projections (perspective, orthographic, random, singular), lights
# (or null; sometimes zero or NaN), extrude words, z ranges, preset plane lists (counts -2..30) and a few NaN /
# infinite / huge matrix entries, and writes the cases with the engine's results for host.cpp. Usage (repository
# root):
#   work/venv/bin/python -I hr/port/tests/cascade_planes_build/emu.py <cases.bin> [n] [seed]
import math, random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
FN = 0x80731c40
img = open(IMG, 'rb').read()
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, img)
OBJ, STK, RET = 0x100000, 0x400000, 0x500000
uc.mem_map(OBJ, 0x2000); uc.mem_map(STK, 0x10000); uc.mem_map(RET, 0x1000)
R, VIEW, PROJ, LIGHT = OBJ, OBJ + 0x800, OBJ + 0x900, OBJ + 0xa00
f32 = lambda x: struct.unpack('<f', struct.pack('<f', x))[0]

def rot(rng):
    a, b, c = (rng.uniform(-math.pi, math.pi) for _ in range(3))
    ca, sa, cb, sb, cc, sc = math.cos(a), math.sin(a), math.cos(b), math.sin(b), math.cos(c), math.sin(c)
    return [[cb * cc, -cb * sc, sb], [sa * sb * cc + ca * sc, -sa * sb * sc + ca * cc, -sa * cb],
            [-ca * sb * cc + sa * sc, ca * sb * sc + sa * cc, ca * cb]]

def view(rng):
    r = rng.random()
    if r < 0.05: return [rng.uniform(-2, 2) for _ in range(12)]
    if r < 0.08: return [0.0] * 12
    m = rot(rng); t = [rng.uniform(-500, 500) for _ in range(3)]
    return [m[0][0], m[0][1], m[0][2], t[0], m[1][0], m[1][1], m[1][2], t[1], m[2][0], m[2][1], m[2][2], t[2]]

def proj(rng):
    r = rng.random()
    if r < 0.05: return [rng.uniform(-2, 2) for _ in range(16)]
    if r < 0.08: return [0.0] * 16
    n, f = rng.uniform(0.05, 50), rng.uniform(60, 5000)
    if r < 0.5:
        t = math.tan(rng.uniform(0.2, 1.2)); a = rng.uniform(0.5, 2.5)
        return [1 / (t * a), 0, 0, 0, 0, 1 / t, 0, 0, 0, 0, -(f + n) / (f - n), -2 * f * n / (f - n), 0, 0, -1, 0]
    w, h = rng.uniform(1, 500), rng.uniform(1, 500)
    if r < 0.6: w, h = w * 10 ** rng.uniform(18, 30), h * 10 ** rng.uniform(18, 30)   # corner lengths past FLT_MAX
    return [2 / w, 0, 0, rng.uniform(-1, 1), 0, 2 / h, 0, rng.uniform(-1, 1), 0, 0, -2 / (f - n), -(f + n) / (f - n),
            0, 0, 0, 1]

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 5000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    for _ in range(n):
        v, p = view(rng), proj(rng)
        if rng.random() < 0.5: p = [p[4 * (i % 4) + i // 4] for i in range(16)]   # the transpose too
        has_light = rng.random() < 0.8
        L = [rng.uniform(-1, 1) for _ in range(3)]
        if rng.random() < 0.3: L = [0.0, -1.0, 0.0]
        if rng.random() < 0.7:
            l = math.sqrt(sum(x * x for x in L)) or 1; L = [x / l for x in L]
        if rng.random() < 0.05: L = [x * 10 ** rng.uniform(19, 30) for x in L]   # |L x n| past FLT_MAX
        r = rng.random()
        if r < 0.03: L[rng.randrange(3)] = math.nan
        elif r < 0.05: L = [0.0, 0.0, 0.0]
        r = rng.random()
        if r < 0.02: v[rng.randrange(12)] = rng.choice([math.nan, math.inf, -math.inf])
        elif r < 0.04: p[rng.randrange(16)] = rng.choice([math.nan, math.inf, -math.inf])
        elif r < 0.06: v[:3] = [x * 1e38 for x in v[:3]]
        ext = rng.choice([0, 1, 1, rng.getrandbits(32)])
        z0, z1 = rng.choice([(-1.0, 1.0), (rng.uniform(-1, 1), rng.uniform(-1, 1)), (0.0, 1.0)])
        count = rng.choice([0, 0, 0, rng.randrange(0, 25), rng.randrange(20, 31), -rng.randrange(1, 3)])
        planes = []
        for i in range(24):
            q = [rng.uniform(-1, 1) for _ in range(3)]
            if rng.random() < 0.5:
                l = math.sqrt(sum(x * x for x in q)) or 1; q = [x / l for x in q]
            planes += q + [rng.uniform(-1000, 1000)]
        uc.mem_write(R + 0x490, struct.pack('<i', count) + struct.pack('<96f', *planes))
        uc.mem_write(VIEW, struct.pack('<12f', *v)); uc.mem_write(PROJ, struct.pack('<16f', *p))
        uc.mem_write(LIGHT, struct.pack('<3f', *L))
        for r_, val in ((UC_ARM64_REG_X0, R), (UC_ARM64_REG_X1, VIEW), (UC_ARM64_REG_X2, PROJ),
                        (UC_ARM64_REG_X3, LIGHT if has_light else 0), (UC_ARM64_REG_X4, ext),
                        (UC_ARM64_REG_SP, STK + 0x8000), (UC_ARM64_REG_X30, RET)):
            uc.reg_write(r_, val)
        uc.reg_write(UC_ARM64_REG_S0, struct.unpack('<I', struct.pack('<f', z0))[0])
        uc.reg_write(UC_ARM64_REG_S1, struct.unpack('<I', struct.pack('<f', z1))[0])
        uc.ctl_flush_tb()
        uc.emu_start(FN, RET, count=100000)
        assert uc.reg_read(UC_ARM64_REG_PC) == RET
        res = uc.mem_read(R + 0x490, 4 + 0x180)
        out.write(struct.pack('<12f16f3fBIffi', *v, *p, *L, has_light, ext, z0, z1, count) + struct.pack('<96f', *planes))
        out.write(res)

main()
