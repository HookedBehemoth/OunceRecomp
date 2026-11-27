# Runs the engine's sun_shadow_slice_body 0x807352f0 (whole, with f_80735d70 and math_mtx44_inverse 0x802a5b60
# native) and math_mtx44_inverse alone under unicorn on random inputs and writes each case with the engine's outputs
# for host.cpp. pacibsp / retab patched to nop / ret; libc_memset (0x83c62360) done in Python. Every run flushes the
# translation-block cache and must stop at the return address.
# Kind 0 (slice body): a data region with the body at D (random unk / current words: 0, 1, 2, 3, 0xffffffff, random),
# two polygon lists with capacities 0..8 and counts 0..10 (counts past the capacity), items that share polygons,
# polygons with capacities 0..8 and counts at random, vertex arrays over a random fill; views (rotations with
# translations, random, singular, NaN / inf / huge entries; NaNs with distinct payloads: 10% dense, 25% two), projections (perspective, orthographic, random,
# singular, NaN / inf), near / far (positive, 0, negative, NaN, inf, near == far). The frame below the call is filled
# with random words; its two inverse slots (sp+0x4c.., sp+0x80..) are written to the case (the singular paths read
# them).
# Kind 1 (math_mtx44_inverse alone): random / structured / singular matrices with special values, out pre-filled.
# Usage (repository root):
#   work/venv/bin/python -I hr/port/tests/sun_shadow_slice_body/emu.py <cases.bin> [n per kind] [seed]
# File: u32 n0, u32 n1; kind 0 cases: region before (REGION bytes), view (12 u32), proj (16 u32), near, far (u32),
# the frame slots (28 u32), region after; kind 1 cases: m (16 u32), out before (16 u32), out after (16 u32), w0.
import math, random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
D, REGION = 0x10000000, 0x4000
STK, END = 0x20000000, 0x30000000
SLICE, SLICE_RETAB = 0x807352f0, 0x80735d48
FACES, FACES_RETAB = 0x80735d70, 0x80736420
INV = 0x802a5b60
MEMSET = 0x83c62360

img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for a in (SLICE, FACES):
    struct.pack_into('<I', img, a - B, 0xd503201f)
for a in (SLICE_RETAB, FACES_RETAB):
    struct.pack_into('<I', img, a - B, 0xd65f03c0)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
uc.mem_map(D, REGION)
uc.mem_map(STK, 0x10000)
uc.mem_map(END, 0x1000)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
SP0 = STK + 0x8000

def hook(uc, addr, size, ud):
    x0, w1, x2 = (uc.reg_read(r) for r in (UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2))
    if x2:
        uc.mem_write(x0, bytes([w1 & 0xff]) * x2)
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
uc.hook_add(UC_HOOK_CODE, hook, begin=MEMSET, end=MEMSET)

# Coverage: the distinct instructions executed inside the ported ranges (whole functions, from tools/re/re fn)
RANGES = [(SLICE, 672), (FACES, 429), (INV, 176)]
RANGE = set(a + 4 * i for a, n in RANGES for i in range(n))
hits = set()
def block(uc, addr, size, ud):
    for a in range(addr, addr + size, 4):
        if a in RANGE: hits.add(a)
for a, n in RANGES:
    uc.hook_add(UC_HOOK_BLOCK, block, begin=a, end=a + 4 * n - 1)

def run(pc, regs):
    uc.ctl_flush_tb()
    for r, v in regs + [(UC_ARM64_REG_SP, SP0), (UC_ARM64_REG_X30, END)]:
        uc.reg_write(r, v)
    uc.emu_start(pc, END, count=1000000)
    assert uc.reg_read(UC_ARM64_REG_PC) == END, hex(uc.reg_read(UC_ARM64_REG_PC))

rng = None
SPECIAL = [0x7fc00000, 0xffc00000, 0x7f800001, 0xff812345, 0x7fa00000, 0x7f800000, 0xff800000, 0, 0x80000000, 1,
           0x80000005, 0x7f7fffff, 0xff7fffff, 0x3f800000, 0xbf800000]
def fb(v):
    if math.isfinite(v) and abs(v) > 3.4028234663852886e38: v = math.copysign(math.inf, v)
    return struct.unpack('<I', struct.pack('<f', v))[0]
def bf(u): return struct.unpack('<f', struct.pack('<I', u))[0]
def rf(scale=10.0):
    r = rng.random()
    if r < 0.02: return rng.choice(SPECIAL)
    if r < 0.03: return fb(rng.uniform(-3e38, 3e38))
    if r < 0.04: return fb(rng.uniform(-1e-20, 1e-20))
    return fb(rng.uniform(-scale, scale))
def spoil(m, p):
    for i in range(len(m)):
        if rng.random() < p: m[i] = rng.choice(SPECIAL) if rng.random() < 0.7 else fb(rng.choice([3e38, -3e38, 1e-30]))
    return m
def rot():
    a, b, c = (rng.uniform(-math.pi, math.pi) for _ in range(3))
    ca, sa, cb, sb, cc, sc = math.cos(a), math.sin(a), math.cos(b), math.sin(b), math.cos(c), math.sin(c)
    return [[cb * cc, -cb * sc, sb], [sa * sb * cc + ca * sc, -sa * sb * sc + ca * cc, -sa * cb],
            [-ca * sb * cc + sa * sc, ca * sb * sc + sa * cc, ca * cb]]
def nan():   # a NaN with a random payload, sign and quiet bit (operand order shows in which one survives)
    return (rng.getrandbits(1) << 31) | 0x7f800000 | (rng.getrandbits(23) or 1)
def nanny(m):   # NaNs with distinct payloads, so two meet in one instruction: 10% dense, 25% exactly two
    r = rng.random()
    if r < 0.1:
        for i in range(len(m)):
            if rng.random() < 0.35: m[i] = nan()
    elif r < 0.35:
        for i in rng.sample(range(len(m)), 2): m[i] = nan()
    return m
def view34():
    r = rng.random()
    if r < 0.6:
        rows = rot()
        m = []
        for i in range(3): m += [fb(rows[i][0]), fb(rows[i][1]), fb(rows[i][2]), fb(rng.uniform(-1000, 1000))]
    elif r < 0.8:
        m = [rf() for _ in range(12)]
    elif r < 0.9:   # singular: a zero row, two equal rows or a zero column
        m = [rf() for _ in range(12)]
        k = rng.randrange(3)
        if rng.random() < 0.4: m[4 * k:4 * k + 3] = [0, 0, rng.choice([0, 0x80000000])]
        elif rng.random() < 0.5: m[4 * k:4 * k + 3] = m[4 * ((k + 1) % 3):4 * ((k + 1) % 3) + 3]
        else:
            for i in range(3): m[4 * i + k] = 0
    else:
        m = [rf() for _ in range(12)]
    return nanny(spoil(m, 0.03 if rng.random() < 0.2 else 0.0))
def proj44():
    r = rng.random()
    if r < 0.45:   # perspective (sead's: row 3 (0, 0, -1, 0))
        t = math.tan(rng.uniform(0.1, 1.5) / 2); a = rng.uniform(0.5, 2.5); n = rng.uniform(0.01, 10); f = n + rng.uniform(0.1, 5000)
        m = [1 / (a * t), 0, 0, 0, 0, 1 / t, 0, 0, 0, 0, -(f + n) / (f - n), -2 * f * n / (f - n), 0, 0, -1, 0]
        m = [fb(v) for v in m]
    elif r < 0.65:   # orthographic
        w, h, n, f = rng.uniform(1, 500), rng.uniform(1, 500), rng.uniform(-100, 10), rng.uniform(11, 5000)
        m = [fb(v) for v in [2 / w, 0, 0, rng.uniform(-1, 1), 0, 2 / h, 0, rng.uniform(-1, 1), 0, 0, -2 / (f - n), -(f + n) / (f - n), 0, 0, 0, 1]]
    elif r < 0.85:
        m = [rf(3.0) for _ in range(16)]
    elif r < 0.93:   # singular
        m = [rf(3.0) for _ in range(16)]
        k = rng.randrange(4)
        if rng.random() < 0.5: m[4 * k:4 * k + 4] = [0, 0, 0, 0]
        else: m[4 * k:4 * k + 4] = m[4 * ((k + 1) % 4):4 * ((k + 1) % 4) + 4]
    else:
        m = [rng.choice([0, 0x3f800000, 0xbf800000, 0x40000000]) for _ in range(16)]
    return nanny(spoil(m, 0.03 if rng.random() < 0.2 else 0.0))
def nearfar():
    def one():
        r = rng.random()
        if r < 0.05: return rng.choice(SPECIAL)
        if r < 0.1: return fb(-rng.uniform(0, 100))
        return fb(rng.uniform(0, 3000))
    n, f = one(), one()
    if rng.random() < 0.05: f = n
    return n, f

def case_slice():
    mem = bytearray(rng.getrandbits(8) for _ in range(REGION)) if rng.random() < 0.5 else bytearray(b'\xa5' * REGION)
    # body at D: unk words, two lists, current
    polys = [D + 0x200 + 0x18 * k for k in range(16)]
    for li in range(2):
        cap = rng.randint(0, 8)
        cnt = rng.randint(0, 10) if rng.random() < 0.3 else rng.randint(0, cap)
        if rng.random() < 0.03: cnt = 0x7fffffff   # the count's wrap (add w8, w8, #1)
        items = D + 0x100 + 0x40 * li
        struct.pack_into('<IIQi', mem, 0x18 + 0x18 * li, cap, rng.getrandbits(32), items, cnt)
        for j in range(8):
            struct.pack_into('<Q', mem, items - D + 8 * j, rng.choice(polys))
    cur = rng.choice([0, 1, 0, 1, 2, 3, 0xffffffff, rng.getrandbits(32)])
    struct.pack_into('<I', mem, 0x48, cur)
    for k in range(16):
        cap = rng.randint(0, 8)
        cnt = rng.choice([0, 0, rng.randint(0, 10), rng.getrandbits(32) - (1 << 31)])
        struct.pack_into('<IIQi', mem, polys[k] - D, cap, rng.getrandbits(32), D + 0x800 + 0x60 * k, cnt)
    v, p = view34(), proj44()
    n, f = nearfar()
    uc.mem_write(D, bytes(mem))
    frame = [rng.getrandbits(32) if rng.random() < 0.5 else fb(rng.uniform(-10, 10)) for _ in range(0x190 // 4)]
    uc.mem_write(SP0 - 0x190, struct.pack('<%dI' % len(frame), *frame))
    slots = frame[0x4c // 4:0x4c // 4 + 12] + frame[0x80 // 4:0x80 // 4 + 16]
    uc.mem_write(D + 0x3000, struct.pack('<12I', *v))
    uc.mem_write(D + 0x3040, struct.pack('<16I', *p))
    mem[0x3000:0x3030] = struct.pack('<12I', *v)
    mem[0x3040:0x3080] = struct.pack('<16I', *p)
    uc.reg_write(UC_ARM64_REG_S0, n); uc.reg_write(UC_ARM64_REG_S1, f)
    run(SLICE, [(UC_ARM64_REG_X0, D), (UC_ARM64_REG_X1, D + 0x3000), (UC_ARM64_REG_X2, D + 0x3040)])
    return (bytes(mem) + struct.pack('<12I16I2I28I', *v, *p, n, f, *slots) + bytes(uc.mem_read(D, REGION)))

def case_inv():
    r = rng.random()
    if r < 0.5: m = proj44()
    elif r < 0.8: m = [rf(5.0) for _ in range(16)]
    else: m = spoil([rf(2.0) for _ in range(16)], 0.1)
    before = [rng.getrandbits(32) for _ in range(16)]
    uc.mem_write(D + 0x100, struct.pack('<16I', *m))
    uc.mem_write(D, struct.pack('<16I', *before))
    run(INV, [(UC_ARM64_REG_X0, D), (UC_ARM64_REG_X1, D + 0x100)])
    return struct.pack('<16I16I', *m, *before) + bytes(uc.mem_read(D, 0x40)) + struct.pack('<I', uc.reg_read(UC_ARM64_REG_X0) & 0xffffffff)

def main():
    global rng
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 2000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<II', n, n))
    for _ in range(n): out.write(case_slice())
    for _ in range(n): out.write(case_inv())
    miss = sorted(RANGE - hits)
    print('coverage: %d / %d' % (len(RANGE & hits), len(RANGE)), file=sys.stderr)
    print('unreached: ' + (' '.join('%x' % a for a in miss) or 'none'), file=sys.stderr)

main()
