# Runs the projection shadows' engine functions whole under unicorn: 0 proj_shadow_items_update 0x805283d0 (with
# proj_shadow_bias_animate 0x80528860, proj_shadow_bias_rows 0x80528a00 and the shadow mask's 0x836264f0, 0x836265c0,
# 0x83626670), 1 proj_shadow_items_bind 0x83622b50, 2 proj_shadow_item_init 0x80cf8f30. The sines and memcpy are the
# image's. Stubs that only log: the mutex, desc_register_view (a random id), the constructors, the parameters' set-up,
# the one-time guards, the environment objects' virtual functions (cast: [object+0x10]; name: object+0x18).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/projection_shadow/emu.py <cases.bin> [n] [seed]
# File: u32 n, u64 base, u32 size; per case: u32 op, s16 light type, s16 projector type, arena before, u32 log length,
# log (u32 id, 4 x u64, 96 bytes of text), arena after.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
OWN = [(0x805283d0, 0x80528860), (0x80528860, 0x805289f8), (0x80528a00, 0x80528b50), (0x836264f0, 0x836265b4),
       (0x836265c0, 0x83626668), (0x83626670, 0x83626734), (0x83622b50, 0x8362306c), (0x80cf8f30, 0x80cf92d4)]
for lo, hi in OWN:
    for a in range(lo, hi, 4):
        v = struct.unpack_from('<I', img, a - B)[0]
        if v in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
        if v == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
A0, STK, END = 0x10000000, 0x20000000, 0x30000000
CAST, NAME = END + 0x100, END + 0x200
top = [0]
def region(n):
    a = A0 + top[0]; top[0] += (n + 15) & ~15; return a
NS = 4
MOD, PAR, TEX, PROJ, SHAD = region(0xf08), region(0x1f40), region(0x550), region(3 * 0x2e8), region(NS * 0x5d8)
M, SLOTS, ITEMS = region(0xa70), region(0x28 * 8), region(0x80)
MASK, SHAPES, PRE = region(0x600), region(0x2c * 4), region(0x2c * 6)
SET, RANGES, PTRS, OBJ, STR = region(0x38), region(16), region(8 * 16), region(0x40 * 8), region(0x40 * 12)
SIZE = (top[0] + 0xfff) & ~0xfff
VT = END + 0x400
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
rd = lambda a, n: int.from_bytes(uc.mem_read(a, n), 'little')
x = lambda i: uc.reg_read(UC_ARM64_REG_X0 + i)
def cstr(a):
    s = b''
    while True:
        c = bytes(uc.mem_read(a, 1))
        if c == b'\0': return s
        s += c; a += 1
log, st = [], {}
def L(i, *v, text=b''): log.append((i, (list(v) + [0] * 4)[:4], text))
def ret(v): uc.reg_write(UC_ARM64_REG_X0, v)
def reg():
    assert x(0) == M and x(4) == 0x83d07e0a and x(3) == 0 and x(5) & 0xffffffff == 0
    i = st['rng'].getrandbits(32); d = bytes(uc.mem_read(x(1), 32))
    L(3, i, x(2), text=d[:12] + bytes(4) + d[16:]); ret(i)
def param():
    L(8, x(0), x(4), text=cstr(rd(x(1), 8)) + b'|' + cstr(rd(x(2), 8))); assert cstr(rd(x(3), 8)) == b''
def base(): assert x(2) & 0xffffffff == 0; L(5, x(0), text=cstr(rd(x(1), 8)))
def cast(): L(10, x(0), x(1)); st['casts'].add(x(1)); ret(rd(x(0) + 0x10, 8))
STUBS = {0x83c62460: lambda: L(1, x(0)), 0x83c62470: lambda: L(2, x(0)), 0x834bf750: reg, 0x80915c90: base,
         0x80ec8de0: lambda: L(6, x(0)), 0x80cf9b80: lambda: L(7, x(0)), 0x80cfa8f0: lambda: None, 0x80cfcd20: param,
         0x80723d70: lambda: L(9, x(0), x(1), text=cstr(rd(x(2), 8))), CAST: cast,
         NAME: lambda: (L(11, x(0)), ret(x(0) + 0x18))}
GA = lambda n: struct.unpack_from('<Q', img, n - B)[0]
LT, PT, G1, G2 = GA(0x84caa4b8), GA(0x84caa4d0), GA(0x84caa450), GA(0x84caa488)
K1, K2 = GA(0x84caa448), GA(0x84caa480)
# (the guards' acquire and release)
def target(a):
    w = struct.unpack_from('<I', img, a - B)[0]; o = w & 0x3ffffff
    return a + 4 * (o - (1 << 26) if o >> 25 else o)
ACQ, REL = target(0x83622fb0), target(0x83622fd8)
STUBS[ACQ] = lambda: ret(st['rng'].choice([0, 1]))
STUBS[REL] = lambda: None
for a in STUBS:
    if B <= a < B + len(img): struct.pack_into('<I', img, a - B, 0xd65f03c0)
struct.pack_into('<Q', img, 0x84e9fca8 - B, M)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff); uc.mem_write(B, bytes(img))
uc.mem_map(A0, SIZE); uc.mem_map(STK, 0x10000); uc.mem_map(END, 0x1000)
for a in (CAST, NAME): uc.mem_write(a, struct.pack('<I', 0xd65f03c0))
uc.mem_write(VT + 0x58, struct.pack('<Q', CAST)); uc.mem_write(VT + 0xa8, struct.pack('<Q', NAME))
for a in STUBS: uc.hook_add(UC_HOOK_CODE, lambda u, a, s, d: STUBS[a](), begin=a, end=a)
seen = set()
for lo, hi in OWN: uc.hook_add(UC_HOOK_BLOCK, lambda u, a, s, d: seen.update(range(a, a + s, 4)), begin=lo, end=hi - 1)

out = open(sys.argv[1], 'wb')
n = int(sys.argv[2]) if len(sys.argv) > 2 else 2000
rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
out.write(struct.pack('<IQI', n, A0, SIZE))
NAMES = [b'light', b'sun', b'', b'proj0', b'proj1', b'proj']
for c in range(n):
    m = bytearray(rng.randbytes(SIZE))
    def put(a, v, k=4): m[a - A0:a - A0 + k] = (v & ((1 << 8 * k) - 1)).to_bytes(k, 'little')
    def f(a, lo, hi, k=1):
        for i in range(k): struct.pack_into('<f', m, a - A0 + 4 * i, rng.uniform(lo, hi))
    op = rng.choice([0, 0, 0, 1, 1, 2])
    put(MOD + 8, PAR, 8); put(MOD + 0x210, SET, 8); put(MOD + 0x238, TEX, 8); f(MOD + 0x230, 0, 3)
    put(MOD + 0x220, rng.choice([0, MASK, MASK]), 8); put(PAR + 0x840, rng.choice([0, 1, 1, 1, 2]), 1)
    put(MOD + 0xed8, rng.choice([0, 1, 2, 2, 3, 4])); put(MOD + 0xee0, SHAD, 8)
    base_id = rng.choice([0, 3, 100]); cnt = rng.choice([0, 1, 4, 8])
    vid = lambda: rng.choice([-1, -1, base_id, base_id + 1, base_id + 3, base_id + 7, base_id + 9, rng.getrandbits(31)])
    put(M + 0x9f0, cnt); put(M + 0x9f8, SLOTS, 8)
    for k in range(2):
        q = rng.choice([0, 1, 3, 7, 8]); put(M + 0xa00 + 16 * k, q); put(M + 0xa04 + 16 * k, rng.choice([0, q, q + 1, 8])); put(M + 0xa08 + 16 * k, ITEMS + 0x40 * k, 8)
    put(M + 0xa60, rng.choice([0, 1, 2, 0xff]), 1); put(M + 0xa62, base_id, 2)
    for k in range(8): put(SLOTS + 0x28 * k, rng.choice([0, 1, 1, 2, 5, -1]))
    for k in range(2):
        put(TEX + 0x3b8 + 0xc0 * k + 0x68, vid()); put(TEX + 0x538 + 8 * k, rng.choice([0, 1, 1, 1, 1 << 40]), 8)
    for k in range(3):
        p = PROJ + 0x2e8 * k; f(p + 0x2a8, -3, 3, 16); f(p + 0x138, -100, 100, 3); f(p + 0x160, -100, 100, 3)
        z = rng.randrange(8)
        if z == 0: m[p + 0x160 - A0:p + 0x16c - A0] = m[p + 0x138 - A0:p + 0x144 - A0]
        if z == 1: f(p + 0x160, 1e20, 3e20, 3)
    for k in range(NS):
        s = SHAD + 0x5d8 * k
        put(s + 0x498, rng.choice([0] + [PROJ + 0x2e8 * j for j in range(3)] * 2), 8); put(s + 0x228, vid())
        put(s + 0x5d1, rng.choice([0, 1, 1, 1, 2]), 1); f(s + 0x5cc, -2, 2)
        f(s + 0x2b8, -5, 5, 12); f(s + 0x2e8, -1.5, 2.5, 2); f(s + 0x2f0, -7, 7); f(s + 0x2f4, -1, 1, 2); f(s + 0x2fc, -10, 10, 2)
        f(s + 0x380, 0.1, 5, 2); f(s + 0x3a0, -3, 3, 2); f(s + 0x400, -2, 2, 2); f(s + 0x420, -2, 2, 2); f(s + 0x440, -3, 3); f(s + 0x460, -3, 3)
        for o in (0x3c0, 0x3e0): put(s + o, rng.choice([-1, 0, 1, 2, 60, 300]))
    for o in (0x5d0, 0x5e0): put(MASK + o, rng.getrandbits(8) | (rng.random() < .7), 1)
    put(MASK + 8, rng.choice([0, 1, 2, 4, 5])); put(MASK + 0x20, rng.choice([0, 1, 4])); put(MASK + 0x28, SHAPES, 8)
    put(MASK + 0x5e8, rng.choice([-1, 0, 1, 3, 5])); put(MASK + 0x5f0, rng.choice([0, 2, 6])); put(MASK + 0x5f8, PRE, 8)
    for k in range(6):
        if rng.random() < .5: put(PRE + 0x2c * k + 0x14, rng.choice([0, 0x80000000]))
    # the environment objects
    types = rng.choice([0, 1, 2, 3]); put(SET + 0x18, types); put(SET + 0x20, RANGES, 8); put(SET + 0x30, PTRS, 8)
    for k in range(4): put(RANGES + 4 * k, rng.randrange(6), 2); put(RANGES + 4 * k + 2, rng.choice([0, 1, 3, 6]), 2)
    for k in range(16): put(PTRS + 8 * k, OBJ + 0x40 * rng.randrange(8), 8)
    for k in range(12): m[STR + 0x40 * k - A0:STR + 0x40 * k + 0x40 - A0] = rng.choice(NAMES).ljust(0x40, b'\0')
    for k in range(8): put(OBJ + 0x40 * k, VT, 8); put(OBJ + 0x40 * k + 0x10, OBJ + 0x40 * rng.randrange(8), 8); put(OBJ + 0x40 * k + 0x18, STR + 0x40 * rng.randrange(8), 8)
    for j, a in enumerate([MOD + 0x2c8, MOD + 0xe80] + [SHAD + 0x5d8 * k + 0x4a0 for k in range(NS)]):
        put(a + 0x18, STR + 0x40 * rng.randrange(8 if rng.random() < .15 else 12), 8) if rng.random() < .3 else put(a + 0x18, STR + 0x40 * (8 + j % 4), 8)
        put(a + 0x20, rng.choice([0x20, 0x20, 4, 1]))
    if rng.random() < .1: put(MOD + 0xe98, 0x83cfdd43, 8); put(MOD + 0xea0, 1)
    if rng.random() < .1: put(SHAD + 0x4b8, 0x83cfdd43, 8); put(SHAD + 0x4c0, 1)
    if op == 2:
        m[SHAD - A0:SHAD - A0 + 0x5d8] = bytes(0x5d8); put(SHAD + 0x228, -1)
    lt, pt = rng.choice([0, 1, 2, -1]), rng.choice([0, 1, 2, -1])
    uc.mem_write(END + 0x300, struct.pack('<h6xh', lt, pt))
    uc.mem_write(LT, struct.pack('<Q', END + 0x300)); uc.mem_write(PT, struct.pack('<Q', END + 0x308))
    uc.mem_write(G1, bytes([rng.choice([0, 1])])); uc.mem_write(G2, bytes([rng.choice([0, 1])]))
    before = bytes(m)
    uc.mem_write(A0, before); uc.mem_write(STK, rng.randbytes(0x10000))
    del log[:]; st.update(rng=rng, casts=set())
    uc.reg_write(UC_ARM64_REG_X0, SHAD if op == 2 else MOD)
    uc.reg_write(UC_ARM64_REG_X30, END); uc.reg_write(UC_ARM64_REG_SP, STK + 0xf000)
    try: uc.emu_start((0x805283d0, 0x83622b50, 0x80cf8f30)[op], END, count=400000)
    except UcError: print('pc %x op %d' % (uc.reg_read(UC_ARM64_REG_PC), op), ['%x' % x(i) for i in range(29)], file=sys.stderr); raise
    assert uc.reg_read(UC_ARM64_REG_PC) == END
    assert st['casts'] <= {K1, K2}
    out.write(struct.pack('<Ihh', op, lt, pt) + before + struct.pack('<I', len(log)))
    for i, v, t in log: out.write(struct.pack('<I4Q', i, *[K1 == w and 1 or K2 == w and 2 or w for w in v]) + t.ljust(96, b'\0'))
    out.write(bytes(uc.mem_read(A0, SIZE)))
out.close()
tot = {a for lo, hi in OWN for a in range(lo, hi, 4) if struct.unpack_from('<I', img, a - B)[0]}
print('coverage: %d / %d' % (len(tot & seen), len(tot)), file=sys.stderr)
print('unreached: ' + ' '.join('%x' % a for a in sorted(tot - seen)), file=sys.stderr)
