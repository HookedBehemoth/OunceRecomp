# Runs the engine's sun_shadow_lispsm_fit 0x80733be0 under unicorn (every callee native: sun_shadow_body_nearest,
# f_807350e0, sead_look_at_camera_update, math_mtx44_inverse, sead_persp_proj_inline_a with f_834a6160; libc_memcpy /
# libc_memset done in Python; every pacibsp / retab in the image patched to nop / ret) and writes each case with the
# engine's result for host.cpp.
# A case: the record R at D with its body's polygon lists in the region (current word 0, 1, 2, 3, -1 or random;
# capacities and counts past them), mostly filled by the engine's own sun_shadow_slice_body from a random camera
# (rotation and translation, perspective / random projection, near / far incl. 0, negative, equal, NaN), else random
# vertices; the light view a rotation toward a random light (or random), the light projection orthographic,
# perspective or random; R+0x130 (the body's nearest tolerance), R+0x144 / R+0x154 (near / far), the fit byte
# R+0x614, x3's pair (0, negative, large), s0 / s1 (incl. negative, NaN), w2 0, 1, 2, 3, 7 or -1; the camera view at
# R+0x2e8 or elsewhere (sometimes singular, NaN, a zero / infinite row 2); [[g_84ca5858]] 0, 1 or 2, the projection
# object's device words random; the entry's s14..s17, s25..s31 and the frame's sp+0xbc / sp+0x218.. random (the
# singular paths read them), written to the case. Special values sprinkled into the matrices; NaNs with distinct
# payloads (some matrices dense, some with exactly two; the scalars) so that operand order shows.
# uc.ctl_flush_tb() before every run; the stop pc asserted.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/sun_shadow_lispsm_fit/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: region before (REGION bytes), u32 w2, u32 cv offset, a0, a1 (u32), u32 depth mode, the
# residue (12 + 16 u32), u32 path mask, region after.
import math, random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
D, REGION = 0x10000000, 0x4000
STK, END = 0x20000000, 0x30000000
FIT, SLICE = 0x80733be0, 0x807352f0
MEMCPY, MEMSET = 0x83c62370, 0x83c62360
DEPTH, DEVROT, DEVF = 0x84e9f6c0, 0x84e9f6b8, 0x84e9f6bc
PATHS = {0x80734a44: 1, 0x80734f18: 2, 0x80734f1c: 4, 0x80734d10: 8, 0x80734848: 16, 0x80734e04: 32,
         0x80734e98: 64, 0x80734d74: 128, 0x80734db4: 256, 0x80734d38: 512, 0x80734cf4: 1024, 0x80734d04: 2048,
         0x80734078: 4096, 0x80733f34: 8192, 0x80734f0c: 16384}

img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for old, new in ((0xd503237f, 0xd503201f), (0xd65f0fff, 0xd65f03c0)):  # pacibsp -> nop, retab -> ret
    pat, off = struct.pack('<I', old), img.find(struct.pack('<I', old))
    while off >= 0:
        if off % 4 == 0: img[off:off + 4] = struct.pack('<I', new)
        off = img.find(pat, off + 1)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
del img
uc.mem_map(D, REGION)
uc.mem_map(STK, 0x10000)
uc.mem_map(END, 0x1000)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
SP0 = STK + 0x8000
state = {'mask': 0}

def libc(uc, addr, size, ud):
    x0, x1, x2 = (uc.reg_read(r) for r in (UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2))
    if x2:
        if addr == MEMCPY: uc.mem_write(x0, bytes(uc.mem_read(x1, x2)))
        else: uc.mem_write(x0, bytes([x1 & 0xff]) * x2)
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
uc.hook_add(UC_HOOK_CODE, libc, begin=MEMSET, end=MEMSET)
uc.hook_add(UC_HOOK_CODE, libc, begin=MEMCPY, end=MEMCPY)
def path(uc, addr, size, ud):
    state['mask'] |= PATHS.get(addr, 0)
for a in PATHS: uc.hook_add(UC_HOOK_CODE, path, begin=a, end=a)

# Coverage: the distinct instructions executed inside the ported ranges (whole functions, from tools/re/re fn)
RANGE, hits = set(), set()
def cover(ranges):
    def block(uc, addr, size, ud):
        for a in range(addr, addr + size, 4):
            if a in RANGE: hits.add(a)
    for a, n in ranges:
        RANGE.update(a + 4 * i for i in range(n))
        uc.hook_add(UC_HOOK_BLOCK, block, begin=a, end=a + 4 * n - 1)
def report():
    miss = sorted(RANGE - hits)
    print('coverage: %d / %d' % (len(RANGE & hits), len(RANGE)), file=sys.stderr)
    print('unreached: ' + (' '.join('%x' % a for a in miss) or 'none'), file=sys.stderr)

def run(pc, regs):
    uc.ctl_flush_tb()
    for r, v in regs + [(UC_ARM64_REG_SP, SP0), (UC_ARM64_REG_X30, END)]:
        uc.reg_write(r, v)
    uc.emu_start(pc, END, count=3000000)
    assert uc.reg_read(UC_ARM64_REG_PC) == END, hex(uc.reg_read(UC_ARM64_REG_PC))

rng = None
ENTRY, PREP = FIT, None      # sun_shadow_record_refit's emu.py sets them (its entry; its record fields)
SPECIAL = [0x7fc00000, 0xffc00000, 0x7f800001, 0xff812345, 0x7fa00000, 0x7f800000, 0xff800000, 0, 0x80000000, 1,
           0x80000005, 0x7f7fffff, 0xff7fffff, 0x3f800000, 0xbf800000]
def fb(v):
    if math.isfinite(v) and abs(v) > 3.4028234663852886e38: v = math.copysign(math.inf, v)
    return struct.unpack('<I', struct.pack('<f', v))[0]
def rf(scale=10.0):
    r = rng.random()
    if r < 0.02: return rng.choice(SPECIAL)
    if r < 0.03: return fb(rng.uniform(-3e38, 3e38))
    return fb(rng.uniform(-scale, scale))
def spoil(m, p):
    for i in range(len(m)):
        if rng.random() < p: m[i] = rng.choice(SPECIAL) if rng.random() < 0.7 else fb(rng.choice([3e38, -3e38, 1e-30]))
    return m
def nan():   # a NaN with a random payload, sign and quiet bit (operand order shows in which one survives)
    return (rng.getrandbits(1) << 31) | 0x7f800000 | (rng.getrandbits(23) or 1)
def nanny(m, p=0.35):   # NaNs with distinct payloads, so two meet in one instruction: 6% dense, 15% exactly two
    r = rng.random()
    if r < 0.06:
        for i in range(len(m)):
            if rng.random() < p: m[i] = nan()
    elif r < 0.21:
        for i in rng.sample(range(len(m)), 2): m[i] = nan()
    return m
def rot():
    a, b, c = (rng.uniform(-math.pi, math.pi) for _ in range(3))
    ca, sa, cb, sb, cc, sc = math.cos(a), math.sin(a), math.cos(b), math.sin(b), math.cos(c), math.sin(c)
    return [[cb * cc, -cb * sc, sb], [sa * sb * cc + ca * sc, -sa * sb * sc + ca * cc, -sa * cb],
            [-ca * sb * cc + sa * sc, ca * sb * sc + sa * cc, ca * cb]]
def view34(t=1000.0):
    r = rng.random()
    if r < 0.8:
        rows = rot()
        m = []
        for i in range(3): m += [fb(rows[i][0]), fb(rows[i][1]), fb(rows[i][2]), fb(rng.uniform(-t, t))]
    elif r < 0.9:
        m = [rf() for _ in range(12)]
        k = rng.randrange(3)
        if rng.random() < 0.5: m[4 * k:4 * k + 3] = [0, 0, 0]
        else: m[4 * k:4 * k + 3] = m[4 * ((k + 1) % 3):4 * ((k + 1) % 3) + 3]
    else:
        m = [rf() for _ in range(12)]
        if rng.random() < 0.3: m[8:11] = [rng.choice([0x7f800000, 0x7f7fffff, 0, 0x20000000]) for _ in range(3)]
    return nanny(spoil(m, 0.03 if rng.random() < 0.15 else 0.0))
def persp():
    t = math.tan(rng.uniform(0.2, 1.5) / 2); a = rng.uniform(0.5, 2.5); n = rng.uniform(0.05, 10); f = n + rng.uniform(1, 3000)
    return [fb(v) for v in [1 / (a * t), 0, 0, 0, 0, 1 / t, 0, 0, 0, 0, -(f + n) / (f - n), -2 * f * n / (f - n), 0, 0, -1, 0]]
def ortho(w=None):
    w = w or rng.uniform(5, 2000)
    h, n, f = rng.uniform(5, 2000), rng.uniform(-3000, 0), rng.uniform(1, 3000)
    return [fb(v) for v in [2 / w, 0, 0, rng.uniform(-0.2, 0.2), 0, 2 / h, 0, rng.uniform(-0.2, 0.2), 0, 0, -2 / (f - n), -(f + n) / (f - n), 0, 0, 0, 1]]
def light_proj():
    r = rng.random()
    m = ortho() if r < 0.6 else persp() if r < 0.8 else [rf(3.0) for _ in range(16)]
    return nanny(spoil(m, 0.03 if rng.random() < 0.1 else 0.0))

def case():
    mem = bytearray(rng.getrandbits(8) for _ in range(REGION)) if rng.random() < 0.3 else bytearray(b'\xa5' * REGION)
    R = 0
    polys = [D + 0x800 + 0x18 * k for k in range(16)]
    for li in range(2):
        cap = rng.choice([6, 7, 8, 8, 8, rng.randint(0, 8)])
        cnt = rng.randint(0, 10) if rng.random() < 0.2 else rng.randint(0, min(cap, 3))
        items = D + 0x700 + 0x40 * li
        struct.pack_into('<IIQi', mem, R + 0x98 + 0x18 * li, cap, rng.getrandbits(32), items, cnt)
        own = polys[8 * li:8 * li + 8]
        for j in range(8):
            struct.pack_into('<Q', mem, items - D + 8 * j, own[j] if rng.random() < 0.9 else rng.choice(polys))
    cur = rng.choice([0, 1, 0, 1, 0, 1, 2, 3, 0xffffffff, rng.getrandbits(32)])
    struct.pack_into('<I', mem, R + 0xc8, cur)
    for k in range(16):
        cap = rng.choice([4, 5, 8, rng.randint(0, 8)])
        cnt = rng.choice([0, rng.randint(0, 10), rng.randint(0, cap)])
        struct.pack_into('<IIQi', mem, polys[k] - D, cap, rng.getrandbits(32), D + 0x1000 + 0x60 * k, cnt)
        if rng.random() < 0.5:
            for v in range(8):
                struct.pack_into('<3I', mem, 0x1000 + 0x60 * k + 12 * v, *[fb(rng.uniform(-500, 500)) for _ in range(3)])
    cv = view34()
    cvo = 0x2e8 if rng.random() < 0.7 else 0x3000
    struct.pack_into('<12I', mem, cvo, *cv)
    near = fb(rng.uniform(0.1, 50)) if rng.random() < 0.9 else rf(100.0)
    far = fb(struct.unpack('<f', struct.pack('<I', near))[0] + rng.uniform(1, 2000)) if rng.random() < 0.9 else rf(3000.0)
    cp = persp() if rng.random() < 0.85 else spoil([rf(3.0) for _ in range(16)], 0.05)
    struct.pack_into('<16I', mem, 0x3040, *cp)
    uc.mem_write(D, bytes(mem))
    if rng.random() < 0.85:                                          # the body from the engine's slice body
        uc.reg_write(UC_ARM64_REG_S0, near); uc.reg_write(UC_ARM64_REG_S1, far)
        run(SLICE, [(UC_ARM64_REG_X0, D + 0x80), (UC_ARM64_REG_X1, D + cvo), (UC_ARM64_REG_X2, D + 0x3040)])
        mem = bytearray(uc.mem_read(D, REGION))
    struct.pack_into('<I', mem, 0x130, fb(rng.choice([0.0, 0.01, 0.5, 5.0, 50.0, rng.uniform(0, 100)])) if rng.random() < 0.95 else rng.choice(SPECIAL))
    struct.pack_into('<I', mem, 0x144, near if rng.random() < 0.8 else rf(100.0))
    struct.pack_into('<I', mem, 0x154, far if rng.random() < 0.8 else rf(3000.0))
    if rng.random() < 0.1:   # NaN-dense scalars: the tolerance, near, far
        for o in (0x130, 0x144, 0x154):
            if rng.random() < 0.5: struct.pack_into('<I', mem, o, nan())
    lv = view34(300.0)
    struct.pack_into('<12I', mem, 0x158, *lv)
    struct.pack_into('<16I', mem, 0x188, *light_proj())
    mem[0x614] = rng.choice([0, 1, 1, 2, 3, rng.getrandbits(8)])
    xs = [rng.choice([0, 1, 2, 1024, 2048, 4096, -1, -2048, 0x7fffffff, -0x80000000, rng.getrandbits(32) - (1 << 31)]) for _ in range(2)]
    struct.pack_into('<ii', mem, 0x3100, *xs)
    a0 = rng.choice([0, fb(rng.uniform(-50, 50)), fb(rng.uniform(0, 10)), rng.choice(SPECIAL)])
    a1 = rng.choice([0, fb(rng.uniform(-50, 50)), fb(rng.uniform(0, 10)), rng.choice(SPECIAL)])
    if rng.random() < 0.05: a0, a1 = nan(), nan()
    w2 = rng.choice([0, 0, 0, 0, 1, 2, 2, 3, 7, 0xffffffff])
    depth = rng.choice([0, 1, 1, 2])
    uc.mem_write(DEPTH, struct.pack('<I', depth))
    uc.mem_write(DEVROT, struct.pack('<I', rng.randint(0, 6)))
    uc.mem_write(DEVF, struct.pack('<I', rf()))
    if PREP: PREP(mem)
    uc.mem_write(D, bytes(mem))
    # the residue: entry registers and the frame
    regs = [rng.getrandbits(32) if rng.random() < 0.3 else fb(rng.uniform(-2, 2)) for _ in range(11)]
    for r, v in zip((14, 15, 16, 17, 25, 26, 27, 28, 29, 30, 31), regs):
        uc.reg_write(UC_ARM64_REG_D0 + r, rng.getrandbits(32) << 32 | v)
    frame = [rng.getrandbits(32) if rng.random() < 0.3 else fb(rng.uniform(-2, 2)) for _ in range(0x370 // 4)]
    uc.mem_write(SP0 - 0x370, struct.pack('<%dI' % len(frame), *frame))
    resid = regs + [frame[0xbc // 4]] + frame[0x218 // 4:0x218 // 4 + 16]
    uc.reg_write(UC_ARM64_REG_S0, a0); uc.reg_write(UC_ARM64_REG_S1, a1)
    state['mask'] = 0
    run(ENTRY, [(UC_ARM64_REG_X0, D), (UC_ARM64_REG_X1, D + cvo), (UC_ARM64_REG_X2, w2), (UC_ARM64_REG_X3, D + 0x3100)])
    return (bytes(mem) + struct.pack('<IIIII', w2, cvo, a0, a1, depth) + struct.pack('<28I', *resid) +
            struct.pack('<I', state['mask']) + bytes(uc.mem_read(D, REGION)))

def main():
    global rng
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 2000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    # sun_shadow_lispsm_fit, sun_shadow_body_nearest, f_807350e0, f_834a6160
    cover([(FIT, 1245), (0x80734f60, 90), (0x807350e0, 131), (0x834a6160, 58)])
    with open(sys.argv[1], 'wb') as out:
        out.write(struct.pack('<I', n))
        for _ in range(n): out.write(case())
    report()

if __name__ == '__main__':
    main()
