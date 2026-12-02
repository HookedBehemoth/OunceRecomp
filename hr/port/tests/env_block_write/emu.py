# Writes the cases for host_libs.cpp (what is tested and what is stubbed: its head comment).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/env_block_write/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 index, 4 s16 types, the region before, u32 log count, per entry u32 id, u64 x 3; the region after.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *
B, D, RSIZE, STK, STUB = 0x80000000, 0x10000000, 0x10000, 0x20000000, 0x30000000
FN, FEND = 0x808a3050, 0x808a4324
VIEW, SETS, SETP, ENVS, LAY, MEM, OSETS, RANGES, OPTR, OBJS, VECS, USER, VFX, POOL, VTS = (D, D + 0x1000, D + 0x1400, D + 0x1500, D + 0x1800,
    D + 0x2000, D + 0x5000, D + 0x5800, D + 0x5a00, D + 0x6000, D + 0xc000, D + 0xc400, D + 0xc800, D + 0xe400, D + 0xe800)
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for lo, hi in ((FN, FEND), (0x8354add0, 0x8354aed8), (0x8354af60, 0x8354b068), (0x834a5280, 0x834a52a0), (0x834a51e0, 0x834a5220), (0x8002a580, 0x8002a588)):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
        elif w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
G = lambda a: struct.unpack_from('<Q', img, a - B)[0]
for g in (0x84caa450, 0x84cb5790, 0x84caa468, 0x84caa478, 0x84ca08e8): img[G(g) - B] = 1     # (the type objects are made)
struct.pack_into('<Q', img, G(0x84ca2bc8) - B, VFX)
struct.pack_into('<Q', img, G(0x84cad820) - B, STUB + 0x18), struct.pack_into('<Q', img, G(0x84cadbd0) - B, STUB + 0x1c)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff), uc.mem_write(B, bytes(img))
for a, n in ((D, RSIZE), (STK, 0x100000), (STUB, 0x1000)): uc.mem_map(a, n)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
X = [UC_ARM64_REG_X0 + i for i in range(29)] + [UC_ARM64_REG_X29, UC_ARM64_REG_X30]
x = lambda i: uc.reg_read(X[i])
st, hits = {}, set()
q = lambda a: struct.unpack('<Q', uc.mem_read(a, 8))[0]
def ret(v=None):
    if v is not None: uc.reg_write(X[0], v)
    uc.reg_write(UC_ARM64_REG_PC, x(30))
KEYS = {G(0x84caa448): 0, G(0x84cb5788): 1, G(0x84caa460): 2, G(0x84caa470): 3}
def cast(uc, a, s, u):
    assert x(1) in KEYS
    ret(q(x(0) + 8))
def write(uc, a, s, u):
    p = x(1); w = struct.unpack('<IIQQQ', uc.mem_read(p, 0x20))
    assert w[3] == SETS and w[4] == VIEW
    st['log'] += [(1, x(0), w[0] | w[1] << 32, w[2])]
    uc.mem_write(USER, struct.pack('<I', w[0] + 77)); ret()
def getflags(uc, a, s, u): assert x(0) == POOL; ret(st['flags'])
def flush(uc, a, s, u): st['log'].append((3, x(0), x(1), x(2))); ret()
def memcpy(uc, a, s, u):
    if x(2): uc.mem_write(x(0), bytes(uc.mem_read(x(1), x(2))))
    ret()
for a, f in ((STUB + 0x10, cast), (STUB + 0x14, write), (STUB + 0x18, getflags), (STUB + 0x1c, flush), (0x83c62370, memcpy)): uc.hook_add(UC_HOOK_CODE, f, begin=a, end=a)
uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, u: hits.add(a), begin=FN, end=FEND - 4)
TYPES = [G(a) for a in (0x84caa4b8, 0x84caa4b0, 0x84caa4c0, 0x84caa4c8)]

def main():
    n, rng = int(sys.argv[2]), random.Random(int(sys.argv[3]))
    out = open(sys.argv[1], 'wb'); out.write(struct.pack('<I', n))
    for i in range(n):
        m = bytearray(rng.randbytes(RSIZE))
        def put(f, a, *v): struct.pack_into('<' + f, m, a - D, *v)
        def flt(a, k, lo=-3, hi=3): put('%df' % k, a, *(rng.uniform(lo, hi) for _ in range(k)))
        nsets, nblocks = rng.randrange(1, 4), rng.randrange(1, 4)
        index, types = rng.randrange(nsets), [rng.choice((0, 1, 2, 3, 4, 7, -1)) for _ in range(4)]
        put('B', VIEW + 8, rng.choice((0, 1, 2, 3, 9))), put('Q', VIEW + 0x518, SETS), put('iiQ', VIEW + 0x590, nblocks, 0, ENVS)
        put('iiQ', SETS + 0x210, nsets, 0, SETP)
        for k in range(4):
            put('Q', SETP + 8 * k, OSETS + 0x100 * k)
            a = OSETS + 0x100 * k
            put('iiQ', a + 0x18, rng.choice((1, 4, 5)), 0, RANGES + 0x40 * k), put('Q', a + 0x30, OPTR + 0x100 * k)
            first = 0
            for t in range(5):
                c = rng.choice((0, 1, 2, 3, 4, 5)); put('HH', RANGES + 0x40 * k + 4 * t, first, c); first += c
            for t in range(32): put('Q', OPTR + 0x100 * k + 8 * t, 0 if rng.random() < .1 else OBJS + 0x400 * rng.randrange(24))
        offs, at = [], 0
        sizes = (0x10, 0x2c, 0x60, 0xc0, 0xc, 0xc, 0xc, 0x20, 0x20, 0x40)
        for k in rng.sample(range(10), 10):
            offs.append((k, at)); at += sizes[k] + 4 * rng.randrange(3)
        for k, o in offs: put('IIHBB', LAY + 12 * k, rng.getrandbits(8), o, 1, 2, 3)
        put('Q', LAY + 0x100, LAY), put('HH', LAY + 0x108, 10, 10)
        for k in range(3):
            e = ENVS + 0xc8 * k
            put('Q', e, VTS), put('Q', e + 0x10, LAY + 0x100), put('QQ', e + 0x18, MEM + 0x400 * k, rng.choice((0, 0x1000, 0x1230)))
            put('Q', e + 0x30, rng.choice((0, POOL))), put('II', e + 0x40, rng.choice((0x1f0, 0x200, 0x3)), 0)
            put('HBB', e + 0x48, rng.randrange(1, 4), rng.randrange(256), rng.randrange(16))
            put('hhf', e + 0x88, rng.choice((-1, 0, nsets - 1)), rng.choice((-1, 0, nsets - 1)), rng.uniform(0, 1))
            put('Q', e + 0x90, rng.choice((0, USER, USER))), put('I', e + 0x98, rng.choice((0, 4, 0x40)))
            put('Q', e + 0xa0, rng.choice((VTS + 0x100, VTS + 0x140)))
        flt(VFX + 0x1a68, 8)
        big = rng.random() < .1
        for k in range(24):
            o = OBJS + 0x400 * k
            real = rng.random() < .3
            put('Q', o, VTS + (0x300 if real else 0x200)), put('Q', o + 8, 0 if rng.random() < .1 else OBJS + 0x400 * rng.randrange(24))
            put('B', o + 0x60, rng.choice((0, 1, 1, 1, 3)))
            for f, c in ((0x118, 1), (0x128, 4), (0x138, 1), (0x150, 4), (0x178, 4), (0x198, 2)): flt(o + f, c)
            flt(o + 0x158, 1)
            if rng.random() < .25: put('ff', o + 0x118, 2, 0), put('f', o + 0x138, 2)
            z = rng.randrange(8)
            if big: flt(o + 0x1a0, 3, 1e19, 9e19)
            elif z == 0: put('3f', o + 0x1a0, 0, 0, 0)
            else: flt(o + 0x1a0, 3)
        # (what an object is read as: one layout per object would clash, so the counts are small words at all three places)
        for k in range(24):
            o = OBJS + 0x400 * k
            put('I', o + 0x1c8, rng.choice((0, 1, 3, 9))), put('I', o + 0x1d8, rng.choice((0, 1, 3, 9)))
            put('Q', o + 0x1d0, VECS + 12 * rng.randrange(60)), put('Q', o + 0x1e0, VECS + 12 * rng.randrange(60))
            put('Q', o + 0x1b0, VECS + 12 * rng.randrange(60))
            if not big: put('I', o + 0x1a8, rng.choice((0, 1, 3, 9)) if rng.random() < .7 else struct.unpack('<I', struct.pack('<f', rng.uniform(-3, 3)))[0])
        flt(VECS, 250)
        put('Q', VTS + 0x28, 0x8002a580)
        put('Q', VTS + 0x100, 0x835c3bc0), put('Q', VTS + 0x140, STUB + 0x14)
        # A cast answers by the type asked for: every object of a case is one of all four types.
        put('Q', VTS + 0x200 + 0x58, STUB + 0x10), put('Q', VTS + 0x300 + 0x58, rng.choice((0x8354af60, 0x8354add0)))
        st['flags'], st['log'] = rng.choice((0, 4, 0x24, 0xfb)), []
        put('I', POOL + 0x108, 0x80000000 | st['flags'])
        for k, (a, t) in enumerate(zip(TYPES, types)): uc.mem_write(a, struct.pack('<Q', STUB + 0x100 + 8 * k)), uc.mem_write(STUB + 0x100 + 8 * k, struct.pack('<h', t))
        uc.mem_write(D, bytes(m))
        out.write(struct.pack('<I4h', index, *types) + bytes(m))
        uc.reg_write(UC_ARM64_REG_SP, STK + 0x80000)
        for r, v in ((0, VIEW), (1, index), (30, STUB)): uc.reg_write(X[r], v)
        uc.ctl_flush_tb()
        uc.emu_start(FN, STUB, count=200000)
        assert uc.reg_read(UC_ARM64_REG_PC) == STUB
        out.write(struct.pack('<I', len(st['log'])))
        for e in st['log']: out.write(struct.pack('<I3Q', *e))
        out.write(bytes(uc.mem_read(D, RSIZE)))
    miss = [a for a in range(FN, FEND, 4) if a not in hits]
    runs = [a for a in miss if a - 4 in hits or a == FN]
    print('coverage: %d / %d; unreached runs at: %s' % (len(hits), (FEND - FN) // 4, ' '.join('%x' % a for a in runs)), file=sys.stderr)
main()
