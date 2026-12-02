# Runs the engine's model_world_matrix_set_full 0x80828170 (with its ring writers f_80a3dfc0, f_835b2450 and the ring
# copies' refresh it inlines) under unicorn on random instances, and writes the cases with the engine's results for
# host_libs.cpp. The ring buffer's block size vfunc is the default or a stub; without a memory pool, or with one whose
# flags ask for flushes (logged).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/world_matrix/emu.py <cases.bin> [n] [seed]
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
img = bytearray(open(IMG, 'rb').read())
OBJ, STK, STUB = 0x100000, 0x400000, 0x500000
pw = lambda a, v: struct.pack_into('<Q', img, a - B, v)
K_ALIGN, K_FLAGS, K_FLUSH, STOP = STUB, STUB + 0x10, STUB + 0x20, STUB + 0x800
pw(0x84cad820, OBJ + 0xf00)
pw(0x84cb5a08, OBJ + 0xe00)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (max(len(img), 0x05000000) + 0xffff) & ~0xffff)
uc.mem_map(OBJ, 0x40000); uc.mem_map(STK, 0x10000); uc.mem_map(STUB, 0x1000)
uc.mem_write(B, bytes(img)); uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
w = lambda a, fmt, *v: uc.mem_write(a, struct.pack('<' + fmt, *v))
rd = lambda a, n: bytes(uc.mem_read(a, n))
I, CEN, MTX, OUT, SPH, SP0, RING, VT, TAB, DATA = [OBJ + 0x100 * i for i in range(9)] + [OBJ + 0x10000]
w(OBJ + 0xf00, 'Q', K_FLAGS); w(0x84d67390, 'Q', K_FLUSH)
w(OBJ + 0xe00, 'Q', OBJ + 0xe10); w(OBJ + 0xe10 + 0xa0, 'Q', OBJ + 0xec0); w(OBJ + 0xec0, 'Q', OBJ + 0x800)
reached, flushes = set(), []
LO, HI = 0x80828170, 0x80829558
uc.hook_add(UC_HOOK_CODE, lambda uc, a, sz, ud: reached.add(a), begin=LO, end=HI - 1)
pools = {'flags': 0}
MEMMOVE = 0x83c623f0
def stub(uc, a, sz, ud):
    x = lambda i: uc.reg_read(UC_ARM64_REG_X0 + i)
    if a == K_ALIGN: uc.reg_write(UC_ARM64_REG_X0, 0x100)
    elif a == K_FLAGS: uc.reg_write(UC_ARM64_REG_X0, pools['flags'])
    elif a == K_FLUSH: flushes.append((x(1), x(2)))
    elif a == MEMMOVE: uc.mem_write(x(0), rd(x(1), x(2)))
    else: return
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
for a in (K_ALIGN, K_FLAGS, K_FLUSH, MEMMOVE): uc.hook_add(UC_HOOK_CODE, stub, begin=a, end=a)
DEFAULT = struct.unpack_from('<Q', img, 0x84cb56e0 - B)[0]
BLOCK, SLOTS, SIZE = 0x200, 9, 0x180

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 10000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    f = lambda lo, hi: struct.unpack('<f', struct.pack('<f', rng.uniform(lo, hi)))[0]
    out.write(struct.pack('<I', n))
    off = 0
    sizes = [0x30, 4, 4, 4, 4, 0xc, 4, 0xc, 4, 4, 4, 4, 4, 4, 0x80]
    order = list(range(15)); random.Random(7).shuffle(order)
    at = {}
    for e in order: at[e] = off; off += (sizes[e] + 15) & ~15
    assert off <= SIZE, off
    for e in range(15): w(TAB + 0xc * e, 'III', 0, at[e], 0)
    out.write(struct.pack('<16I', *[at[e] for e in range(15)], 0))
    for _ in range(n):
        rows = [f(-5, 5) for _ in range(12)]
        scale = [rng.choice([1.0, f(0.1, 4), 2.0]) for _ in range(3)]
        rad, cen = f(0, 10), [f(-3, 3) for _ in range(3)]
        mtx = [f(-2, 2) for _ in range(12)] if rng.random() < 0.6 else [1.0, 0, 0, 0, 0, 1.0, 0, 0, 0, 0, 1.0, 0]
        keep = [f(-9, 9) for _ in range(4)]
        flags, count, index, arg = rng.getrandbits(16), rng.choice([1, 2, 3, 3]), rng.randrange(0, 3), rng.getrandbits(4)
        if rng.random() < 0.6: flags &= ~0x80
        dirty = rng.getrandbits(64) & rng.choice([0, 0xffffffffffffffff, rng.getrandbits(64)])
        ring = rng.getrandbits(12) << 4 | count << 2 | rng.randrange(0, count)
        world = rng.random() < 0.7
        pool = rng.random() < 0.5
        pools['flags'] = 4 if rng.random() < 0.8 else 0
        data = rng.randbytes(BLOCK * SLOTS)
        w(VT + 0x28, 'Q', DEFAULT if rng.random() < 0.8 else K_ALIGN)
        uc.mem_write(I, bytes(0xa0))
        w(I, 'Q', 0); w(I + 0x10, 'Q', RING); w(I + 0x20, 'Q', OUT if world else 0); w(I + 0x28, 'Q', SPH)
        w(I + 0x30, '12f', *rows); w(I + 0x60, '3f', *scale); w(I + 0x78, 'Q', dirty); w(I + 0x84, 'HHH', index, flags, ring); w(I + 0x90, 'Q', SP0)
        w(SPH, '4f', *keep); uc.mem_write(SP0, bytes(0x100)); uc.mem_write(OUT, bytes(0x30)); w(CEN, '3f', *cen); w(MTX, '12f', *mtx)
        w(RING, 'Q', VT); w(RING + 0x18, 'QQ', DATA, 0x0); w(RING + 0x30, 'Q', 0x1234 if pool else 0); w(RING + 0x40, 'I', SIZE); w(RING + 0x48, 'HB', 1, 0)
        uc.mem_write(DATA, data)
        flushes.clear()
        for i, v in enumerate((I, CEN, MTX, arg)): uc.reg_write(UC_ARM64_REG_X0 + i, v)
        uc.reg_write(UC_ARM64_REG_S0, struct.unpack('<I', struct.pack('<f', rad))[0])
        uc.reg_write(UC_ARM64_REG_SP, STK + 0x8000); uc.reg_write(UC_ARM64_REG_X30, STOP)
        uc.emu_start(LO, STOP, count=200000)
        assert uc.reg_read(UC_ARM64_REG_PC) == STOP
        out.write(struct.pack('<12f3ff3f12f4fHHHIQBB', *rows, *scale, rad, *cen, *mtx, *keep, flags, index, ring, arg, dirty, world, pool and pools['flags'] == 4) + data)
        out.write(rd(OUT, 0x30) + rd(SP0, 0x100) + rd(I + 0x78, 8) + rd(I + 0x86, 4) + rd(DATA, BLOCK * SLOTS))
        out.write(struct.pack('<I', len(flushes)) + b''.join(struct.pack('<I', a // BLOCK) for a, s in flushes))
    total = [x for x in range(LO, HI, 4) if struct.unpack_from('<I', img, x - B)[0] not in (0, 0xd503201f)]
    missed = [hex(x) for x in total if x not in reached]
    print(f'coverage: {len(total) - len(missed)} / {len(total)}', file=sys.stderr)
    if missed: print('unreached: ' + ' '.join(missed), file=sys.stderr)

main()
