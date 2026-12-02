# Runs 0: screen_space_shadow_view_update 0x8034eff0 whole and 1: the size block of screen_space_shadow_dispatch
# (0x8065eea4..0x8065ef04) under unicorn. The block's alignment (virtual +0x28) is the image's ubo_alignment_get; the
# pool's flags (NVN, through g_84cad820) are the case's; the flush (g_84d67390) is logged. No case has a null CPU address
# (the engine writes through it).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/screen_space_shadow/emu.py <cases.bin> [n] [seed]
# File: u32 n, u64 base, u32 size; per case: u32 op, u32 width, u32 height, u32 pool flags, arena before, u32 flushes,
# u64 x 3 each, the size block (0x24 bytes), arena after.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
OWN = [(0x8034eff0, 0x8034f430), (0x8065eea4, 0x8065ef04)]
for lo, hi in OWN:
    for a in range(lo, hi, 4):
        v = struct.unpack_from('<I', img, a - B)[0]
        if v in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
        if v == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
A0, STK, END = 0x10000000, 0x20000000, 0x30000000
OBJ, CAM, DIR, LAY, MEMB, MBLK, POOL, DATA, SIZE = A0, A0 + 0x400, A0 + 0x700, A0 + 0x720, A0 + 0x740, A0 + 0x780, A0 + 0x800, A0 + 0x2000, 0x4000
VT, GETF, FLUSH = END + 0x400, END + 0x100, END + 0x110
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
log, st = [], {}
x = lambda i: uc.reg_read(UC_ARM64_REG_X0 + i)
gf = struct.unpack_from('<Q', img, 0x84cad820 - B)[0]
struct.pack_into('<Q', img, gf - B, GETF); struct.pack_into('<Q', img, 0x84d67390 - B, FLUSH)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff); uc.mem_write(B, bytes(img))
uc.mem_map(A0, SIZE); uc.mem_map(STK, 0x10000); uc.mem_map(END, 0x1000)
for a in (GETF, FLUSH): uc.mem_write(a, struct.pack('<I', 0xd65f03c0))
uc.mem_write(VT + 0x28, struct.pack('<Q', 0x8002a580))
uc.hook_add(UC_HOOK_CODE, lambda u, a, s, d: uc.reg_write(UC_ARM64_REG_X0, st['flags']), begin=GETF, end=GETF)
uc.hook_add(UC_HOOK_CODE, lambda u, a, s, d: log.append((x(0), x(1), x(2))), begin=FLUSH, end=FLUSH)
seen = set()
for lo, hi in OWN: uc.hook_add(UC_HOOK_BLOCK, lambda u, a, s, d: seen.update(range(a, a + s, 4)), begin=lo, end=hi - 1)
out = open(sys.argv[1], 'wb')
n = int(sys.argv[2]) if len(sys.argv) > 2 else 3000
rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
out.write(struct.pack('<IQI', n, A0, SIZE))
for c in range(n):
    m = bytearray(rng.randbytes(SIZE))
    put = lambda a, v, k=4: m.__setitem__(slice(a - A0, a - A0 + k), (v & ((1 << 8 * k) - 1)).to_bytes(k, 'little'))
    def f(a, *v): struct.pack_into('<%df' % len(v), m, a - A0, *v)
    u = lambda k, lo=-1, hi=1: [rng.uniform(lo, hi) for _ in range(k)]
    op = rng.choice([0, 0, 0, 1])
    put(OBJ + 0x318, rng.getrandbits(8) | (rng.random() < .9), 1); put(OBJ + 0x320, rng.choice([1, 8, 16, 64]))
    f(OBJ + 0x31c, *u(1, 0, .1)); f(OBJ + 0x324, *u(2)); f(OBJ + 0x32c, *u(1, 0, 200)); f(OBJ + 0x330, *u(1, 0, 5000)); f(OBJ + 0x308, *u(4, -3, 3))
    f(CAM + 0xa8, *u(12)); f(DIR, *u(3)); f(CAM + 0x148, *u(16, -2, 2)); near, far = rng.uniform(.01, 5), rng.uniform(10, 25000)
    f(CAM + 0x1c8, near, far); f(CAM + 0x1e8, *u(2))
    k = rng.randrange(6)
    if k == 0: f(CAM + 0x178, 0., 0., 0., 0.)                              # (the light's w is 0: no perspective row)
    if k == 1: f(CAM + 0x178, 0., 0., rng.choice([-1, 1]) * rng.choice([1e-7, 3e-7, 1e-6]), 0.)   # (and nearly 0)
    if k == 2: f(CAM + 0x178, 0., 0., -1., 0.)
    put(OBJ + 0x280, VT, 8); put(OBJ + 0x290, LAY, 8); put(LAY, MEMB, 8); put(MEMB + 4, 4 * rng.randrange(0x40))
    size, cnt, copies = rng.choice([0x44, 0x80, 0x180]), rng.choice([1, 1, 2]), rng.randrange(2) << 4 | rng.randrange(16)
    put(OBJ + 0x2c0, size); put(OBJ + 0x2c8, cnt, 2); put(OBJ + 0x2ca, copies, 1)
    off = rng.choice([0, 0x40, 0x100, 0x110]); put(OBJ + 0x2a0, off, 8); put(OBJ + 0x2b0, rng.choice([0, POOL, POOL]), 8)
    put(OBJ + 0x2b8, MBLK, 8); put(MBLK + 0x10, POOL, 8); put(POOL + 0x100, DATA, 8)
    st['flags'] = rng.choice([0, 4, 0xff, 0xfb, 2]); w, h = rng.randrange(1, 4000), rng.randrange(1, 3000)
    uc.mem_write(A0, bytes(m)); uc.mem_write(STK, rng.randbytes(0x10000)); del log[:]
    size_block = bytes(0x24)
    if op == 0:
        for r, v in ((UC_ARM64_REG_X30, END), (UC_ARM64_REG_SP, STK + 0xf000), (UC_ARM64_REG_X0, OBJ), (UC_ARM64_REG_X1, DIR), (UC_ARM64_REG_X2, CAM)): uc.reg_write(r, v)
        uc.emu_start(0x8034eff0, END, count=100000); assert uc.reg_read(UC_ARM64_REG_PC) == END
    else:
        for r, v in ((UC_ARM64_REG_SP, STK + 0x8000), (UC_ARM64_REG_X29, STK + 0x9000), (UC_ARM64_REG_X20, OBJ), (UC_ARM64_REG_X23, w), (UC_ARM64_REG_X24, h)): uc.reg_write(r, v)
        uc.emu_start(0x8065eea4, 0x8065ef04, count=100); assert uc.reg_read(UC_ARM64_REG_PC) == 0x8065ef04 and x(1) == STK + 0x8010 and x(2) == 0x30
        size_block = bytes(uc.mem_read(STK + 0x8010, 0x24))
    out.write(struct.pack('<4I', op, w, h, st['flags']) + bytes(m) + struct.pack('<I', len(log)) + b''.join(struct.pack('<3Q', *e) for e in log) + size_block + bytes(uc.mem_read(A0, SIZE)))
out.close()
tot = {a for lo, hi in OWN for a in range(lo, hi, 4) if struct.unpack_from('<I', img, a - B)[0]}
print('coverage: %d / %d' % (len(tot & seen), len(tot)), file=sys.stderr)
print('unreached: ' + ' '.join('%x' % a for a in sorted(tot - seen)), file=sys.stderr)
