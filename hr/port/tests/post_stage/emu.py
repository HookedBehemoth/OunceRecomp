# Runs pass_dof_stage 0x8027f550 and pass_bloom_stage 0x8027e6c0 under unicorn; every callee is a stub that logs its
# arguments (the structs it is given with them).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/post_stage/emu.py <cases.bin> [n] [seed]
# File: u32 n, u64 base, u32 size; per case: u32 bloom, u32 flags word, u32 view, 3 x u32 flag, 2 x f32, u32 has texture,
#       arena, u32 log length, log (12 x u64).
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *
B = 0x80000000
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
OWN = [(0x8027e6c0, 0x8027e834), (0x8027f550, 0x8027f6dc)]
for lo, hi in OWN:
    for a in range(lo, hi, 4):
        v = struct.unpack_from('<I', img, a - B)[0]
        if v in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
        if v == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
A0, STK, END = 0x10000000, 0x20000000, 0x30000000
top = [0]
def region(n):
    a = A0 + top[0]; top[0] += (n + 15) & ~15; return a
DOF, VPAR, CTX, BLOOM, STAGE = region(0x1280), region(3 * 0x758), region(0x40), region(0x810), region(0x90)
OPT, VIEW, BUF, DT, TEX, SHAFT = region(0x948), region(0x530), region(0x28), region(0x20), region(0xc0), region(0x300)
SVIEW, SCTX, BCTX, SP, BP, HOLD = region(3 * 0x13f0), region(0x60), region(3 * 0x5a0), region(0x20), region(0x20), region(0x200)
SIZE = (top[0] + 0xfff) & ~0xfff
GFX = END + 0x200
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
x = lambda i: uc.reg_read(UC_ARM64_REG_X0 + i) if i < 29 else 0
w = lambda i: x(i) & 0xffffffff
f = lambda i: uc.reg_read(UC_ARM64_REG_S0 + i)
log, st = [], {}
def L(*v): log.append((list(v) + [0] * 12)[:12])
def init():
    st['draw'] = x(0)
    L(1, w(1), x(2), x(3), x(4), x(5), w(6), w(7), uc.mem_read(uc.reg_read(UC_ARM64_REG_SP), 1)[0], f(0), f(1))
def arg(a):
    q = list(struct.unpack('<7Q', bytes(uc.mem_read(a, 0x38)))); q[4] &= 0xff; return q
def final(): assert x(2) == st['draw']; L(2, x(0), x(1))
STUBS = {0x8027fc80: init, 0x80280270: final, 0x83515de0: lambda: L(3, x(0), x(1), w(2), x(3), w(4), f(0), f(1)),
         0x8026a9e0: lambda: L(4, x(0), x(1), w(2), w(4), *arg(x(3))), 0x8354c2d0: lambda: L(5, x(0), x(1), w(2), 0, *arg(x(3))),
         END + 0x100: lambda: L(6, x(0), w(1))}
for a in STUBS:
    if a >= B: struct.pack_into('<I', img, a - B, 0xd65f03c0)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff); uc.mem_write(B, bytes(img))
uc.mem_map(A0, SIZE); uc.mem_map(STK, 0x10000); uc.mem_map(END, 0x2000)
uc.mem_write(END + 0x100, struct.pack('<I', 0xd65f03c0))
G, = struct.unpack_from('<Q', img, 0x84ca2d60 - B)
uc.mem_write(G, struct.pack('<Q', GFX)); uc.mem_write(0x84d67fd8, struct.pack('<Q', END + 0x100))
for a in STUBS: uc.hook_add(UC_HOOK_CODE, lambda u, a, s, d: STUBS[a](), begin=a, end=a)
seen = set()
for lo, hi in OWN: uc.hook_add(UC_HOOK_BLOCK, lambda u, a, s, d: seen.update(range(a, a + s, 4)), begin=lo, end=hi - 1)
out = open(sys.argv[1], 'wb')
n = int(sys.argv[2]) if len(sys.argv) > 2 else 1000
rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
out.write(struct.pack('<IQI', n, A0, SIZE))
r = rng.random
for c in range(n):
    m = bytearray(rng.randbytes(SIZE))
    put = lambda a, v, k=4: m.__setitem__(slice(a - A0, a - A0 + k), (v & ((1 << 8 * k) - 1)).to_bytes(k, 'little'))
    on = lambda a, p=.85: put(a, 1 if r() < p else rng.choice([0, 2, 3, 0xff]), 1)
    cnt = lambda a: put(a, rng.choice([1, 2, 3]))
    ptrs = lambda a, b, s: [put(a + 8 * k, b + s * k, 8) for k in range(3)]
    view = rng.choice([0, 1, 2, 3, 7, 31, 32, 34]); mask = rng.choice([0xffffffff, rng.getrandbits(32) | 7])
    on(DOF + 0x10e0); put(DOF + 8, mask); put(DOF + 0x18, rng.choice([0, 1, 3, 0xff])); cnt(DOF + 0x5b8); put(DOF + 0x5c0, VPAR, 8)
    cnt(DOF + 0x5c8); put(DOF + 0x5d0, CTX, 8); put(DOF + 0x7c0, rng.choice([0, 0, 1, 1, 2, -1]))
    put(BUF + 0x20, DT, 8); put(DT + 0x18, rng.choice([0, TEX]), 8)
    put(STAGE + 8, OPT, 8); put(STAGE + 0x60, BLOOM if r() < .93 else 0, 8); put(STAGE + 0x78, rng.choice([SHAFT, SHAFT, SHAFT, 0]), 8)
    put(STAGE + 0x88, rng.choice([TEX, TEX, 0]), 8); put(STAGE + 0x50, rng.getrandbits(8) | (r() < .5), 1)
    put(STAGE + 0x58, rng.getrandbits(32) & ~rng.choice([3, 3, 2, 1, 0]))
    for o in (0x8e0, 0x920, 0x940): on(OPT + o)
    on(BLOOM + 0x808); put(BLOOM + 8, mask); put(BLOOM + 0x18, rng.choice([0, 1, 3, 0xff])); cnt(BLOOM + 0x610); put(BLOOM + 0x618, BP, 8); ptrs(BP, BCTX, 0x5a0)
    put(SHAFT + 0x18, rng.choice([0, 1, 3, 0xff])); cnt(SHAFT + 0x2e0); put(SHAFT + 0x2e8, SVIEW, 8); cnt(SHAFT + 0x2f0); put(SHAFT + 0x2f8, SP, 8); ptrs(SP, SCTX, 0x20)
    for k in range(3): on(BCTX + 0x5a0 * k + 0x590); on(SCTX + 0x20 * k + 0x18); put(SVIEW + 0x13f0 * k + 0x12b4, rng.choice([-1, 0, 1, 3]))
    put(VIEW + 8, view, 1); put(VIEW + 0x520, BUF, 8); put(TEX + 0xb8, rng.choice([0x59, 0x5a, 0x5c, 0x5e, 0x5f, rng.randrange(256)]), 1)
    bloom, gf, hast = int(r() < .6), rng.getrandbits(32), int(r() < .9)
    fl = [rng.getrandbits(32) for _ in range(3)]; z = [struct.unpack('<f', struct.pack('<f', rng.uniform(-100, 100)))[0] for _ in range(2)]
    uc.mem_write(A0, bytes(m)); uc.mem_write(GFX + 0x9cc, struct.pack('<I', gf)); uc.mem_write(STK, rng.randbytes(0x10000)); del log[:]
    regs = [STAGE, HOLD, VIEW, TEX if hast else 0] if bloom else [DOF, HOLD, view, BUF, TEX if hast else 0] + fl
    for i, v in enumerate(regs): uc.reg_write(UC_ARM64_REG_X0 + i, v)
    uc.reg_write(UC_ARM64_REG_X30, END); uc.reg_write(UC_ARM64_REG_SP, STK + 0xf000)
    for i in range(2): uc.reg_write(UC_ARM64_REG_S0 + i, struct.unpack('<I', struct.pack('<f', z[i]))[0])
    uc.emu_start(0x8027e6c0 if bloom else 0x8027f550, END, count=5000); assert uc.reg_read(UC_ARM64_REG_PC) == END
    assert bytes(uc.mem_read(A0, SIZE)) == bytes(m)
    out.write(struct.pack('<6I2fI', bloom, gf, view, *fl, *z, hast) + bytes(m) + struct.pack('<I', len(log)) + b''.join(struct.pack('<12Q', *e) for e in log))
out.close()
tot = {a for lo, hi in OWN for a in range(lo, hi, 4) if struct.unpack_from('<I', img, a - B)[0]}
print('coverage: %d / %d' % (len(tot & seen), len(tot)), file=sys.stderr)
print('unreached: ' + ' '.join('%x' % a for a in sorted(tot - seen)), file=sys.stderr)
