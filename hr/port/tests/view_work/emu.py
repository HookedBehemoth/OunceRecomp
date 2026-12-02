# Runs job_scheduler's view work loop 0x80081140..0x80081210 with the view block's clock write 0x80082c60..0x80082d28
# under unicorn and writes the cases for host_libs.cpp. Logging stubs: a work item's own vfunc +0x38, YieldThread, the
# last step (0x80082bf8 on, with [L+0x32f0]). Usage (repository root): work/venv/bin/python -I hr/port/tests/view_work/emu.py <cases.bin> [n]
# [seed]. File: u32 n; per case: i32 views, items; u32 claim limit, object, frame; 8 x u32 clocks; 3 views (u32 slot,
# flags, member 3 offset, member 15 offset, ), 5 x u32 claims, 8 x u32 item own, u32 log length, log (u32 id, u32 a, u32 b), 5 x u32 claims after, 3 x 0x200 bytes of the copies after.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
def q(a): return struct.unpack_from('<Q', img, a - B)[0]
YIELD, LAST = 0x83c62df0, 0x80082bf8
struct.pack_into('<I', img, YIELD - B, 0xd65f03c0)
struct.pack_into('<I', img, LAST - B, 0x14000000 | (((0x800811cc - LAST) >> 2) & 0x3ffffff))
DATA, STK, STUB, END = 0x10000000, 0x20000000, 0x30000000, 0x80081210
L, E, CAM, LAY, CPY, CLAIM, ITEMS, IVT, BVT, FRAME = (DATA + o for o in (0, 0x4000, 0x14000, 0x16000, 0x17000, 0x18000, 0x18100, 0x18400, 0x18800, 0x18900))
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff); uc.mem_write(B, bytes(img))
uc.mem_map(DATA, 0x20000); uc.mem_map(STK, 0x10000); uc.mem_map(STUB, 0x1000)
def wr(a, v, n): uc.mem_write(a, (v & ((1 << 8 * n) - 1)).to_bytes(n, 'little'))
def rd(a, n): return int.from_bytes(uc.mem_read(a, n), 'little')
for k in range(3): wr(STUB + 4 * k, 0xd65f03c0, 4)
NOP = q(0x84cb5e40)
log = []
def view(a): return (a - E) // 0x5548
def item(u, a, s, d):
    log.append((0, (u.reg_read(UC_ARM64_REG_X0) - ITEMS - 0x40) // 0x10, view(u.reg_read(UC_ARM64_REG_X1))))
def yld(u, a, s, d): log.append((1, 0, 0))
def last(u, a, s, d): log.append((2, view(u.reg_read(UC_ARM64_REG_X22)), 0))
uc.hook_add(UC_HOOK_CODE, item, begin=STUB, end=STUB)
uc.hook_add(UC_HOOK_CODE, yld, begin=YIELD, end=YIELD)
uc.hook_add(UC_HOOK_CODE, last, begin=LAST, end=LAST)
seen = set()
for lo, hi in ((0x80081140, 0x80081210), (0x80082be4, 0x80082bf8), (0x80082c60, 0x80082d2c)):
    uc.hook_add(UC_HOOK_BLOCK, lambda u, a, s, d: seen.update(range(a, a + s, 4)), begin=lo, end=hi - 1)
out = open(sys.argv[1], 'wb')
n = int(sys.argv[2]) if len(sys.argv) > 2 else 3000
rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
out.write(struct.pack('<I', n))
for c in range(n):
    uc.mem_write(DATA, bytes(0x19000))
    nv, ni, lim, obj, frame = rng.randrange(4), rng.choice([0, 1, 3, 8]), rng.choice([0, 1, 3, 5]), rng.choice([0, 1]), rng.getrandbits(32)
    clocks = [struct.unpack('<I', struct.pack('<f', rng.choice([1.0, 60.0, rng.uniform(0.1, 5000)]) if k % 2 == 0 else rng.uniform(0, 5000)))[0] for k in range(8)]
    wr(L + 0x130, nv, 4); wr(L + 0x138, E, 8); wr(L + 0x170, ni, 4); wr(L + 0x178, ITEMS, 8); wr(L + 0x32f0, obj, 8)
    wr(L + 0x3c40, lim, 4); wr(L + 0x3c48, CLAIM, 8); wr(0x84e9fc78, FRAME, 8); wr(FRAME + 0xc, frame, 4)
    for k in range(8): wr(L + 0x3bd8 + 4 * k, clocks[k], 4)
    views = []
    for v in range(3):
        sl, fl, o3, o15 = rng.choice([0, 1, 2, 4, 200]), rng.getrandbits(16) | rng.choice([0, 1, 1]), 8 * rng.randrange(30), 8 * rng.randrange(32, 60)
        views.append((sl, fl, o3, o15))
        wr(E + 0x5548 * v + 8, sl, 1); wr(E + 0x5548 * v + 0x18, CAM + 0x480 * v, 8); wr(E + 0x5548 * v + 0x54dc, fl, 2)
        b = CAM + 0x480 * v + 0x3e0
        wr(b, BVT, 8); wr(b + 0x10, LAY + 0x200 * v, 8); wr(b + 0x18, CPY + 0x200 * v, 8)
        wr(LAY + 0x200 * v, LAY + 0x200 * v + 0x40, 8); wr(LAY + 0x200 * v + 0x40 + 0x28, o3, 4); wr(LAY + 0x200 * v + 0x40 + 0xb8, o15, 4)
    wr(BVT + 0x28, STUB + 4, 8)
    claims = [rng.choice([0, 0, 0, 1, 2, 5, 9, 10, 11]) for _ in range(5)]
    for k in range(5): wr(CLAIM + 8 * k + 4, claims[k], 4)
    own = [rng.choice([0, 1, 1]) for _ in range(8)]
    for k in range(8):
        wr(ITEMS + 8 * k, ITEMS + 0x40 + 0x10 * k, 8); wr(ITEMS + 0x40 + 0x10 * k, IVT + 0x40 * k, 8); wr(IVT + 0x40 * k + 0x38, STUB if own[k] else NOP, 8)
    del log[:]
    uc.reg_write(UC_ARM64_REG_X28, L); uc.reg_write(UC_ARM64_REG_SP, STK + 0x8000)
    uc.emu_start(0x80081140, END, count=100000)
    assert uc.reg_read(UC_ARM64_REG_PC) == END
    out.write(struct.pack('<2i3I8I', nv, ni, lim, obj, frame, *clocks))
    for v in views: out.write(struct.pack('<4I', *v))
    out.write(struct.pack('<5I8I', *claims, *own))
    out.write(struct.pack('<I', len(log)) + b''.join(struct.pack('<3I', *e) for e in log))
    out.write(b''.join(struct.pack('<I', rd(CLAIM + 8 * k + 4, 4)) for k in range(5)) + bytes(uc.mem_read(CPY, 0x600)))
out.close()
tot = {a for lo, hi in ((0x80081140, 0x800811fc), (0x80081200, 0x80081210), (0x80082be4, 0x80082bf8), (0x80082c60, 0x80082d2c)) for a in range(lo, hi, 4)}
print('coverage: %d / %d' % (len(tot & seen), len(tot)), file=sys.stderr)
print('unreached: ' + ' '.join('%x' % a for a in sorted(tot - seen)), file=sys.stderr)
