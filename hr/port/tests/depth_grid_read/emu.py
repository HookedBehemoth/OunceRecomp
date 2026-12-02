# DepthBufferEx's depth grid read back, report_reader_a 0x80365f00, under unicorn on random objects.
# Logging stubs: the blocks' alignment (slot +0x28, not logged), slot +0x40 (unless the image's 0x834bc140),
# nvnMemoryPoolGetFlags (not logged) and nvnMemoryPoolInvalidateMappedRange. memcpy is done by the hook.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/depth_grid_read/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: the region's 0x14000 bytes before, the same after; u32 log length, entries of 4 u64: id,
# block or pool, argument, argument.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B, D, SIZE, STK, END, STUB = 0x80000000, 0x10000000, 0x14000, 0x20000000, 0x30000000, 0x31000000
FN, FN_END, MEMCPY, NONE = 0x80365f00, 0x803665fc, 0x83c62370, 0x834bc140
DBX, SAMPLES, VT, LAYOUT, MEMBER, POOLS, DATA0, DATA1 = 0x0, 0x4000, 0x7000, 0x7200, 0x7240, 0x7300, 0x8000, 0xd000
S_ALIGN, S_READ, S_FLAGS, S_INV = (STUB + 0x10 * k for k in range(4))

img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
PAC = {0xd503237f: 0xd503201f, 0xd503233f: 0xd503201f, 0xd50323ff: 0xd503201f, 0xd50323bf: 0xd503201f,
       0xd65f0fff: 0xd65f03c0, 0xd65f0bff: 0xd65f03c0}
for a in range(FN, FN_END, 4):
    w = struct.unpack_from('<I', img, a - B)[0]
    if w in PAC: struct.pack_into('<I', img, a - B, PAC[w])
    if w == 0xd71f087f: struct.pack_into('<I', img, a - B, 0xd61f0060)   # braa x3 -> br x3
pget = struct.unpack_from('<Q', img, 0x84cad820 - B)[0]
struct.pack_into('<Q', img, pget - B, S_FLAGS)
struct.pack_into('<Q', img, 0x84d67398 - B, S_INV)
struct.pack_into('<Q', img, 0x84cb4fb0 - B, NONE)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
for base, size in ((D, SIZE), (STK, 0x10000), (END, 0x1000), (STUB, 0x1000)): uc.mem_map(base, size)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
st = {}
def x(i): return uc.reg_read(UC_ARM64_REG_X0 + i)
def rd(a, f): return struct.unpack('<' + f, bytes(uc.mem_read(a, struct.calcsize('<' + f))))[0]
def on_stub(uc, a, sz, ud):
    if a == S_ALIGN: uc.reg_write(UC_ARM64_REG_X0, rd(x(0) + 0x88, 'I'))
    elif a == S_FLAGS: uc.reg_write(UC_ARM64_REG_X0, rd(x(0) + 0x108, 'I') & 0x0fffffff)
    elif a == S_READ: st['log'].append((1, x(0), x(1) & 0xffffffff, 0))
    elif a == S_INV: st['log'].append((2, x(0), x(1), x(2)))
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
uc.hook_add(UC_HOOK_CODE, on_stub, begin=STUB, end=STUB + 0xfff)
def on_memcpy(uc, a, sz, ud):
    uc.mem_write(x(0), bytes(uc.mem_read(x(1), x(2))))
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
uc.hook_add(UC_HOOK_CODE, on_memcpy, begin=MEMCPY, end=MEMCPY)
hits = set()
uc.hook_add(UC_HOOK_CODE, lambda uc, a, sz, ud: hits.add(a), begin=FN, end=FN_END - 1)

def make(rng):
    d = bytearray(rng.randbytes(SIZE))
    def q(o, v): struct.pack_into('<Q', d, o, v & (1 << 64) - 1)
    def w(o, v): struct.pack_into('<I', d, o, v & 0xffffffff)
    d[8] = rng.getrandbits(8) | (8 if rng.random() < 0.95 else 0)
    cur = rng.randrange(2)
    d[0x13] = cur
    frame = rng.choice((0, 1, 2, rng.getrandbits(32), rng.getrandbits(16)))
    w(0x18, frame)
    gx, gy = rng.choice(((32, 18), (0, 5), (5, 0), (1, 1), (3, 1), (2, 2), (rng.randint(1, 32), rng.randint(1, 19)), (-3, 2), (7, 1)))
    w(0x37bc, gx); w(0x37c0, gy)
    w(0x2cd0, rng.choice((0x260, 0x260, rng.randint(1, 0x260), 1, 0)))
    q(0x2cd8, D + SAMPLES)
    off = rng.choice((0, 0, 0x10, 0x40))
    for k in range(2):
        q(VT + 0x80 * k + 0x28, S_ALIGN)
        q(VT + 0x80 * k + 0x40, NONE if rng.random() < 0.5 else S_READ)
        b = 0x2bb0 + 0x90 * k
        q(b, D + VT + 0x80 * k)
        q(b + 0x10, D + LAYOUT + 0x20 * k)
        q(LAYOUT + 0x20 * k, D + MEMBER + 0x20 * k)
        w(MEMBER + 0x20 * k + 4, off)
        q(b + 0x18, D + (DATA0, DATA1)[k])
        q(b + 0x20, rng.getrandbits(rng.choice((12, 20, 40))))
        pool = POOLS + 0x180 * k
        q(b + 0x30, 0 if rng.random() < 0.15 else D + pool)
        f = rng.getrandbits(28)
        w(pool + 0x108, f | 4 if rng.random() < 0.6 else f & ~4)
        w(b + 0x40, rng.choice((0x3970, 0x4000, rng.getrandbits(16))))
        struct.pack_into('<H', d, b + 0x48, rng.choice((1, 1, 2, rng.getrandbits(8))))
        d[b + 0x4a] = rng.getrandbits(8)
        w(b + 0x88, rng.choice((0x20, 0x100, 0x1000)))
        own = frame - 1 if k == cur else frame - 2
        w((DATA0, DATA1)[k] + off + 0x1540, rng.choice((own, own, frame - 1, frame - 2, frame, rng.getrandbits(32))))
    return bytes(d)

out, n, seed = sys.argv[1], int(sys.argv[2]) if len(sys.argv) > 2 else 600, int(sys.argv[3]) if len(sys.argv) > 3 else 1
rng = random.Random(seed)
with open(out, 'wb') as fo:
    fo.write(struct.pack('<I', n))
    for c in range(n):
        d = make(rng)
        st['log'] = []
        uc.mem_write(D, d)
        uc.reg_write(UC_ARM64_REG_X0, D + DBX)
        uc.reg_write(UC_ARM64_REG_SP, STK + 0x8000); uc.reg_write(UC_ARM64_REG_X30, END)
        uc.emu_start(FN, END, count=1000000)
        assert uc.reg_read(UC_ARM64_REG_PC) == END, hex(uc.reg_read(UC_ARM64_REG_PC))
        fo.write(d + bytes(uc.mem_read(D, SIZE)) + struct.pack('<I', len(st['log'])))
        for e in st['log']: fo.write(struct.pack('<4Q', *e))
cover = set(range(FN, FN_END, 4))
print('coverage: %d / %d' % (len(hits & cover), len(cover)), file=sys.stderr)
miss = sorted(cover - hits)
if miss: print('unreached:', ' '.join(hex(a) for a in miss[:40]), file=sys.stderr)
