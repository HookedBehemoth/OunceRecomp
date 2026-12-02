# Runs shadow_module_init 0x809ccbc0 whole, with depth_shadow_set_init 0x809cdb90, under unicorn and writes the cases for
# host_libs.cpp. Every other callee is a return-only stub that logs its arguments; the allocators answer with fixed parts
# of the arena (or 0), the name formatter writes the name, the sun shadows' allocation sets the count and array.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/shadow_module_init/emu.py <cases.bin> [n] [seed]
# File: u32 n, u64 base, u32 size; per case: u32 views, u32 alloc bits (1: projections, 2: entries), u32 sun shadows,
# u64 x2, x3; the arena before; u32 log length, log (u32 id, 5 x u64, 96 bytes of text); the arena after.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
OWN = [(0x809ccbc0, 0x809cd418), (0x809cdb90, 0x809cdee8),
       (0x80723d70, 0x80723e04), (0x80cfcd20, 0x80cfcd78), (0x809ccb40, 0x809ccb9c), (0x809cda70, 0x809cdb8c)]
for lo, hi in OWN:
    for a in range(lo, hi, 4):
        v = struct.unpack_from('<I', img, a - B)[0]
        if v in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
        if v == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
A0, STK, END = 0x10000000, 0x20000000, 0x30000000
top = [0]
def region(n):
    a = A0 + top[0]; top[0] += (n + 15) & ~15; return a
MOD, PAR, ARG = region(0xf08), region(0x1f40), region(0x10)
SUN, RECS, NEAR, MARG = region(3 * 0x15d0), region(3 * 4 * 0x628), region(3 * 32), region(3 * 32)
PROJ, ENT, OLDP, OLDE = region(3 * 0x5d8), region(14 * 0x68), region(2 * 0x5d8), region(3 * 0x68)
SSAO, MASK, PRE = region(0x7f0), region(0x600), region(0x5f8)
SIZE = (top[0] + 0xfff) & ~0xfff
HEAP = 0x7777000
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
def rd(a, n): return int.from_bytes(uc.mem_read(a, n), 'little')
def x(i): return uc.reg_read(UC_ARM64_REG_X0 + i)
def w(i): return x(i) & 0xffffffff
def cstr(a):
    s = b''
    while True:
        c = bytes(uc.mem_read(a, 1))
        if c == b'\0': return s
        s += c; a += 1
log, st = [], {}
def L(i, *v, text=b''): log.append((i, (list(v) + [0] * 5)[:5], text))
def ret(v): uc.reg_write(UC_ARM64_REG_X0, v)
def alloc():
    L(1, x(0), x(1), w(2)); ret({0x7f0: SSAO, 0x600: MASK, 0x5f8: PRE}[x(0)])
def alloc_array():
    L(2, x(1), x(0), w(2))
    ret((ENT if st['bits'] & 2 else 0) if x(1) == 0x5b0 else (PROJ if st['bits'] & 1 else 0))
    assert w(3) == 0
def fmt():
    text = cstr(x(2)).replace(b'%d', b'%d' % w(3))
    uc.mem_write(x(0), struct.pack('<QI', x(0) + 0xc, 0x20) + text + b'\0')
def sun_alloc():
    L(10, x(0), w(1), x(2)); uc.mem_write(MOD + 0x278, struct.pack('<I', st['sun'])); uc.mem_write(MOD + 0x280, struct.pack('<Q', SUN))
def shadow():
    # (the constructor: its parameters' object in its own list, the name's buffer)
    L(14, x(0)); uc.mem_write(x(0) + 8, struct.pack('<QQ', x(0) + 0x308, x(0) + 0x308)); uc.mem_write(x(0) + 0x4b8, struct.pack('<QI', x(0) + 0x4c4, 0x20))
def clip(): L(5, x(0), w(1), x(2))
STUBS = {0x8005ebe0: alloc, 0x8005ea70: alloc_array, 0x8022a4b0: fmt, 0x809cdef0: sun_alloc,
         0x809cd4f0: lambda: L(3, x(0), x(1)), 0x809cd460: clip,
         0x809eb1c0: lambda: L(9, x(0), x(2), rd(x(1), 8), rd(x(1) + 8, 8), rd(x(1) + 16, 4)),
         0x809cdf80: lambda: L(11, x(0), w(1), w(2), x(3)), 0x809ce060: lambda: L(12, x(0), w(1), w(2), x(3)),
         0x809ce180: lambda: L(13, x(0), rd(x(1), 4), x(2)), 0x80cfa390: shadow, 0x80cfd9c0: lambda: L(15, x(0)),
         0x809e8e10: lambda: L(16, x(0), w(1), x(2)), 0x836224e0: lambda: L(17, x(0), w(1), x(2), x(3)), 0x83625760: lambda: L(18, x(0)),
         0x83625940: lambda: L(19, x(0), w(1), w(2), x(3)), 0x80cfaed0: lambda: L(20, x(0)), 0x809cd720: lambda: L(21, x(0), w(1), x(2)),
         0x809cd5a0: lambda: L(22, x(0))}
for a in STUBS: struct.pack_into('<I', img, a - B, 0xd65f03c0)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff); uc.mem_write(B, bytes(img))
uc.mem_map(A0, SIZE); uc.mem_map(STK, 0x10000); uc.mem_map(END, 0x1000)
for a in STUBS: uc.hook_add(UC_HOOK_CODE, lambda u, a, s, d: STUBS[a](), begin=a, end=a)
seen = set()
for lo, hi in OWN: uc.hook_add(UC_HOOK_BLOCK, lambda u, a, s, d: seen.update(range(a, a + s, 4)), begin=lo, end=hi - 1)

out = open(sys.argv[1], 'wb')
n = int(sys.argv[2]) if len(sys.argv) > 2 else 2000
rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
out.write(struct.pack('<IQI', n, A0, SIZE))
fl = lambda: struct.unpack('<I', struct.pack('<f', rng.uniform(-100, 100)))[0]
for c in range(n):
    m = bytearray(rng.randbytes(SIZE))
    def put(a, v, k): m[a - A0:a - A0 + k] = (v & ((1 << 8 * k) - 1)).to_bytes(k, 'little')
    for a, k in ((PROJ, 3 * 0x5d8), (SSAO, 0x7f0), (MASK, 0x600), (PRE, 0x5f8)): m[a - A0:a - A0 + k] = bytes(k)
    put(MOD + 8, PAR, 8); put(ARG + 8, HEAP, 8)
    for o in (0xa40, 0xa60, 0xa80, 0xb40, 0xb60, 0xbc0, 0xda0): put(PAR + o, rng.choice([0, 1, 1, 1, 2, 3]), 1)
    put(PAR + 0x1bb8, rng.choice([0, 1, 5]), 1); put(PAR + 0x1a78, rng.choice([0, 2]), 4); put(PAR + 0x1d98, rng.choice([1, 2, 3, 4, 5, 0, -1]), 4)
    put(PAR + 0x18c8, rng.choice([0, 1, 2, 3, -1]), 4); put(PAR + 0x1f38, rng.choice([0, 1, 2, 3, -1]), 4)
    for k in range(4): put(PAR + 0x1c78 + 0x40 * k, fl(), 4); put(PAR + 0x1c98 + 0x40 * k, rng.choice([0, 1, 2, 3, -1]), 4); put(PAR + 0x1db8 + 0x20 * k, fl(), 4)
    for o in (0x1c18, 0x1e38, 0x19b8, 0x19d8): put(PAR + o, fl(), 4)
    put(MOD + 0xed8, rng.choice([0, 1, 2]), 4); put(MOD + 0xee0, OLDP, 8); put(MOD + 0xee8, rng.choice([0, 1, 3]), 4); put(MOD + 0xef0, OLDE, 8)
    st.update(bits=rng.choice([3, 3, 1, 2, 0]), sun=rng.choice([0, 1, 2, 3]))
    # (the arrays' stub tells them apart by size: 0x5b0 is no multiple of 0x5d8)
    for i in range(3):
        f = SUN + 0x15d0 * i
        put(f + 0x330, NEAR + 32 * i, 8); put(f + 0x378, MARG + 32 * i, 8); put(f + 0x388, rng.choice([1, 2, 3, 4]), 4); put(f + 0x390, RECS + 4 * 0x628 * i, 8)
    # (the shadows' array is set when the init may read it without an allocation's count)
    put(MOD + 0x278, 1, 4); put(MOD + 0x280, SUN, 8)
    # the parameters' lists: the module's empty or with an object, another object before or after the taken one
    put(MOD + 0x18 + 8, 0, 8); put(MOD + 0x18 + 16, 0, 8); other = SSAO + 0x100
    if rng.random() < .5: put(MOD + 0x18 + 8, other, 8); put(MOD + 0x18 + 16, other, 8)
    for o in (0x240, 0xe48): put(MOD + o + 8, 0, 8); put(MOD + o + 16, 0, 8); put(MOD + o + 0x20, 0, 8)
    for o in (0x2c8, 0x310, 0xe80): put(MOD + o + 0x18, MOD + o + 0x24, 8); put(MOD + o + 0x20, 0x20, 4)
    P, Q, R = SSAO + 0x470, SSAO + 0x200, SSAO + 0x240
    chain = rng.choice([[P], [P, Q], [Q, P], [Q, P, R], [Q, R], [Q], []])
    put(SSAO + 8, chain[0] if chain else 0, 8); put(SSAO + 16, chain[-1] if chain else 0, 8)
    for i, o in enumerate(chain): put(o + 0x20, chain[i + 1] if i + 1 < len(chain) else 0, 8)
    # (the two old shadows, set up again when no new ones are made)
    for k in range(2):
        a = OLDP + 0x5d8 * k; put(a + 8, a + 0x308, 8); put(a + 16, a + 0x308, 8); put(a + 0x308 + 8, 0, 8); put(a + 0x308 + 16, 0, 8)
        put(a + 0x308 + 0x20, 0, 8); put(a + 0x4b8, a + 0x4c4, 8); put(a + 0x4c0, 0x20, 4)
    views, x2, x3 = rng.choice([0, 1, 2, 4, -1]), rng.getrandbits(48), rng.getrandbits(48)
    before = bytes(m)
    uc.mem_write(A0, before); uc.mem_write(STK, rng.randbytes(0x10000))
    del log[:]
    for i, v in enumerate((MOD, views & 0xffffffff, x2, x3, ARG)): uc.reg_write(UC_ARM64_REG_X0 + i, v)
    uc.reg_write(UC_ARM64_REG_X30, END); uc.reg_write(UC_ARM64_REG_SP, STK + 0xf000)
    uc.emu_start(OWN[0][0], END, count=200000)
    assert uc.reg_read(UC_ARM64_REG_PC) == END
    out.write(struct.pack('<iIIQQ', views, st['bits'], st['sun'], x2, x3) + before + struct.pack('<I', len(log)))
    for i, v, t in log: out.write(struct.pack('<I5Q', i, *v) + t.ljust(96, b'\0'))
    out.write(bytes(uc.mem_read(A0, SIZE)))
out.close()
tot = {a for lo, hi in OWN for a in range(lo, hi, 4)}
print('coverage: %d / %d' % (len(tot & seen), len(tot)), file=sys.stderr)
print('unreached: ' + ' '.join('%x' % a for a in sorted(tot - seen)), file=sys.stderr)
