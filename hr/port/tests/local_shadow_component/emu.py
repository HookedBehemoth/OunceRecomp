# Runs 0: local_depth_shadow_component_setup 0x82e73160 (with the inherited value 0x82d7f0a0 / 0x82d80410), 1: the
# direction's setter 0x82e74cc0, 2: the box pad's 0x82e750f0 under unicorn. Stubs that only log: the handle's resolve
# 0x801ac7e0, the light's allocation 0x80dee3a0 (an index or -1), the component's virtual +0xd0 (may take the light away),
# the parameter objects' virtual cast (returns [object+8]), the report of missing parameters (0x803fbc80 or the service's
# virtual functions). The release of a resource's last reference (0x82e73250..0x82e732e8) is not run: a replaced
# resource has references left.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/local_shadow_component/emu.py <cases.bin> [n] [seed]
# File: u32 n, u64 base, u32 size; per case: u32 op, f32 x 3, s32 new light, s32 light after the virtual, arena before,
# u32 result, u32 log length, log (u32 id, 5 x u64), arena after.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
OWN = [(0x82e73160, 0x82e74b3c), (0x82e74cc0, 0x82e74db0), (0x82e750f0, 0x82e75154), (0x82d7f0a0, 0x82d7f0fc), (0x82d80410, 0x82d80540)]
for lo, hi in OWN:
    for a in range(lo, hi, 4):
        v = struct.unpack_from('<I', img, a - B)[0]
        if v in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
        if v == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
A0, STK, END = 0x10000000, 0x20000000, 0x30000000
CAST, VD0, SV0, SV1 = END + 0x100, END + 0x110, END + 0x120, END + 0x130
COMP, ARG, HAND, ACTOR, PART, RES = A0, A0 + 0x40, A0 + 0x100, A0 + 0x200, A0 + 0x500, A0 + 0x700
MAN, SLOTS, LIGHTS, PAR, BIAS, LINKS = A0 + 0x1000, A0 + 0x3000, A0 + 0x3400, A0 + 0x6000, A0 + 0x7000, A0 + 0x7800
ROOT, DIR, SIZE = A0 + 0x8000, A0 + 0x9000, 0xa000
NP, NB, NL = 12, 8, 4
T1, G1, T2, G2 = 0x84e4b0b0, 0x84e4b0b8, 0x84e4b0d0, 0x84e4b0d8
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
x = lambda i: uc.reg_read(UC_ARM64_REG_X0 + i)
w = lambda i: x(i) & 0xffffffff
rd = lambda a, n: int.from_bytes(uc.mem_read(a, n), 'little')
log, st = [], {}
def L(i, *v): log.append((i, (list(v) + [0] * 5)[:5]))
def ret(v): uc.reg_write(UC_ARM64_REG_X0, v)
def cast():
    L(1, x(0), {T1: 1, T2: 2}[x(1)]); ret(rd(x(0) + 8, 8))
def vd0(): L(4, x(0)); uc.mem_write(COMP + 0x28, struct.pack('<i', st['after']))
STUBS = {CAST: cast, VD0: vd0, SV0: lambda: L(5, x(2)), SV1: lambda: ret(st['service']), 0x803fbc80: lambda: L(5, x(1)),
         0x801ac7e0: lambda: L(2, x(0)), 0x80dee3a0: lambda: (L(3, x(0), x(1), w(2), w(3), x(4)), ret(st['new'] & 0xffffffff)),
         0x83c61ca0: lambda: ret(st['rng'].choice([0, 1])), 0x83c61cb0: lambda: None}
for a in STUBS:
    if a >= B: struct.pack_into('<I', img, a - B, 0xd65f03c0)
struct.pack_into('<Q', img, 0x84e5e258 - B, ROOT)
struct.pack_into('<Q', img, 0x84eb65b8 - B, END + 0x700)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff); uc.mem_write(B, bytes(img))
uc.mem_map(A0, SIZE); uc.mem_map(STK, 0x10000); uc.mem_map(END, 0x1000)
for a in (CAST, VD0, SV0, SV1): uc.mem_write(a, struct.pack('<I', 0xd65f03c0))
uc.mem_write(END + 0x400, struct.pack('<Q', CAST)); uc.mem_write(END + 0x5d0, struct.pack('<Q', VD0)); uc.mem_write(END + 0x700, struct.pack('<QQ', SV0, SV1))
for a in STUBS: uc.hook_add(UC_HOOK_CODE, lambda u, a, s, d: STUBS[a](), begin=a, end=a)
seen = set()
for lo, hi in OWN: uc.hook_add(UC_HOOK_BLOCK, lambda u, a, s, d: seen.update(range(a, a + s, 4)), begin=lo, end=hi - 1)
out = open(sys.argv[1], 'wb')
n = int(sys.argv[2]) if len(sys.argv) > 2 else 2000
rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
out.write(struct.pack('<IQI', n, A0, SIZE))
OWNS, FLAGS = range(0x94, 0xb4), range(0x84, 0x94)
for c in range(n):
    m = bytearray(rng.randbytes(SIZE))
    put = lambda a, v, k=4: m.__setitem__(slice(a - A0, a - A0 + k), (v & ((1 << 8 * k) - 1)).to_bytes(k, 'little'))
    pick = lambda good, p=.04: 0 if rng.random() < p else good
    op = rng.choice([0] * 8 + [1, 2])
    put(COMP, END + 0x500, 8); put(COMP + 0x10, pick(PART), 8); put(COMP + 0x18, rng.choice([0, ACTOR]), 8)
    put(COMP + 0x20, rng.choice([0, RES + 0x200 * rng.randrange(3)]), 8); put(COMP + 0x28, rng.choice([-1, 0, 1, 2, 3, 7])); put(COMP + 0x2c, rng.choice([0, 0, 1, 5]))
    put(ARG, pick(ACTOR) if m[COMP - A0 + 0x18:COMP - A0 + 0x20] == bytes(8) else ACTOR, 8); put(ARG + 0x38, HAND, 8); put(HAND + 0x18, pick(RES + 0x200 * rng.randrange(3)), 8); put(PART + 0x150, pick(1), 8)
    for k in range(3): put(RES + 0x200 * k + 0x150, pick(PAR + 0xb8 * rng.randrange(NP // 2)), 8); put(RES + 0x200 * k + 0x164, rng.choice([2, 3, 9]))
    put(ROOT + 0x1e8, ROOT + 0x200, 8)
    # (the two managers: their slot counts are theirs, the slots shared)
    for k, o in enumerate((0xba8, 0xcc0)):
        put(ROOT + 0x200 + o, MAN + 0x1000 * k, 8); put(MAN + 0x1000 * k + 0xa88, rng.choice([0, 1, 4])); put(MAN + 0x1000 * k + 0xa90, SLOTS + 0x200 * k, 8)
        for j in range(8): put(SLOTS + 0x200 * k + 0x20 * j + 0x10, pick(LIGHTS + 0x880 * rng.randrange(NL), .1), 8)
    own_p = rng.choice([.2, .5, .9])
    for k in range(NP):
        p = PAR + 0xb8 * k; put(p, END + 0x400, 8)
        put(p + 8, PAR + 0xb8 * rng.randrange(k + 1, NP) if k < NP - 1 and rng.random() < .9 else 0, 8)
        put(p + 0x10, rng.choice([0] + [1, 1 << 40] * 4), 8); put(p + 0x18, pick(LINKS + 0x10 * k), 8)
        put(LINKS + 0x10 * k, pick(p), 8); g = rng.getrandbits(32); put(LINKS + 0x10 * k + 0xc, g); put(p + 0x20, g if rng.random() < .95 else g + 1)
        put(p + 0x38, BIAS + 0x48 * rng.randrange(NB), 8); put(p + 0x78, rng.choice([0, 2, 4, 8, 0xb, 0xd]))
        for o in FLAGS: put(p + o, rng.choice([0, 1, 1, 1, 2, 3]), 1)
        for o in OWNS: put(p + o, rng.getrandbits(8) & ~1 | (rng.random() < own_p), 1)
        if rng.random() < .8: put(p + 0x8d, 1, 1)
    for k in range(NB):
        p = BIAS + 0x48 * k; put(p, END + 0x400, 8)
        put(p + 8, BIAS + 0x48 * rng.randrange(k + 1, NB) if k < NB - 1 and rng.random() < .9 else 0, 8)
        put(p + 0x10, rng.choice([0, 1, 1, 1]), 8); put(p + 0x18, pick(LINKS + 0x200 + 0x10 * k), 8)
        put(LINKS + 0x200 + 0x10 * k, pick(p), 8); g = rng.getrandbits(32); put(LINKS + 0x20c + 0x10 * k, g); put(p + 0x20, g if rng.random() < .95 else g + 1)
        for o in (0x40, 0x41): put(p + o, rng.getrandbits(8) & ~1 | (rng.random() < own_p), 1)
    d = rng.choice([(0, 0, 0), (1e-20, 0, 0), (3e19, -2e19, 1e19)] + [tuple(rng.uniform(-9, 9) for _ in range(3))] * 3)
    d = struct.unpack('<3f', struct.pack('<3f', *d)); struct.pack_into('<3f', m, DIR - A0, *d)
    st.update(rng=rng, new=rng.choice([-1, 0, 1, 2, 3, 5]), after=rng.choice([-1, 0, 1, 2, 3]), service=rng.choice([0, 1]))
    if rng.random() < .8: st['after'] = abs(st['after'])
    uc.mem_write(A0, bytes(m)); uc.mem_write(STK, rng.randbytes(0x10000))
    for a in (G1, G2): uc.mem_write(a, bytes([rng.choice([0, 1, 1])]))
    del log[:]
    for r, v in ((UC_ARM64_REG_X30, END), (UC_ARM64_REG_SP, STK + 0xf000), (UC_ARM64_REG_X0, COMP), (UC_ARM64_REG_X1, ARG if op == 0 else DIR)): uc.reg_write(r, v)
    for i in range(3): uc.reg_write(UC_ARM64_REG_S0 + i, struct.unpack('<I', struct.pack('<f', d[i]))[0])
    try: uc.emu_start((0x82e73160, 0x82e74cc0, 0x82e750f0)[op], END, count=400000)
    except UcError: print('pc %x lr %x op %d' % (uc.reg_read(UC_ARM64_REG_PC), uc.reg_read(UC_ARM64_REG_X30), op), ['%x' % x(i) for i in range(29)], file=sys.stderr); raise
    assert uc.reg_read(UC_ARM64_REG_PC) == END
    out.write(struct.pack('<I3f2i', op, *d, st['new'], st['after']) + bytes(m) + struct.pack('<II', w(0) & 1 if op == 0 else 0, len(log)))
    for i, v in log: out.write(struct.pack('<I5Q', i, *v))
    out.write(bytes(uc.mem_read(A0, SIZE)))
out.close()
tot = {a for lo, hi in OWN for a in range(lo, hi, 4) if struct.unpack_from('<I', img, a - B)[0]}
print('coverage: %d / %d' % (len(tot & seen), len(tot)), file=sys.stderr)
print('unreached: ' + ' '.join('%x' % a for a in sorted(tot - seen)), file=sys.stderr)
