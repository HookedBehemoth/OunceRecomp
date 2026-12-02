# Runs shape_draw_state_set 0x8044de80 whole under unicorn (memset and the local object's init 0x802a2bf0: return only;
# the handle release 0x83608e40 logs) and writes the cases for host_libs.cpp.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/shape_draw_state/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 x 9 (owner kind, byte 6, byte 7, programs, kind word, 158, 15a, handle, name hash), u8 x 2
# (mode, mesh kind before), 23 x (u64 program, u64 object); after: u8 x 2, u32 handle, u32 released, 23 x u32 keys.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
LO, HI = 0x8044de80, 0x8044e010
for a in range(LO, HI, 4):
    v = struct.unpack_from('<I', img, a - B)[0]
    if v == 0xd503237f: struct.pack_into('<I', img, a - B, 0xd503201f)
    if v == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
for a in (0x83c62360, 0x802a2bf0, 0x83608e40): struct.pack_into('<I', img, a - B, 0xd65f03c0)
DATA, STK, END = 0x10000000, 0x20000000, 0x30000000
SR, MAT, PROG0, OWNER, BYTES, PTAB, MPROG, HOLD = (DATA + o for o in (0, 0x1000, 0x2000, 0x3000, 0x3100, 0x3200, 0x3300, 0x3600))
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff); uc.mem_write(B, bytes(img))
uc.mem_map(DATA, 0x4000); uc.mem_map(STK, 0x10000); uc.mem_map(END, 0x1000)
def wr(a, v, n): uc.mem_write(a, (v & ((1 << 8 * n) - 1)).to_bytes(n, 'little'))
def rd(a, n): return int.from_bytes(uc.mem_read(a, n), 'little')
released = []
def rel(u, a, s, d):
    assert u.reg_read(UC_ARM64_REG_X1) == SR + 0x6a8
    released.append(rd(SR + 0x6a8, 4))
uc.hook_add(UC_HOOK_CODE, rel, begin=0x83608e40, end=0x83608e40)
seen = set()
uc.hook_add(UC_HOOK_BLOCK, lambda u, a, s, d: seen.update(range(a, a + s, 4)), begin=LO, end=HI - 1)
out = open(sys.argv[1], 'wb')
n = int(sys.argv[2]) if len(sys.argv) > 2 else 4000
rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
out.write(struct.pack('<I', n))
for c in range(n):
    uc.mem_write(DATA, bytes(0x4000))
    owner, b6, b7 = rng.choice([0, 1, 1, 1]), rng.choice([0xff, 0, 5]), rng.choice([0xff, 0, 5])
    np, kind = rng.choice([0, 1, 2, -1]), rng.choice([0, 1, 2, 3, 4, rng.getrandbits(32)])
    u158, u15a = rng.choice([1, 9, rng.getrandbits(8)]), rng.choice([1, 5, rng.getrandbits(8)])
    h, nh = rng.choice([0xffffffff, 0, rng.getrandbits(32)]), rng.getrandbits(32)
    gm, mk = rng.getrandbits(8), rng.randrange(4)
    slots = [(rng.choice([0, PROG0]) if k == 0 else rng.choice([0, 1, rng.getrandbits(64)]), rng.choice([0, rng.getrandbits(48), rng.getrandbits(64)])) for k in range(23)]
    for k, (p, o) in enumerate(slots): wr(SR + 0x40 * k + 0x18, p, 8); wr(SR + 0x40 * k + 0x20, o, 8)
    wr(PROG0 + 0x28, OWNER if owner else 0, 8); wr(OWNER + 0xb8, BYTES, 8); wr(BYTES + 6, b6, 1); wr(BYTES + 7, b7, 1)
    wr(MAT + 0x20, np, 4); wr(MAT + 0x28, PTAB, 8); wr(PTAB, MPROG, 8); wr(MPROG + 0x22c, kind, 4); wr(MAT + 0x158, u158, 1); wr(MAT + 0x15a, u15a, 1)
    wr(SR + 0x69e, gm, 1); wr(SR + 0x69f, mk, 1); wr(SR + 0x6a8, h, 4); wr(SR + 0x6b0, nh, 4)
    released.clear()
    uc.reg_write(UC_ARM64_REG_X0, SR); uc.reg_write(UC_ARM64_REG_X1, MAT); uc.reg_write(UC_ARM64_REG_X30, END); uc.reg_write(UC_ARM64_REG_SP, STK + 0x8000)
    uc.emu_start(LO, END, count=10000)
    assert uc.reg_read(UC_ARM64_REG_PC) == END
    out.write(struct.pack('<3Ii5I2B', owner, b6, b7, np, kind, u158, u15a, h, nh, gm, mk))
    for s in slots: out.write(struct.pack('<2Q', *s))
    out.write(bytes([rd(SR + 0x69e, 1), rd(SR + 0x69f, 1)]) + struct.pack('<2I', rd(SR + 0x6a8, 4), len(released)))
    for k in range(23): out.write(struct.pack('<I', rd(SR + 0x40 * k + 0x38, 4)))
out.close()
print('coverage: %d / %d' % (len(seen), (HI - LO) // 4), file=sys.stderr)
