# Writes the cases for host_libs.cpp (what is tested and what is stubbed: its head comment).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/foliage_scene_frame/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: the region before, u32 block count, their u32 offsets, u32 log count, per entry u32 id, u64 x 3;
# the region after.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *
B, D, RSIZE, STK, STUB = 0x80000000, 0x10000000, 0x30000, 0x20000000, 0x30000000
OBJ, BLOCKS, LAYOUTS, POOL, VT, RECV, SLOTS, CUTMSG, QUERIES, TASKS, LISTS2, DATA = (D + o for o in
    (0, 0x2000, 0x4000, 0x6000, 0x7000, 0x7200, 0x7400, 0x8000, 0x9000, 0xa000, 0xc000, 0x10000))
FNR = ((0x80586fd0, 0x805879cc), (0x80365950, 0x80365b6c), (0x82c248a0, 0x82c24968), (0x82c21c30, 0x82c21d5c), (0x82c23d00, 0x82c23d1c))
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for lo, hi in FNR + ((0x80365940, 0x80365948),):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
        elif w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
G = lambda a: struct.unpack_from('<Q', img, a - B)[0]
for a, f in ((G(0x84cad820), 0x18), (0x84d67390, 0x1c)): struct.pack_into('<Q', img, a - B, STUB + f)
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
def log(id, n):
    def f(uc, a, s, u): st['log'].append((id, x(0), x(1) & 0xffffffff if id == 1 else x(1) if n > 1 else 0, x(2) if n > 2 else 0)); ret()
    return f
def flags(uc, a, s, u): ret(struct.unpack('<I', uc.mem_read(x(0) + 0x108, 4))[0] & 0xfffffff)
def copy(uc, a, s, u):
    if x(2): uc.mem_write(x(0), bytes(uc.mem_read(x(1), x(2))))
    ret()
def never(uc, a, s, u): raise SystemExit('waited')
for a, f in ((STUB + 0x10, log(1, 2)), (STUB + 0x18, flags), (STUB + 0x1c, log(2, 3)), (0x82c1d750, log(3, 1)), (0x82c1d340, log(4, 1)),
             (0x82e39e40, log(5, 1)), (0x83c62460, log(6, 1)), (0x83c62470, log(7, 1)), (0x83c62370, copy), (0x83c61e50, lambda *a: ret()),
             (0x8012f790, never)): uc.hook_add(UC_HOOK_CODE, f, begin=a, end=a)
for lo, hi in FNR: uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, u: hits.add(a), begin=lo, end=hi - 4)

def main():
    n, rng = int(sys.argv[2]), random.Random(int(sys.argv[3]))
    out = open(sys.argv[1], 'wb'); out.write(struct.pack('<I', n))
    for i in range(n):
        m = bytearray(RSIZE)
        for o in range(0, 0x1000, 4): struct.pack_into('<I', m, o, rng.getrandbits(32))
        m[DATA - D:] = rng.randbytes(RSIZE - (DATA - D))
        def put(f, a, *v): struct.pack_into('<' + f, m, a - D, *v)
        offs, k = [], 0
        def block(size, record=None):
            nonlocal k
            a, lay, data = BLOCKS + 0x90 * k, LAYOUTS + 0x80 * k, DATA + 0x1800 * k
            at = 0
            big = rng.randrange(8) if record is None else record
            for j in [j for j in rng.sample(range(9), 9) if j != big] + [big]:
                put('IIHBB', lay + 0x10 + 12 * j, 1, at, 4, 1, 0); at += 0x10
            put('QHH', lay, lay + 0x10, 9, 9)
            put('Q', a, VT), put('QQ', a + 0x10, lay, data), put('Q', a + 0x20, rng.choice((0, 0x100, 0x1230)))
            put('Q', a + 0x30, rng.choice((0, POOL, POOL + 0x200))), put('Q', a + 0x38, 0)
            put('II', a + 0x40, rng.choice((0x1f0, 0x200, 0x3)), 0)
            put('HBB', a + 0x48, rng.randrange(1, 4) and 1, rng.randrange(256) & 0x0f, rng.randrange(16))
            put('I', a + 0x88, rng.choice((0x10, 0x20, 0x40)))
            offs.append(a - D)
            k += 1
            return a
        def lst(a, cnt, record=None):
            put('IIIIIIQ', a + 8, 0, rng.choice((0, 1, 2, 2, 2, 3)), rng.choice((0, 1, 1, 2, 5)), 0, cnt, 0, BLOCKS + 0x90 * k)
            return [block(0, record) for j in range(cnt)]
        put('I', OBJ + 8, rng.getrandbits(32) & ~1 | (rng.random() < 0.7)), put('i', OBJ + 0x10, rng.choice((0, 5, 0xfe, 0xff, 0x100, 0x101, -3)))
        # units and their tasks
        pos = [[rng.choice((1.0, 2.0)) for c in range(3)] for j in range(3)]
        for kind in range(2):
            u, t, l = OBJ + 0x598 + 0x48 * kind, OBJ + 0x3f8 + 0x98 * kind, LISTS2 + 0x200 * kind
            cnt = rng.choice((1, 2, 2))
            put('I', u + 0x10, rng.choice((0, 0, 0, 1))), put('I', u + 0x1c, rng.choice((0, 1, 1, 3))), put('IIQ', u + 0x38, cnt, 0, l)
            for j in range(cnt): lst(l + 0x28 * j, 1, 6)
            nt = rng.choice((0, 1, 5, 20))
            put('IIQ', t + 0x70, nt, 0, l + 0x100)
            for j in range(nt):
                a = TASKS + 0xc00 * kind + 0x80 * j
                put('Q', l + 0x100 + 8 * j, a)
                m[a - D:a - D + 0x68] = rng.randbytes(0x68)
                put('I', a + 0xc, rng.getrandbits(32) & ~1 | (rng.random() < 0.4)), put('fff', a + 0x10, *rng.choice(pos))
                put('H', a + 0x40, rng.randrange(2)), put('Q', a + 0x60, rng.choice((0, 0x1234000 + j)))
        # the grass cut block
        blocks = lst(OBJ + 0x58, rng.choice((1, 2, 2, 3)), 8)
        for b in blocks:
            kk = (b - BLOCKS) // 0x90
            lay, data = LAYOUTS + 0x80 * kk, DATA + 0x1800 * kk
            off = lambda mem: struct.unpack_from('<I', m, lay + 0x10 + 12 * mem + 4 - D)[0]
            put('I', data + off(4), rng.choice((0, 1, 3, 7, 12, 0x7f, 0x80, 0x81, 0xffffffff) if rng.random() < 0.3 else (0, 1, 3, 7, 12)))
            for j in range(0x84):
                a = data + off(8) + 0x20 * j
                put('fffI', a, *(rng.choice(pos) + [])[:3], rng.randrange(2)), put('I', a + 0x10, rng.getrandbits(32))
                if rng.random() < 0.1: put('f', a + 4 * rng.randrange(3), 3.0)
        def ring(a, cap, slots, filled, items, size, nitems, free):
            pos = rng.choice((0, 3, 7, 0xfffffff0))
            put('i', a, cap), put('QQQ', a + 8, slots, pos, pos + filled)
            c = max(cap, 1)
            for j in range(c):
                p = pos + j
                at = p & (cap - 1) if cap else 0
                if j < filled: put('QQ', slots + 16 * at, items + size * j, p + 1)
                else: put('QQ', slots + 16 * at, 0, p)
            put('QQ', a + 0x28, items, (rng.getrandbits(31) << 32) | (filled if free else 0xffffffff))
            for j in range(filled, nitems): put('i', items + size * j, j + 1 if j + 1 < nitems else -1)
        put('Q', OBJ + 0x18, RECV)
        cap = rng.choice((0, 4, 16)); ring(RECV + 0x80, cap, SLOTS, rng.randrange(min(cap, 3) + 1), CUTMSG, 0x20, rng.choice((5, 40)), rng.random() < 0.9)
        cap = rng.choice((0, 2, 8)); filled = rng.randrange(max(cap, 1) if cap else 2)
        ring(OBJ + 0x20, cap, SLOTS + 0x400, filled, QUERIES, 0x3c, 12, True)
        for j in range(filled):
            q = QUERIES + 0x3c * j
            put('ffff', q, *[rng.uniform(-9, 9) for c in range(4)]), put('fB', q + 0x10, rng.random(), rng.getrandbits(8))
            if rng.random() < 0.2: put('fff', q, 0, 0, 0)
            for o in (0x24, 0x30):
                s = rng.choice((1, 1, 1, 0, 1e-9, 1e-20, 3e18, 1e24))
                put('fff', q + o, *[rng.uniform(-1, 1) * s for c in range(3)])
                if rng.random() < 0.15: put('I', q + o, rng.choice((0x7fc00000, 0x7fc00001)))
        if cap and rng.random() < 0.1:   # (a message that was taken away: the slot is passed over)
            p = struct.unpack_from('<Q', m, 0x30)[0]
            put('Q', SLOTS + 0x400 + 16 * (p & (cap - 1) if cap else 0), 0)
        for o in (0x6b8, 0x6f8, 0x968, 0xa98, 0xbc8, 0xcf8, 0xe28, 0xf58):
            put('I', OBJ + o + 0x24, rng.randrange(4)), put('I', OBJ + o + 0x28, rng.randrange(3))
        put('I', OBJ + 0x138, rng.choice((0, 1, 2, 9))), put('II', OBJ + 0x13c, rng.randrange(2), rng.randrange(2))
        assert BLOCKS + 0x90 * k <= LAYOUTS and LAYOUTS + 0x80 * k <= POOL and DATA + 0x1800 * k <= D + RSIZE, k
        put('I', POOL + 0x108, 0x80000000 | rng.choice((0, 4, 0xfb))), put('I', POOL + 0x308, 0x80000000 | rng.choice((4, 0x24)))
        put('Q', VT + 0x28, 0x80365940), put('Q', VT + 0x40, STUB + 0x10)
        st['log'] = []
        uc.mem_write(D, bytes(m)), out.write(bytes(m) + struct.pack('<I', len(offs)) + struct.pack('<%dI' % len(offs), *offs))
        uc.reg_write(UC_ARM64_REG_SP, STK + 0x80000)
        for r, v in ((0, OBJ), (30, STUB)): uc.reg_write(X[r], v)
        uc.ctl_flush_tb()
        uc.emu_start(0x80586fd0, STUB, count=2000000)
        assert uc.reg_read(UC_ARM64_REG_PC) == STUB, hex(uc.reg_read(UC_ARM64_REG_PC))
        out.write(struct.pack('<I', len(st['log'])))
        for e in st['log']: out.write(struct.pack('<I3Q', *e))
        out.write(bytes(uc.mem_read(D, RSIZE)))
    total = [a for lo, hi in FNR for a in range(lo, hi, 4)]
    print('coverage: %d / %d; unreached runs at: %s' % (len(hits), len(total), ' '.join('%x' % a for a in total if a not in hits and a - 4 in hits)), file=sys.stderr)
main()
