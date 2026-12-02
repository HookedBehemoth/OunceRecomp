# Runs the engine's emission by distance and four particle init functions under unicorn on random and edge inputs, and
# writes each case with the engine's results for host_libs.cpp (libs' vfx_ParticleModule).
# Kinds: 0 vfx_emission_distance_calc, 1 vfx_lifetime_particle_init, 2 InheritVelocity's particle init (f_8127dd60),
# 3 vfx_particle_renderer_particle_init, 4 StartingVelocity's particle init (f_8127a980).
# Logging stubs: vfx_particle_init_callbacks (has its own test, vfx_emission) and the lifespan channel f_812c9a90 (a
# random result). modff is done here. The random source is the engine's own.
# The image's PAC instructions are patched to nop / ret.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/vfx_particle_modules/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 kind, f32 step (as u32), u32 class, u32 log entries (u32 count, u32 words), the region
# before and after (SIZE bytes each).
import math, random, struct, sys
import numpy as np
from unicorn import *
from unicorn.arm64_const import *

B, DATA, SIZE, STK, END = 0x80000000, 0x10000000, 0x3000, 0x400000, 0x500000
img = np.frombuffer(open('work/re/oot/export/image.bin', 'rb').read(), dtype='<u4').copy()
img[(img == 0xd503237f) | (img == 0xd50323ff)] = 0xd503201f
img[img == 0xd65f0fff] = 0xd65f03c0
DIST, LIFE_INIT, INHERIT, REND = 0x8128a600, 0x8127d860, 0x8127dd60, 0x81291250
VELOCITY = 0x8127a980
BATCH, CHANNEL = 0x812618c0, 0x812c9a90
w = int(img[(0x8128a72c - B) // 4]); o = w & 0x3ffffff
MODF = 0x8128a72c + 4 * (o - (o >> 25 << 26))
PATCHED = (BATCH, CHANNEL, MODF)
for a in PATCHED: img[(a - B) // 4] = 0xd65f03c0
img = bytearray(img.tobytes())
FUNCS = {'dist': (DIST, 149), 'life': (LIFE_INIT, 65), 'inherit': (INHERIT, 188), 'rend': (REND, 80), 'count': (0x8128a860, 28), 'velocity': (VELOCITY, 681)}
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff); uc.mem_write(B, bytes(img))
uc.mem_map(DATA, 0x10000); uc.mem_map(STK, 0x20000); uc.mem_map(END, 0x1000)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
st = {}
X = [UC_ARM64_REG_X0 + i for i in range(8)]
R = uc.reg_read
def rd(a, n): return bytes(uc.mem_read(a, n))
def words(a, n): return list(struct.unpack('<%dI' % n, rd(a, 4 * n)))
def fb(x): return struct.unpack('<I', struct.pack('<f', x))[0]
def on_patched(u, addr, size, ud):
    x, rng = [R(r) for r in X], st['rng']
    if addr == BATCH:
        st['log'].append([0, x[0] & 0xffffffff, x[1] & 0xffffffff] + words(x[2], 11) + words(x[2] + 0x30, 32))
    elif addr == CHANNEL:
        v = rng.choice([0, 1, 30, rng.randrange(1000)])
        uc.reg_write(X[0], v); st['log'].append([1, x[0] & 0xffffffff] + words(x[1], 3) + [v])
    else:
        f = struct.unpack('<f', struct.pack('<I', R(UC_ARM64_REG_S0)))[0]
        frac, whole = math.modf(f)
        uc.mem_write(x[0], struct.pack('<f', whole)); uc.reg_write(UC_ARM64_REG_S0, fb(frac))
for a in PATCHED: uc.hook_add(UC_HOOK_CODE, on_patched, begin=a, end=a)
hits = set()
def block(u, addr, size, ud): hits.update(range(addr, addr + size, 4))
for a, c in FUNCS.values(): uc.hook_add(UC_HOOK_BLOCK, block, begin=a, end=a + 4 * c - 1)
def call(pc, x, s0):
    for i in range(29): uc.reg_write(UC_ARM64_REG_X0 + i, x[i] if i < len(x) else 0)
    for i in range(32): uc.reg_write(UC_ARM64_REG_Q0 + i, 0)
    uc.reg_write(UC_ARM64_REG_S0, fb(s0)); uc.reg_write(UC_ARM64_REG_NZCV, 0)
    uc.reg_write(UC_ARM64_REG_SP, STK + 0x18000); uc.reg_write(UC_ARM64_REG_X30, END)
    uc.ctl_flush_tb()
    uc.emu_start(pc, END, count=2000000)
    assert R(UC_ARM64_REG_PC) == END, hex(R(UC_ARM64_REG_PC))

RAND, EM, ESET, MOD, INFO, ACC, LIFE, CPU, ATTR, VAL, OWNER = (0x40, 0x100, 0xd00, 0x1200, 0x1500, 0x1700, 0x1800, 0x1900, 0x2000,
                                                               0x2400, 0x2800)
def make(rng, kind):
    d = bytearray(rng.randbytes(SIZE))
    def q(o, v): struct.pack_into('<Q', d, o, v & (2**64 - 1))
    def w(o, v): struct.pack_into('<I', d, o, v & 0xffffffff)
    def f(o, v): struct.pack_into('<f', d, o, v)
    def P(o, v): q(o, DATA + v)
    def vec(o, n=3, s=10.0):
        for i in range(n): f(o + 4 * i, rng.uniform(-s, s))
    def ref(o, srcs, off):
        q(o, rng.getrandbits(64)); q(o + 8, off); w(o + 16, rng.getrandbits(32)); w(o + 20, rng.choice(srcs))
    cls = rng.choice([0, 1])                                   # 0: numbers whose sums are exact
    num = (lambda a, b: float(rng.randrange(int(a), int(b) + 1))) if cls == 0 else rng.uniform
    def matrix(o):
        for i in range(16): f(o + 4 * i, rng.uniform(-3, 3))
        for c in range(4): f(o + 16 * c + 12, 1.0 if c == 3 else 0.0)
    q(RAND, 0x8489a3d8)
    for i in range(4): w(RAND + 8 + 4 * i, rng.getrandbits(32))
    P(EM + 0x1f8, ATTR); q(EM + 0x208, 0x40); w(EM + 0x218, 5); w(EM + 0x21c, 5)
    P(EM + 0x970, LIFE); P(EM + 0x988, CPU); vec(ATTR, 0x100)
    for i in range(8): vec(CPU + 0x34 * i, 13)
    idx = rng.randrange(8)
    w(ACC, idx); P(ACC + 8, EM + 0x1f8); P(ACC + 16, EM + 0x970); P(ACC + 24, EM + 0x988); P(ACC + 32, LIFE + 8 * idx); P(ACC + 40, CPU + 0x34 * idx)
    for o in (0x18, 0x1c, 0x20, 0x24): f(CPU + 0x34 * idx + o, rng.random())
    P(INFO, 0x3000); P(INFO + 8, ESET); P(INFO + 16, EM); P(INFO + 24, RAND)
    t = rng.choice([0.0, num(0, 20)])
    f(EM + 0xe8, t); P(EM + 0x88, OWNER); d[OWNER + 0x19] = rng.choice([0, 1])
    w(EM + 0x20, rng.choice([1, 2, 3])); w(EM + 0xd0, rng.randrange(0, 6))
    for o in (0xa80, 0xac0, 0xb00): matrix(EM + o)
    matrix(ESET + 0x70)
    if kind in (0, 4):
        for o in (0x530, 0x538, 0x540, 0x558, 0x560):
            P(EM + o, VAL + 0x40 + (o - 0x530)); vec(VAL + 0x40 + (o - 0x530), 3, 200.0 if o == 0x538 else 5.0)
        vec(EM + 0x548, 3, 1.0); vec(EM + 0x568, 3, 1.0)
    if kind == 0:
        P(INFO + 0x40, VAL); d[VAL] = rng.choice([1, 1, 1, 1, 1, 0])
        for i in range(4): P(MOD + 0x30 + 8 * i, VAL + 0x10 + 4 * i)
        f(VAL + 0x10, rng.choice([0.5, 1.0, 5.0, rng.uniform(0.3, 20)])); f(VAL + 0x14, rng.choice([4.0, 30.0, 1000.0]))
        f(VAL + 0x18, rng.choice([0.0, 0.0, 2.0, 50.0])); f(VAL + 0x1c, rng.choice([0.0, 0.0, 1.0, 30.0]))
        d[MOD + 0x50] = rng.choice([0, 1]); w(MOD + 0x54, rng.choice([100, 8, 3]))
        f(MOD + 0x58, rng.choice([0.0, t, t + 1])); f(MOD + 0x5c, rng.choice([t, t + 1, 100.0, t - 1]))
        f(MOD + 0x60, rng.choice([-1.0, 0.0, 0.5, 0.9])); vec(MOD + 0x70, 4); f(MOD + 0x7c, 0.0)
        if rng.random() < 0.4: vec(MOD + 0x70, 3, 30.0)
    elif kind == 1:
        P(MOD + 0x38, VAL + 0x20); P(MOD + 0x58, VAL); f(VAL, rng.choice([0.0, 100.0, 50.0, rng.uniform(0, 100)])); d[MOD + 0x60] = rng.choice([0, 1, 1])
        f(ESET + 0x39c, rng.choice([1.0, 0.5, rng.uniform(0, 3)])); ref(EM + 0x740, [2, 0], 0x30); P(INFO + 0xb0, EM + 0x970)
    elif kind == 2:
        for o in (0x30, 0x70): matrix(INFO + o)
        z = rng.random()
        if z < 0.06: d[INFO + 0x70:INFO + 0x80] = bytes(16)    # no inverse
        P(MOD + 0x30, VAL); P(MOD + 0x38, VAL + 4); f(VAL, rng.choice([1.0, 0.5, rng.uniform(0, 2)])); f(VAL + 4, rng.choice([1.0, 5.0, 1000.0]))
        f(MOD + 0x50, rng.choice([1.0, 0.5, rng.uniform(0.2, 2)])); ref(MOD + 0x58, [4, 4, 0], 0x10)
    elif kind == 4:
        for i in range(6): P(MOD + 0x30 + 8 * i, VAL + 0x200 + 0x10 * i)
        P(MOD + 0x68, VAL + 0x260); d[MOD + 0x60] = rng.choice([0, 0, 1]); ref(MOD + 0x70, [4, 4, 0], 0x10)
        vec(VAL + 0x200, 3); z = rng.random()
        if z < 0.1: d[VAL + 0x200:VAL + 0x20c] = bytes(12)
        elif z < 0.25: struct.pack_into('<3f', d, VAL + 0x200, *rng.choice([(0, 1, 0), (0, -2, 0), (1, 0, 0), (0, 0, -1)]))
        f(VAL + 0x210, rng.choice([0.0, 1.0, rng.uniform(-3, 3)])); f(VAL + 0x220, rng.choice([0.0, 0.0, 1.0, rng.uniform(-3, 3)]))
        vec(VAL + 0x230, 3, rng.choice([0.0, 5.0])); f(VAL + 0x240, rng.choice([1.0, 0.0, rng.uniform(-5, 5)]))
        f(VAL + 0x250, rng.choice([0.0, 0.0, 10.0, 90.0, 180.0, 250.0, rng.uniform(0, 180)])); f(VAL + 0x260, rng.choice([0.0, 50.0, 100.0]))
        if rng.random() < 0.4: struct.pack_into('<3f', d, CPU + 0x34 * idx, 0.0, rng.uniform(-1, 1), rng.choice([0.0, 1e-4]))
        f(ESET + 0x3a0, rng.uniform(0, 2)); f(ESET + 0x3a4, rng.uniform(0, 2))
        if rng.random() < 0.05: d[ESET + 0x70:ESET + 0x80] = bytes(16)
    else:
        P(MOD + 0x1a0, VAL); P(MOD + 0x1a8, VAL + 0x10); P(MOD + 0x1b0, VAL + 0x20); vec(VAL, 3); vec(VAL + 0x10, 3); vec(ESET + 0x2f0, 4)
        a = rng.choice([0.0, 100.0, rng.uniform(0, 100)])
        for i in range(3): f(VAL + 0x20 + 4 * i, a if rng.random() < 0.8 else rng.uniform(0, 100))
        ref(MOD + 0x1b8, [0, 3, 4], 0x10); ref(MOD + 0x1d0, [0, 0, 5], 0x20)
    return bytes(d), rng.choice([1.0, 0.5, 0.0, -1.0, num(0, 2)]), cls

n = int(sys.argv[2]) if len(sys.argv) > 2 else 6000
rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
with open(sys.argv[1], 'wb') as out:
    out.write(struct.pack('<I', n))
    for i in range(n):
        kind = rng.choices(range(5), [5, 2, 4, 2, 7])[0]
        d, step, cls = make(rng, kind)
        uc.mem_write(DATA, d); uc.mem_write(STK, bytes([0xa5]) * 0x20000)
        st.update(log=[], rng=rng)
        m, acc, info = DATA + MOD, DATA + ACC, DATA + INFO
        if kind == 0: call(DIST, [m, info], step)
        else: call((LIFE_INIT, INHERIT, REND, VELOCITY)[kind - 1], [m, acc, info], step)
        out.write(struct.pack('<IIII', kind, fb(step), cls, len(st['log'])))
        for e in st['log']: out.write(struct.pack('<I%dI' % len(e), len(e), *e))
        out.write(d + rd(DATA, SIZE))
NOP = struct.pack('<I', 0xd503201f)
want = set()
for a, c in FUNCS.values(): want |= {a + 4 * i for i in range(c) if img[a - B + 4 * i:a - B + 4 * i + 4] not in (NOP, bytes(4))}
print('coverage: %d / %d' % (len(want & hits), len(want)), file=sys.stderr)
print('unreached: ' + ' '.join('%x' % a for a in sorted(want - hits)), file=sys.stderr)
