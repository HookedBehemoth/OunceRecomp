# job_calc_runner's view start 0x8009a514..0x8009a658 (the view mask V+0x3b2c, the primary view) under unicorn.
# Logging stubs: a work item's own vfunc +0x28, the two the engine compares (0x800adc20, 0x800994b0); 0x836122b0 is run.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/view_begin/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: i32 views, i32 items, 4 views x (u32 slot, u32 flags, i32 priority, u32 flags8e9), 6 x u32 item
# own, u32 mask, u32 primary, u32 unk3208; after: u32 mask, u32 primary, u32 gather count, 4 x u32 view flags, u32 log
# length, log (u32 item, u32 view).
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B, DATA, STK, STUB = 0x80000000, 0x10000000, 0x20000000, 0x30000000
START, STOP = 0x8009a514, 0x8009a658
V, VIEWS, RECS, ITEMS, OBJ, VT = (DATA + o for o in (0, 0x4000, 0x1a000, 0x1f000, 0x1f100, 0x1f200))
NONE, KNOWN = 0x836122b0, (0x800adc20, 0x800994b0)
img = open('work/re/oot/export/image.bin', 'rb').read()
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff); uc.mem_write(B, img)
uc.mem_map(DATA, 0x20000); uc.mem_map(STK, 0x10000); uc.mem_map(STUB, 0x1000)
def wr(a, v, n): uc.mem_write(a, (v & ((1 << 8 * n) - 1)).to_bytes(n, 'little'))
def rd(a, n): return int.from_bytes(uc.mem_read(a, n), 'little')
log = []
def on_item(u, a, s, d):
    log.append(((u.reg_read(UC_ARM64_REG_X0) - OBJ) // 8, (u.reg_read(UC_ARM64_REG_X1) - VIEWS) // 0x5548))
    # (a call clobbers the caller-saved registers)
    for r in range(1, 18): u.reg_write(UC_ARM64_REG_X0 + r, 0xdead0000dead0000 + r)
    u.reg_write(UC_ARM64_REG_PC, u.reg_read(UC_ARM64_REG_X30))
for a in (STUB,) + KNOWN: uc.hook_add(UC_HOOK_CODE, on_item, begin=a, end=a)
cover = set(range(START, STOP, 4)) | {0x8009b5f4, 0x8009b5f8}
seen = set()
uc.hook_add(UC_HOOK_CODE, lambda u, a, s, d: seen.add(a), begin=START, end=0x8009b600)
out = open(sys.argv[1], 'wb')
n = int(sys.argv[2]) if len(sys.argv) > 2 else 3000
rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
out.write(struct.pack('<I', n))
for c in range(n):
    uc.mem_write(DATA, rng.randbytes(0x20000))
    nv, ni = rng.randint(0, 4), rng.randint(0, 6)
    wr(V + 0x130, nv, 4); wr(V + 0x138, VIEWS, 8); wr(V + 0x170, ni, 4); wr(V + 0x178, ITEMS, 8)
    views = []
    for k in range(4):
        slot = rng.choice((k, k, rng.randint(0, 5), rng.getrandbits(8)))
        fl = rng.getrandbits(16) & ~5 | rng.choice((0, 1, 1, 1)) | rng.choice((0, 0, 4))
        pr = rng.choice((0, 1, 5, -3, rng.randint(-100, 100), 0x7fffffff, -0x80000000, rng.getrandbits(32) - 0x80000000))
        fe = rng.getrandbits(8) & ~1 | (rng.random() < 0.2)
        views.append((slot, fl, pr, fe))
        e, r = VIEWS + 0x5548 * k, RECS + 0x1000 * k
        wr(e + 8, slot, 1); wr(e + 0x54dc, fl, 2); wr(e + 0x5f0, r, 8); wr(r + 0x94, pr, 4); wr(r + 0x8e9, fe, 1)
    own = []
    fns = (NONE, STUB) + KNOWN
    for t, fn in enumerate(fns): wr(VT + 0x100 * t + 0x28, fn, 8)
    for k in range(6):
        t = rng.randrange(4)
        own.append(int(t != 0))
        wr(ITEMS + 8 * k, OBJ + 8 * k, 8); wr(OBJ + 8 * k, VT + 0x100 * t, 8)
    mask, prim = rng.choice((0, 0, rng.getrandbits(32))), rng.choice((0xff, 0xff, rng.randint(0, 5), 0xfe))
    unk = rng.getrandbits(32)
    wr(V + 0x3b2c, mask, 4); wr(V + 0x3b3b, prim, 1); wr(V + 0x3208, unk, 4)
    log.clear()
    uc.reg_write(UC_ARM64_REG_X25, V); uc.reg_write(UC_ARM64_REG_X19, V + 0x3000); uc.reg_write(UC_ARM64_REG_X27, 1)
    uc.reg_write(UC_ARM64_REG_X26, 0x1234); uc.reg_write(UC_ARM64_REG_X29, STK + 0x9000); uc.reg_write(UC_ARM64_REG_SP, STK + 0x8000)
    uc.emu_start(START, STOP, count=100000)
    assert uc.reg_read(UC_ARM64_REG_PC) == STOP, hex(uc.reg_read(UC_ARM64_REG_PC))
    out.write(struct.pack('<ii', nv, ni))
    for v in views: out.write(struct.pack('<IIiI', *v))
    out.write(struct.pack('<6I', *own) + struct.pack('<III', mask, prim, unk))
    out.write(struct.pack('<III', rd(V + 0x3b2c, 4), rd(V + 0x3b3b, 1), rd(V + 0x32a2, 1)))
    for k in range(4): out.write(struct.pack('<I', rd(VIEWS + 0x5548 * k + 0x54dc, 2)))
    out.write(struct.pack('<I', len(log)) + b''.join(struct.pack('<II', *e) for e in log))
print('coverage: %d / %d' % (len(seen & cover), len(cover)), file=sys.stderr)
miss = sorted(cover - seen)
if miss: print('unreached:', ' '.join(hex(a) for a in miss[:40]), file=sys.stderr)
