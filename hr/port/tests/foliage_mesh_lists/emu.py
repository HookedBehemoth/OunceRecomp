# Writes the cases for host_libs.cpp (what is tested and what is stubbed: its head comment).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/foliage_mesh_lists/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: the region before, u32 block count, their u32 offsets, u32 log count, per entry u32 id, u64 x 3;
# the region after.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *
B, D, RSIZE, STK, STUB = 0x80000000, 0x10000000, 0x30000, 0x20000000, 0x30000000
OBJ, BLOCKS, LAYOUTS, POOLS, MEMBLOCK, VT, DATA = D, D + 0x1000, D + 0x4000, D + 0x9000, D + 0xa800, D + 0xc000, D + 0x10000
FNR = ((0x80361c80, 0x80362fe4), (0x80361a00, 0x80361c68), (0x80362ff0, 0x803636bc))
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for lo, hi in FNR + ((0x80365940, 0x80365948),):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
        elif w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
G = lambda a: struct.unpack_from('<Q', img, a - B)[0]
for a, f in ((G(0x84cad820), 0x18), (0x84d67390, 0x1c), (0x84d67398, 0x20)): struct.pack_into('<Q', img, a - B, STUB + f)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff), uc.mem_write(B, bytes(img))
for a, n in ((D, RSIZE), (STK, 0x100000), (STUB, 0x1000)): uc.mem_map(a, n)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
X = [UC_ARM64_REG_X0 + i for i in range(29)] + [UC_ARM64_REG_X29, UC_ARM64_REG_X30]
x = lambda i: uc.reg_read(X[i])
st, hits = {}, set()
def ret(v=None):
    if v is not None: uc.reg_write(X[0], v)
    uc.reg_write(UC_ARM64_REG_PC, x(30))
def read(uc, a, s, u): st['log'].append((1, x(0), x(1) & 0xffffffff, 0)); ret()
def flags(uc, a, s, u): ret(struct.unpack('<I', uc.mem_read(x(0) + 0x108, 4))[0] & 0xfffffff)
def flush(uc, a, s, u): st['log'].append((2, x(0), x(1), x(2))); ret()
def drop(uc, a, s, u): st['log'].append((3, x(0), x(1), x(2))); ret()
for o, f in ((0x10, read), (0x18, flags), (0x1c, flush), (0x20, drop)): uc.hook_add(UC_HOOK_CODE, f, begin=STUB + o, end=STUB + o)
for lo, hi in FNR: uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, u: hits.add(a), begin=lo, end=hi - 4)
LISTS = (0x8, 0x38, 0x70, 0x98, 0xe8, 0x110, 0x148, 0x188, 0x1c0, 0x610)

def main():
    n, rng = int(sys.argv[2]), random.Random(int(sys.argv[3]))
    out = open(sys.argv[1], 'wb'); out.write(struct.pack('<I', n))
    for i in range(n):
        m = bytearray(RSIZE)
        for o in range(0, 0x6a0, 4): struct.pack_into('<I', m, o, rng.getrandbits(32))
        m[DATA - D:] = rng.randbytes(RSIZE - (DATA - D))
        def put(f, a, *v): struct.pack_into('<' + f, m, a - D, *v)
        offs = []
        def block(a, k, copies):
            lay = LAYOUTS + 0x100 * k
            at = 0
            for j in rng.sample(range(12), 12):
                put('IIHBB', lay + 0x10 + 12 * j, 1, at, 4, 1, 0); at += 0x30 if j < 2 else 8
            put('QHH', lay, lay + 0x10, 12, 12)
            put('Q', a, VT + 0x100 if copies else VT), put('QQ', a + 0x10, lay, DATA + 0x400 * k), put('Q', a + 0x20, rng.choice((0, 0x100, 0x1230)))
            put('Q', a + 0x30, rng.choice((0, POOLS, POOLS + 0x200))), put('Q', a + 0x38, 0)
            put('II', a + 0x40, rng.choice((0x1f0, 0x200, 0x3)), 0)
            put('HBB', a + 0x48, 1 if copies else rng.randrange(1, 4), (rng.randrange(2) << 4) | 2 if copies else rng.randrange(256), rng.randrange(16))
            put('I', a + 0x88, rng.choice((0x10, 0x20, 0x40)))
            offs.append(a - D)
        k = 0
        for l in LISTS:
            cnt = rng.choice((1, 2, 2, 3))
            put('IIIIIIQ', OBJ + l + 8, 0, rng.choice((0, 1, 2, 2, 2, 3)), rng.choice((0, 1, 1, 2, 5)), 0, cnt, 0, BLOCKS + 0x90 * k)
            for j in range(cnt): block(BLOCKS + 0x90 * k, k, False); k += 1
        for j in range(6):
            a = OBJ + 0x1f0 + 0xb0 * j
            put('I', a, rng.choice((0, 1, 1, 2)))
            block(a + 8, k, True); k += 1
            # the copies are in one data block; the memory block's pool maps it
            put('Q', a + 8 + 0x38, MEMBLOCK + 0x200 * j), put('Q', a + 8 + 0x20, rng.choice((0, 0x100)))
        put('I', POOLS + 0x108, 0x80000000 | rng.choice((0, 4, 0xfb))), put('I', POOLS + 0x308, 0x80000000 | rng.choice((4, 0x24)))
        for j in range(6):
            p = POOLS + 0x1400 - 0x1000 + 0x200 * j
            put('Q', MEMBLOCK + 0x200 * j + 0x10, p), put('Q', p + 0x100, DATA + 0x400 * 36 + 0x1000 * j)
        put('Q', VT + 0x128, 0x80365940), put('Q', VT + 0x140, G(0x84cb4fb0))
        put('Q', VT + 0x28, 0x80365940), put('Q', VT + 0x40, STUB + 0x10)
        st['log'] = []
        uc.mem_write(D, bytes(m)), out.write(bytes(m) + struct.pack('<I', len(offs)) + struct.pack('<%dI' % len(offs), *offs))
        uc.reg_write(UC_ARM64_REG_SP, STK + 0x80000)
        for r, v in ((0, OBJ), (30, STUB)): uc.reg_write(X[r], v)
        uc.ctl_flush_tb()
        uc.emu_start(0x80361c80, STUB, count=200000)
        assert uc.reg_read(UC_ARM64_REG_PC) == STUB
        out.write(struct.pack('<I', len(st['log'])))
        for e in st['log']: out.write(struct.pack('<I3Q', *e))
        out.write(bytes(uc.mem_read(D, RSIZE)))
    total = [a for lo, hi in FNR for a in range(lo, hi, 4)]
    print('coverage: %d / %d; unreached runs at: %s' % (len(hits), len(total), ' '.join('%x' % a for a in total if a not in hits and a - 4 in hits)), file=sys.stderr)
main()
