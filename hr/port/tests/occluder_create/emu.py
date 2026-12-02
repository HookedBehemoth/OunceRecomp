# Runs the occluder's creation 0x80dd7900 (with 0x80dd7c30, 0x80dd7c80, 0x80dd7ad0, 0x80dd7bb0, 0x80dd7880, 0x80dd7b40
# and the heap's new 0x8005ea70, 0x8005eb20) under unicorn. The heap is a bump allocator (its virtual +0x30), full at
# times for the buffers that allow it.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/occluder_create/emu.py <cases.bin> [n] [seed]
# File: u32 n, u64 base, u32 size; per case: s32 width, height, u32 has a debug heap, u32 fail mask, arena, u32 log length,
#       log (u64 heap, size, alignment), arena after.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *
B = 0x80000000
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
OWN = [(0x80dd7880, 0x80dd78f4), (0x80dd7900, 0x80dd7acc), (0x80dd7ad0, 0x80dd7b34), (0x80dd7b40, 0x80dd7bb0),
       (0x80dd7bb0, 0x80dd7c30), (0x80dd7c30, 0x80dd7c80), (0x80dd7c80, 0x80dd7d70), (0x80dd77d0, 0x80dd77dc)]
for lo, hi in OWN + [(0x8005ea70, 0x8005ebe0)]:
    for a in range(lo, hi, 4):
        v = struct.unpack_from('<I', img, a - B)[0]
        if v in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
        if v == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
A0, SIZE, STK, END = 0x10000000, 0x20000, 0x20000000, 0x30000000
OCC, POOL, HEAP, HEAP2, VT, MGR = A0, A0 + 0x800, END + 0x100, END + 0x110, END + 0x200, END + 0x300
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
x = lambda i: uc.reg_read(UC_ARM64_REG_X0 + i)
log, st = [], {}
def alloc():
    k = len(log); log.append((x(0), x(1), x(2)))
    if st['fail'] >> k & 1: uc.reg_write(UC_ARM64_REG_X0, 0); return
    p = st['p']; st['p'] = (p + x(1) + 15) & ~15; assert st['p'] < A0 + SIZE
    uc.reg_write(UC_ARM64_REG_X0, p)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff); uc.mem_write(B, bytes(img))
uc.mem_map(A0, SIZE); uc.mem_map(STK, 0x10000); uc.mem_map(END, 0x1000)
uc.mem_write(END + 0x400, struct.pack('<I', 0xd65f03c0)); uc.mem_write(VT + 0x30, struct.pack('<Q', END + 0x400))
for h in (HEAP, HEAP2): uc.mem_write(h, struct.pack('<Q', VT))
for g in (0x84c9dff0, 0x84e9f498):
    p = g if g == 0x84e9f498 else struct.unpack_from('<Q', img, g - B)[0]
    uc.mem_write(p, struct.pack('<Q', MGR))
uc.hook_add(UC_HOOK_CODE, lambda u, a, s, d: alloc(), begin=END + 0x400, end=END + 0x400)
seen = set()
for lo, hi in OWN: uc.hook_add(UC_HOOK_BLOCK, lambda u, a, s, d: seen.update(range(a, a + s, 4)), begin=lo, end=hi - 1)
out = open(sys.argv[1], 'wb')
n = int(sys.argv[2]) if len(sys.argv) > 2 else 400
rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
out.write(struct.pack('<IQI', n, A0, SIZE))
for c in range(n):
    w, h = (rng.choice([0, 1, 2, 3, 4, 7, 8, 9, 16, 17, 32, rng.randrange(1, 49)]) for _ in range(2))
    if w * h > 600: h = 600 // w
    dbg = rng.randrange(2)
    fail = rng.choice([0, 0, rng.getrandbits(9)]) & ~0b1100 if w and h else 0   # (the two grids have no check)
    m = rng.randbytes(SIZE)
    uc.mem_write(A0, m); uc.mem_write(STK, rng.randbytes(0x10000)); del log[:]; st.update(p=POOL, fail=fail)
    for r, v in ((UC_ARM64_REG_X30, END), (UC_ARM64_REG_SP, STK + 0xf000), (UC_ARM64_REG_X0, OCC), (UC_ARM64_REG_X1, w), (UC_ARM64_REG_X2, h),
                 (UC_ARM64_REG_X3, HEAP), (UC_ARM64_REG_X4, HEAP2 if dbg else 0)): uc.reg_write(r, v)
    uc.emu_start(0x80dd7900, END, count=400000); assert uc.reg_read(UC_ARM64_REG_PC) == END
    out.write(struct.pack('<iiII', w, h, dbg, fail) + m + struct.pack('<I', len(log)) + b''.join(struct.pack('<3Q', *e) for e in log) + bytes(uc.mem_read(A0, SIZE)))
out.close()
tot = {a for lo, hi in OWN for a in range(lo, hi, 4) if struct.unpack_from('<I', img, a - B)[0]}
print('coverage: %d / %d' % (len(tot & seen), len(tot)), file=sys.stderr)
print('unreached: ' + ' '.join('%x' % a for a in sorted(tot - seen)), file=sys.stderr)
