# Runs 0: env_cloud_scroll_update 0x803d2500 (with the inherited value 0x803d2730 and its parent 0x83431090 / 0x80a783a0;
# the object's virtual cast logged, it returns [object+0x8]) and 1: ubo_projection_tex_write 0x80426710 (with 0x8353e530)
# under unicorn. A block's virtual +0x28 only returns.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/projection_textures/emu.py <cases.bin> [n] [seed]
# File: u32 n, u64 base, u32 size; per case: u32 op, f32 x 2 (weights), arena before, u32 casts, u64 object each, arena after.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
OWN = [(0x803d2500, 0x803d2724), (0x803d2730, 0x803d278c), (0x83431090, 0x83431130), (0x80a783a0, 0x80a783d0),
       (0x80426710, 0x804268ac), (0x8353e530, 0x8353e57c)]
for lo, hi in OWN:
    for a in range(lo, hi, 4):
        v = struct.unpack_from('<I', img, a - B)[0]
        if v in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
        if v == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
A0, STK, END = 0x10000000, 0x20000000, 0x30000000
CAST, SIZEOF = END + 0x100, END + 0x200
S, WIND, OWNERS, PARAMS, LINKS = A0, A0 + 0x200, A0 + 0x300, A0 + 0x800, A0 + 0x1000
ROOT, LAYOUT, MEMBERS, DATA, M0, M1, SIZE = A0 + 0x1400, A0 + 0x1900, A0 + 0x1a00, A0 + 0x1c00, A0 + 0x2000, A0 + 0x2040, 0x3000
TYPE, GUARD = struct.unpack_from('<Q', img, 0x84cacdf0 - B)[0], struct.unpack_from('<Q', img, 0x84cacdf8 - B)[0]
for a in (0x83c61ca0, 0x83c61cb0): struct.pack_into('<I', img, a - B, 0xd65f03c0)   # (the one-time guard's acquire, release)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff); uc.mem_write(B, bytes(img))
uc.mem_map(A0, SIZE); uc.mem_map(STK, 0x10000); uc.mem_map(END, 0x1000)
for a in (CAST, SIZEOF): uc.mem_write(a, struct.pack('<I', 0xd65f03c0))
casts = []
def cast(*_):
    o = uc.reg_read(UC_ARM64_REG_X0); assert uc.reg_read(UC_ARM64_REG_X1) == TYPE
    casts.append(o); uc.reg_write(UC_ARM64_REG_X0, int.from_bytes(uc.mem_read(o + 8, 8), 'little'))
uc.hook_add(UC_HOOK_CODE, cast, begin=CAST, end=CAST)
uc.mem_write(END + 0x400, struct.pack('<Q', CAST)); uc.mem_write(END + 0x528, struct.pack('<Q', SIZEOF))
seen = set()
for lo, hi in OWN: uc.hook_add(UC_HOOK_BLOCK, lambda u, a, s, d: seen.update(range(a, a + s, 4)), begin=lo, end=hi - 1)
out = open(sys.argv[1], 'wb')
n = int(sys.argv[2]) if len(sys.argv) > 2 else 2000
rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
out.write(struct.pack('<IQI', n, A0, SIZE))
for c in range(n):
    m = bytearray(rng.randbytes(SIZE))
    put = lambda a, v, k=4: m.__setitem__(slice(a - A0, a - A0 + k), (v & ((1 << 8 * k) - 1)).to_bytes(k, 'little'))
    def f(a, lo, hi, k=1):
        for i in range(k): struct.pack_into('<f', m, a - A0 + 4 * i, rng.uniform(lo, hi))
    op = rng.choice([0, 1])
    f(WIND, 0, 3); f(WIND + 4, -60, 60, 2); f(WIND + 0xc, *rng.choice([(-3, 0), (0, 10), (9, 30)])); put(WIND + 0x10, rng.choice([0, 1, 2]), 1); f(WIND + 0x14, -3, 3, 2)
    f(S + 0x24, -1, 1, 2)
    if rng.random() < .1: put(WIND + 0x14, 0xc0000000); put(WIND + 0x18, 0x40000000)
    for k in range(3):
        put(S + 0x30 + 0x60 * k, OWNERS + 0x158 * k, 8); f(S + 0x88 + 0x60 * k, -20, 20); put(OWNERS + 0x158 * k + 0x150, PARAMS + 0x98 * rng.randrange(8), 8)
    for k in range(8):
        # (the chains end: a parameter's parent is one after it)
        p = PARAMS + 0x98 * k; f(p + 0x44, -4, 4); put(p + 0x93, rng.getrandbits(8) & ~1 | (rng.random() < .4), 1); put(p, END + 0x400, 8)
        put(p + 8, PARAMS + 0x98 * rng.randrange(k + 1, 8) if k < 7 and rng.random() < .8 else 0, 8)
        put(p + 0x10, rng.choice([0, 1, 1, 1, 1 << 33]), 8); put(p + 0x18, rng.choice([0] + [LINKS + 0x10 * k] * 5), 8)
        l = LINKS + 0x10 * k; put(l, rng.choice([0] + [p] * 5), 8); g = rng.getrandbits(32); put(l + 0xc, g); put(p + 0x20, g if rng.random() < .8 else g + 1)
    put(ROOT + 0x18, ROOT, 8); put(ROOT + 0x3e0, END + 0x500, 8); put(ROOT + 0x3f0, LAYOUT, 8); put(ROOT + 0x3f8, DATA, 8)
    put(LAYOUT, MEMBERS, 8); put(MEMBERS + 0x40, 4 * rng.randrange(8)); put(MEMBERS + 0x4c, 0x300 + 4 * rng.randrange(8)); put(MEMBERS + 0x46, rng.randrange(8), 1)
    if rng.random() < .5: put(MEMBERS + 0x46, 3, 1)
    weights = (rng.uniform(0, 1), rng.uniform(0, 1))
    uc.mem_write(A0, bytes(m)); uc.mem_write(STK, rng.randbytes(0x10000))
    del casts[:]; uc.mem_write(GUARD, bytes([rng.choice([0, 1, 1])]))
    for r, v in ((UC_ARM64_REG_X30, END), (UC_ARM64_REG_SP, STK + 0xf000), (UC_ARM64_REG_X0, ROOT if op else S), (UC_ARM64_REG_X1, M0 if op else WIND), (UC_ARM64_REG_X2, M1)): uc.reg_write(r, v)
    uc.reg_write(UC_ARM64_REG_S0, struct.unpack('<I', struct.pack('<f', weights[0]))[0]); uc.reg_write(UC_ARM64_REG_S1, struct.unpack('<I', struct.pack('<f', weights[1]))[0])
    uc.emu_start(0x80426710 if op else 0x803d2500, END, count=100000)
    assert uc.reg_read(UC_ARM64_REG_PC) == END
    out.write(struct.pack('<I2f', op, *weights) + bytes(m) + struct.pack('<I', len(casts)) + struct.pack('<%dQ' % len(casts), *casts) + bytes(uc.mem_read(A0, SIZE)))
out.close()
tot = {a for lo, hi in OWN for a in range(lo, hi, 4) if struct.unpack_from('<I', img, a - B)[0]}
print('coverage: %d / %d' % (len(tot & seen), len(tot)), file=sys.stderr)
print('unreached: ' + ' '.join('%x' % a for a in sorted(tot - seen)), file=sys.stderr)
