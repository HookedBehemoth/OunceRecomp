# Runs the engine's view block member copies under unicorn: ubo_block_member_copy 0x80355380 (kind 0), the clock part of
# ubo_view_pool_write 0x80354af4 / 0x80354f0c (kind 1) and of ubo_view_camera_write 0x806dc9c4 (kind 2). Stubbed and
# logged: libc_memcpy (0x83c62370). A block's alignment function is ubo_alignment_get or a stub that returns the case's
# value; now and then the stub also sets the block's slot to ubo_alignment_get (the code looks at it again).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/view_member_copy/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 kind; i32 first, last, dst first; u32 src copy; i32 src element; u32 dst copy; i32 dst element;
# i32 view count; u32 view; three blocks (view 0, 1, 2): u64 base, u64 offset, u32 size, u32 alignment (0: the default),
# u32 elements, u32 copies, u32 has memory (0 none, 1 a block without pool, 2 whole), u32 layout; then the two layouts (8
# members: u32 count, offset, words each); then u32 copies made and per copy u64 dst, src, size.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for a in range(0x80355380, 0x80355644, 4):
    if struct.unpack_from('<I', img, a - B)[0] in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
MEMCPY = 0x83c62370
struct.pack_into('<I', img, MEMCPY - B, 0xd65f03c0)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
D, STK, END, STUB = 0x10000000, 0x20000000, 0x30000000, 0x30001000
uc.mem_map(D, 0x10000); uc.mem_map(STK, 0x10000); uc.mem_map(END, 0x2000)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0))
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
ARR, VIEWS, VT, VT_DEF, MEM, POOL, LAY = D, D + 0x1000, D + 0x2000, D + 0x2100, D + 0x3000, D + 0x4000, D + 0x5000
UBO = 0x8002a580
copies, aligns, flip = [], {}, False
X = [UC_ARM64_REG_X0 + i for i in range(29)]
def on_copy(u, a, s, d): copies.append(tuple(u.reg_read(X[i]) for i in range(3)))
def on_align(u, a, s, d):
    b = u.reg_read(X[0])
    if flip:
        u.mem_write(b, struct.pack('<Q', VT_DEF))
        u.reg_write(X[0], 0x100)
    else: u.reg_write(X[0], aligns[b])
uc.hook_add(UC_HOOK_CODE, on_copy, begin=MEMCPY, end=MEMCPY)
uc.hook_add(UC_HOOK_CODE, on_align, begin=STUB, end=STUB)
RANGES = ((0x80355380, 0x80355644), (0x80354af4, 0x80354b24), (0x80354f0c, 0x80354f44), (0x806dc9c4, 0x806dcac8),
          (0x806dd4b8, 0x806dd4c0), (0x806dd860, 0x806dd8e0), (0x806ddb60, 0x806ddbac))
seen = set()
def block(u, a, size, d):
    for x in range(a, a + size, 4):
        if any(lo <= x < hi for lo, hi in RANGES): seen.add(x)
uc.hook_add(UC_HOOK_BLOCK, block)

def main():
    global flip
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 20000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    uc.mem_write(VT + 0x28, struct.pack('<Q', STUB)); uc.mem_write(VT_DEF + 0x28, struct.pack('<Q', UBO))
    for _ in range(n):
        kind = rng.choice([0, 0, 1, 2])
        flip = rng.random() < 0.1
        NEG = 0xffffffff
        first, last, dfirst = rng.randrange(8), rng.randrange(8), rng.randrange(8)
        scopy, dcopy = (rng.choice([NEG, 0, 1, 2, rng.getrandbits(32)]) for _ in range(2))
        sel, del_ = rng.choice([0, 1, 5, NEG, rng.getrandbits(31)]), rng.choice([NEG, NEG, 0, 2, rng.getrandbits(31)])
        count, view = rng.choice([1, 2, 3, 3]), rng.choice([0, 1, 2, 2, 3, NEG]) if kind < 2 else rng.choice([0, 1, 2])
        aligns.clear(); copies.clear()
        blocks = []
        for i in range(3):
            base, off = rng.choice([0, rng.getrandbits(39)]) if rng.random() < 0.3 else rng.getrandbits(38) | 1, rng.choice([0, rng.getrandbits(24)])
            size, al = rng.getrandbits(14), rng.choice([0, 0, 1, 16, 64, 0x100, 0x1000])
            ele, cop = rng.choice([1, 1, 3, rng.getrandbits(16)]), rng.getrandbits(8)
            mem, lay = rng.choice([2, 2, 2, 2, 2, 0, 1]), rng.randrange(2)
            blocks.append((base, off, size, al, ele, cop, mem, lay))
            b = VIEWS + 0x480 * i + 0x3e0
            if al: aligns[b] = al
            uc.mem_write(b, bytes(0x88))
            uc.mem_write(b, struct.pack('<Q', VT if al else VT_DEF))
            uc.mem_write(b + 0x10, struct.pack('<Q', LAY + 8 * lay)); uc.mem_write(b + 0x20, struct.pack('<Q', off))
            uc.mem_write(b + 0x38, struct.pack('<Q', MEM + 0x40 * i if mem else 0))
            uc.mem_write(b + 0x40, struct.pack('<I', size)); uc.mem_write(b + 0x48, struct.pack('<HB', ele, cop))
            uc.mem_write(MEM + 0x40 * i + 0x10, struct.pack('<Q', POOL + 0x200 * i if mem == 2 else 0))
            uc.mem_write(POOL + 0x200 * i + 0x100, struct.pack('<Q', base))
        layouts = []
        for k in range(2):
            uc.mem_write(LAY + 8 * k, struct.pack('<Q', LAY + 0x100 + 0x100 * k))
            layouts.append([(rng.randrange(1, 20), rng.getrandbits(13), rng.randrange(1, 80)) for _ in range(8)])
            for j, (c, o, w) in enumerate(layouts[k]):
                uc.mem_write(LAY + 0x100 + 0x100 * k + 12 * j, struct.pack('<IIHH', c, o, w, rng.getrandbits(16)))
        uc.mem_write(ARR + 0x10, struct.pack('<iIQ', count, 0, VIEWS))
        sp = STK + 0x8000
        uc.reg_write(UC_ARM64_REG_SP, sp); uc.reg_write(UC_ARM64_REG_X29, sp + 0x400); uc.reg_write(UC_ARM64_REG_LR, END)
        uc.ctl_flush_tb()
        B0 = VIEWS + 0x3e0
        if kind == 0:
            for i, v in enumerate((B0, B0 + 0x480, first, last, dfirst, rng.getrandbits(31), scopy, sel)): uc.reg_write(X[i], v)
            uc.mem_write(sp, struct.pack('<IIII', dcopy, 0, del_, 0))
            uc.emu_start(0x80355380, END, count=10000)
            end = END
        elif kind == 1:
            uc.reg_write(X[0], ARR); uc.reg_write(X[1], view)
            uc.emu_start(0x80354af4, 0x80354b24, count=100)
            end = 0x80354f44 if view else 0x80354ff4
            uc.emu_start(0x80354f0c, end, count=10000)
        else:
            uc.reg_write(X[23], view); uc.reg_write(X[27], ARR); uc.reg_write(X[28], VIEWS + 0x480 * view)
            uc.reg_write(X[11], UBO); uc.mem_write(sp + 0x70, struct.pack('<Q', B0 + 0x480 * view))
            end = 0x806dcac8 if view else 0x806dced0
            uc.emu_start(0x806dc9c4, end, count=10000)
        assert uc.reg_read(UC_ARM64_REG_PC) == end
        out.write(struct.pack('<10I', kind, first, last, dfirst, scopy, sel, dcopy, del_, count, view))
        for base, off, size, al, ele, cop, mem, lay in blocks:
            # (the stub's second answer, in the flip cases, is the default's: both 0x100)
            out.write(struct.pack('<QQ6I', base, off, size, 0x100 if flip and al else al, ele, cop, mem, lay))
        for l in layouts:
            for m in l: out.write(struct.pack('<3I', *m))
        out.write(struct.pack('<I', len(copies)))
        for c in copies: out.write(struct.pack('<3Q', *c))
    out.close()
    total = [x for lo, hi in RANGES for x in range(lo, hi, 4)]
    print('coverage: %d / %d' % (sum(x in seen for x in total), len(total)), file=sys.stderr)
    print('unreached: ' + ' '.join('%x' % x for x in total if x not in seen), file=sys.stderr)

main()
