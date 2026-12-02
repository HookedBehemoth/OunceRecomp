# Runs the engine's effect simulation functions under unicorn on random and edge inputs, and writes each case with the
# engine's results for host_libs.cpp (libs' vfx_Random, vfx_Particle, vfx_Emission, vfx_EmissionModule, util_TinyMt).
# Kinds: 0 random numbers (vfx_random_seed, then u32 / f32 / signed f32 / unit vector), 1 the particle value setters,
# 2 vfx_particle_slot_alloc, 3 vfx_particle_init_callbacks, 4 vfx_emission_time_calc, 5 its maximum particle count and
# reset, 6 Randomness, 7 EmitterMatrixPerParticle, 8 Vfx2Physics, 9 EmitterShapePoint, 10 vfx_eset_set_matrix.
# Kinds 3 and 4: the modules', renderers' and system callbacks' functions are logging stubs with random results; kind 4
# runs the whole batch too, with the same stubs. The random source is the engine's own (its vtable and
# TinyMT from the image). The image's PAC instructions are patched to nop / ret.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/vfx_emission/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 kind, u32 class, u64 args[6], f32 s0 (as u32), u32 result, f32 results[4], u32 log entries
# (u32 count, u32 words), the region before and after (SIZE bytes each).
import random, struct, sys
import numpy as np
from unicorn import *
from unicorn.arm64_const import *

B, DATA, SIZE, STUB, STK, END = 0x80000000, 0x10000000, 0x6000, 0x20000000, 0x400000, 0x500000
img = np.frombuffer(open('work/re/oot/export/image.bin', 'rb').read(), dtype='<u4').copy()
img[(img == 0xd503237f) | (img == 0xd50323ff)] = 0xd503201f
img[img == 0xd65f0fff] = 0xd65f03c0
img = bytearray(img.tobytes())
BATCH = 0x812618c0
FUNCS = {'seed': (0x814e6a10, 12), 'u32': (0x814e6a60, 2), 'f32': (0x814e6a70, 9), 'signed': (0x814e6ac0, 11),
         'unit': (0x81464180, 91), 'init': (0x850432c0, 39), 'gen': (0x850438b0, 28), 'set_f': (0x805e8ba0, 37),
         'set_i': (0x812eecd0, 12), 'set_3': (0x8003d280, 36), 'set_4': (0x8003c420, 7), 'buf_f': (0x812f0eb0, 17),
         'buf_i': (0x812f1140, 17), 'buf_3': (0x812f0f60, 23), 'buf_4': (0x812f0fc0, 24), 'alloc': (0x81261700, 109),
         'batch': (BATCH, 481), 'time': (0x8128b800, 318), 'max': (0x8128b770, 35), 'reset': (0x8128bd40, 6),
         'random': (0x8127e720, 42), 'matrix': (0x8128d140, 74), 'physics': (0x81281db0, 16), 'point': (0x81282230, 88),
         'eset': (0x8012ba70, 88)}
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff); uc.mem_write(B, bytes(img))
uc.mem_map(DATA, 0x10000); uc.mem_map(STUB, 0x1000); uc.mem_map(STK, 0x20000); uc.mem_map(END, 0x1000)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
st = {}
X = [UC_ARM64_REG_X0 + i for i in range(8)]
R = uc.reg_read
def rd(a, n): return bytes(uc.mem_read(a, n))
def words(a, n): return list(struct.unpack('<%dI' % n, rd(a, 4 * n)))
def fb(x): return struct.unpack('<I', struct.pack('<f', x))[0]
# stubs: 0 count event, 1 batch event, 2 shape, 3 module init, 4 module kill, 5 renderer init, 6 renderer kill,
# 7 system init, 8 system kill
def stub(k): return STUB + 16 * k
def accessor(a):
    w = words(a, 12)
    w[1] = 0                                                  # never written
    return w
def user(a): return words(a, 8)
def on_stub(u, addr, size, ud):
    k = (addr - STUB) // 16
    x, rng = [R(r) for r in X], st['rng']
    ev = [k, x[0] & 0xffffffff]
    if k in (0, 1):
        ev += words(x[1], 11) + [x[2] & 0xffffffff]
        if k == 0:
            v = rng.choice([x[2], x[2], x[2] + 1, 0]) & 0xffffffff
            uc.reg_write(X[0], v); ev.append(v)
    elif k == 2:
        ev += words(x[3], 9) + words(x[3] + 0x28, 5) + words(x[3] + 0x40, 32)
        out = [fb(rng.uniform(-9, 9)) for _ in range(6)]
        v = rng.choice([1, 1, 1, 1, 0])
        uc.mem_write(x[1], struct.pack('<3I', *out[:3])); uc.mem_write(x[2], struct.pack('<3I', *out[3:]))
        uc.reg_write(X[0], v); ev += out + [v]
    elif k in (3, 5, 7):
        ev += accessor(x[1]) + words(x[2], 9) + words(x[2] + 0x28, 38)
        v, ud_ = rng.choice([1, 1, 1, 1, 1, 0]), rng.getrandbits(32)
        slot = struct.unpack('<2Q', rd(x[1] + 0x20, 16))
        new = [fb(rng.uniform(0, 5)), rng.randrange(0, 90)] + [fb(rng.uniform(-9, 9)) for _ in range(13)]
        uc.mem_write(slot[0], struct.pack('<2I', *new[:2])); uc.mem_write(slot[1], struct.pack('<13I', *new[2:]))
        uc.mem_write(x[2] + 0x28, struct.pack('<Q', ud_))
        uc.reg_write(X[0], v); ev += [ud_] + new + [v]
    else:
        ev += accessor(x[1]) + words(x[2], 8)
    st['log'].append(ev)
uc.hook_add(UC_HOOK_CODE, on_stub, begin=STUB, end=STUB + 0x100)
hits = set()
def block(u, addr, size, ud):
    hits.update(range(addr, addr + size, 4))
for a, c in FUNCS.values(): uc.hook_add(UC_HOOK_BLOCK, block, begin=a, end=a + 4 * c - 1)

def call(pc, x, s0=None):
    for i in range(29): uc.reg_write(UC_ARM64_REG_X0 + i, x[i] & (2**64 - 1) if i < len(x) else 0)
    for i in range(32): uc.reg_write(UC_ARM64_REG_Q0 + i, 0)
    if s0 is not None: uc.reg_write(UC_ARM64_REG_S0, fb(s0))
    uc.reg_write(UC_ARM64_REG_NZCV, 0)
    uc.reg_write(UC_ARM64_REG_SP, STK + 0x18000); uc.reg_write(UC_ARM64_REG_X30, END)
    uc.ctl_flush_tb()
    uc.emu_start(pc, END, count=2000000)
    assert R(UC_ARM64_REG_PC) == END, hex(R(UC_ARM64_REG_PC))
    return R(UC_ARM64_REG_X0) & 0xffffffff, R(UC_ARM64_REG_Q0)

# the region
RAND, EM, ESET, SYS, LIFE, CPU, ATTR, MODS, MOBJ, RENS, ROBJ, VTM, VTR, VTC, CBS, COBJ, UDATA, VAL, INFO, ACC, REF, MOD, \
    CBL = (0x40, 0x100, 0xd00, 0x1100, 0x1e00, 0x1f00, 0x2400, 0x3000, 0x3040, 0x3140, 0x3160, 0x3200, 0x3600, 0x3a00,
           0x3c00, 0x3c40, 0x3d00, 0x3e00, 0x4000, 0x4200, 0x4300, 0x4400, 0x4600)
N = 16
EVT = 0x8489a3d8                                              # the engine's random source's vtable
def make(rng, kind):
    d = bytearray(rng.randbytes(SIZE))
    def q(o, v): struct.pack_into('<Q', d, o, v & (2**64 - 1))
    def w(o, v): struct.pack_into('<I', d, o, v & 0xffffffff)
    def f(o, v): struct.pack_into('<f', d, o, v)
    def P(o, v): q(o, DATA + v)
    def vec(o, n=3, s=10.0):
        for i in range(n): f(o + 4 * i, rng.uniform(-s, s))
    def ref(o, srcs, off=None):
        q(o, rng.getrandbits(64)); q(o + 8, rng.randrange(0, 0x30, 4) if off is None else off); w(o + 16, rng.getrandbits(32))
        w(o + 20, rng.choice(srcs))
    q(RAND, EVT)
    for i in range(4): w(RAND + 8 + 4 * i, rng.getrandbits(32))
    FS, IS, VS = [1, 6, 7, 8, 9, 0, 10, 3], [2, 0, 1], [3, 4, 5, 0, 6, 1]
    # the attribute buffer and the slots
    stride, cap = 0x40, rng.choice([1, 2, 5, N, N])
    P(EM + 0x1f8, ATTR); q(EM + 0x208, stride); w(EM + 0x218, rng.randrange(-1, N + 1)); w(EM + 0x21c, rng.randrange(-1, N + 1))
    P(EM + 0x970, LIFE); P(EM + 0x988, CPU); P(EM + 0xf0, UDATA)
    for i in range(stride * N // 4): f(ATTR + 4 * i, rng.choice([0.0, 1.0, -1.0, rng.uniform(-9, 9)]))
    time = rng.choice([0.0, rng.uniform(0, 100), float(rng.randrange(0, 60))])
    f(EM + 0xe8, time)
    for i in range(N):
        f(LIFE + 8 * i, rng.choice([-1.0, time, time - rng.uniform(0, 30), time + 1, 0.0])); w(LIFE + 8 * i + 4, rng.choice([0, 1, 10, 60, 0xfffffff]))
        vec(CPU + 0x34 * i, 13)
        for o in (0x18, 0x1c, 0x20, 0x24): f(CPU + 0x34 * i + o, rng.choice([-1.0, time - rng.uniform(0, 30), rng.random()]))
    P(ACC + 8, EM + 0x1f8); P(ACC + 16, EM + 0x970); P(ACC + 24, EM + 0x988)
    idx = rng.randrange(N); w(ACC, idx); P(ACC + 32, LIFE + 8 * idx); P(ACC + 40, CPU + 0x34 * idx)
    w(EM + 0x7c, cap); w(EM + 0xc8, rng.choice([-1, rng.randrange(cap)])); w(EM + 0xcc, rng.choice([-1, 0]))
    alive = rng.random() < 0.3
    ref(EM + 0x740, [2, 2, 2, 0], 0x30); ref(EM + 0x758, [1, 1, 1, 6, 7, 8, 9, 0, 3, 10], 0x34)
    for i in range(N):                                        # the buffer's birth times and lifespans
        f(ATTR + stride * i + 0x34, rng.choice([-1.0, time - rng.uniform(0, 30)])); w(ATTR + stride * i + 0x30, rng.choice([0, 5, 60]))
    if alive:
        for i in range(N):
            f(LIFE + 8 * i, time); w(LIFE + 8 * i + 4, 50); f(ATTR + stride * i + 0x34, time); w(ATTR + stride * i + 0x30, 50)
            for o in (0x18, 0x1c, 0x20, 0x24): f(CPU + 0x34 * i + o, time)
            if rng.random() < 0.1: w(LIFE + 8 * i + 4, 0)
    def emission():                                           # the batch's objects (kinds 3 and 4)
        nm, nr = rng.randrange(0, 5), rng.randrange(0, 4)
        P(EM + 0x38, MODS); w(EM + 0x40, nm); P(EM + 0x50, RENS); w(EM + 0x58, nr)
        for i in range(5): P(MODS + 8 * i, MOBJ + 0x20 * i); P(MOBJ + 0x20 * i, VTM)
        for i in range(4): P(RENS + 8 * i, ROBJ + 0x20 * i); P(ROBJ + 0x20 * i, VTR)
        for s, k in ((0x3b0, 0), (0x3b8, 1), (0x3c0, 2), (0x358, 3), (0x370, 4)): q(VTM + s, stub(k))
        for s, k in ((0x380, 5), (0x390, 6)): q(VTR + s, stub(k))
        for s, k in ((0xc8, 7), (0xd0, 8)): q(VTC + s, stub(k))
        P(EM + 0x728, VAL + 0x18); d[VAL + 0x18] = rng.choice([0, 1, 2, 3])
        P(SYS + 0xbc8, CBS); w(SYS + 0xbd0, rng.choice([0, 1, 2])); P(SYS + 0xbe0, CBS); w(SYS + 0xbe8, rng.choice([0, 1, 2]))
        for i in range(2): P(CBS + 8 * i, COBJ + 0x10 * i); P(COBJ + 0x10 * i, VTC)
        for o, s in ((0x770, VS), (0x788, VS), (0x7a0, VS)): ref(EM + o, s)
        for o, s in ((0x878, IS), (0x890, FS), (0x8a8, VS), (0x8c0, VS), (0x8d8, VS), (0x8f0, FS), (0x908, FS), (0x920, FS), (0x938, FS)):
            ref(EM + o, s if rng.random() < 0.2 else [0])
    x, s0, cls = [0] * 6, 0.0, 0
    if kind == 0:
        x = [DATA + RAND, rng.choice([0, 1, 0x12345678, rng.getrandbits(32)]), rng.randrange(1, 5)]
        if rng.random() < 0.1: w(RAND + 8, rng.getrandbits(32))
    elif kind == 1:
        x = [DATA + ACC, DATA + REF, DATA + VAL, rng.randrange(4)]
        if x[3] == 3: ref(REF, [0, 1, 5])
        else: ref(REF, [FS, IS, VS][x[3]])
        vec(VAL, 4)
        if rng.random() < 0.3:                                # the value that is there already, or all but one word of it
            off = struct.unpack_from('<Q', d, REF + 8)[0]
            a = ATTR + stride * idx + off
            d[VAL:VAL + 16] = d[a:a + 16]
            if rng.random() < 0.6: f(VAL + 4 * rng.randrange(4), 55.0)
        if rng.random() < 0.05: w(VAL + 4 * rng.randrange(4), 0x7fc00000)
    elif kind == 2:
        x = [DATA + EM, rng.randrange(0, 40)]
        if rng.random() < 0.05: w(EM + 0x7c, rng.choice([0, -1]))
    elif kind == 3:
        emission()
        P(INFO, SYS); P(INFO + 8, ESET); P(INFO + 16, EM); P(INFO + 24, RAND)
        vec(INFO + 0x30, 32)
        x = [DATA + EM, rng.choice([0, -1, 1, 1, 2, 3, 6]), DATA + INFO]
    elif kind == 4:
        emission()
        P(INFO, SYS); P(INFO + 8, ESET); P(INFO + 16, EM); P(INFO + 24, RAND); P(INFO + 0x40, VAL + 4)
        d[VAL + 4] = rng.choice([1, 1, 1, 1, 1, 1, 0, 2])
        P(MOD + 0x30, VAL); cls = rng.choice([0, 1])
        step = rng.choice([1.0, 0.5, 2.0, 4.0]) if cls == 0 else rng.uniform(0.1, 5)
        s0 = step
        num = (lambda a, b: float(rng.randrange(int(a), int(b) + 1))) if cls == 0 else rng.uniform
        f(VAL, rng.choice([num(0, 5), num(0, 2) * 0.25 if cls == 0 else num(0, 1)]))
        f(ESET + 0x394, rng.choice([1.0, 0.5, num(0, 2)])); f(ESET + 0x398, rng.choice([1.0, num(1, 2)]))
        start = rng.choice([0.0, num(0, 10)]); end = start + num(0, 20)
        f(MOD + 0x6c, start); f(MOD + 0x70, end); d[MOD + 0x48] = rng.choice([0, 1]); d[MOD + 0x68] = rng.choice([0, 1])
        t = rng.choice([start, start + num(0, 10), end, max(0.0, start - 1)])
        f(EM + 0xe8, t)
        interval = rng.choice([1.0, 2.0, 4.0, num(1, 8), 0.25])
        f(MOD + 0x50, num(1, 8)); f(MOD + 0x54, rng.choice([0.0, num(0, 6)])); f(MOD + 0x58, rng.choice([0.0, num(0, 100)]))
        f(MOD + 0x5c, interval); f(MOD + 0x60, rng.choice([0.0, rng.choice([0.25, 0.5, 0.75]) if cls == 0 else rng.random()]))
        f(MOD + 0x64, rng.choice([0.0, interval, num(0, 40)]))
        for o in (0x530, 0x538, 0x540, 0x558, 0x560):
            P(EM + o, VAL + 0x40 + (o - 0x530)); vec(VAL + 0x40 + (o - 0x530), 3, 200.0 if o == 0x538 else 5.0)
        vec(EM + 0x548, 3, 1.0); vec(EM + 0x568, 3, 1.0); vec(EM + 0xac0, 16)
        x = [DATA + MOD, DATA + INFO]
    elif kind == 5:
        f(MOD + 0x38, rng.choice([1.0, 0.5, rng.uniform(0, 20)])); d[MOD + 0x48] = rng.choice([0, 1]); d[MOD + 0x49] = rng.choice([0, 1])
        w(MOD + 0x4c, rng.randrange(0, 200)); f(MOD + 0x50, rng.choice([1.0, 2.0, rng.uniform(1, 30)]))
        w(VAL + 8, rng.randrange(0, 300)); d[VAL + 12] = rng.choice([0, 0, 1])
        x = [DATA + MOD, DATA + VAL]
    elif kind in (6, 7, 8):
        P(INFO, SYS); P(INFO + 8, ESET); P(INFO + 16, EM); P(INFO + 24, RAND); vec(INFO + 0x30, 32)
        for c in range(8): f(INFO + 0x30 + 16 * c + 12, 1.0 if c in (3, 7) else 0.0)
        q(MOD + 0x40, EVT)
        for o in (0x60, 0x78, 0x90, 0xa8): ref(MOD + o, FS)
        if kind == 7:
            for o in (0x30, 0x48, 0x60): ref(MOD + o, [0, 1, 5])
        if kind == 8:
            f(MOD + 0x4c, rng.choice([0.0, 1.0, rng.random()])); ref(MOD + 0x80, FS)
        x = [DATA + MOD, DATA + ACC, DATA + INFO]
    elif kind == 9:
        P(INFO + 0x28, RAND); P(MOD + 0x30, VAL); f(VAL, rng.choice([0.0, rng.uniform(0, 20)]))
        x = [DATA + MOD, DATA + REF, DATA + REF + 0x10, DATA + INFO]
    else:
        vec(VAL, 16, rng.choice([1.0, 100.0]))
        for c in range(3):
            if rng.random() < 0.15: d[VAL + 16 * c:VAL + 16 * c + 16] = bytes(16)
        x = [DATA + ESET, DATA + VAL]
    return bytes(d), x, s0, cls

def run(kind, x, s0):
    r, fl = 0, [0, 0, 0, 0]
    if kind == 0:
        call(0x814e6a10, x[:2])
        what = x[2]
        for _ in range(3):
            if what == 1: r, _q = call(0x814e6a60, x[:1])
            else:
                _r, v = call({2: 0x814e6a70, 3: 0x814e6ac0, 4: 0x81464180}[what], x[:1])
                fl = list(struct.unpack('<4I', v.to_bytes(16, 'little')))
                if what != 4: fl = [fl[0], 0, 0, 0]
                else: fl[3] = 0
    elif kind == 1:
        if x[3] == 0: call(0x805e8ba0, [x[0], x[1]], struct.unpack('<f', rd(x[2], 4))[0])
        elif x[3] == 1: call(0x812eecd0, [x[0], x[1], words(x[2], 1)[0]])
        elif x[3] == 2: call(0x8003d280, x[:3])
        else: call(0x8003c420, x[:3])
    elif kind == 2: r, _q = call(0x81261700, x[:2])
    elif kind == 3: r, _q = call(BATCH, [x[0], x[1] & 0xffffffff, x[2]]); r &= 1
    elif kind == 4: call(0x8128b800, x[:2], s0)
    elif kind == 5: r, _q = call(0x8128b770, x[:2]); call(0x8128bd40, x[:1])
    elif kind in (6, 7, 8): r, _q = call({6: 0x8127e720, 7: 0x8128d140, 8: 0x81281db0}[kind], x[:3]); r &= 1
    elif kind == 9: r, _q = call(0x81282230, x[:4]); r &= 1
    else: call(0x8012ba70, x[:2])
    return r, fl

n = int(sys.argv[2]) if len(sys.argv) > 2 else 4400
rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
with open(sys.argv[1], 'wb') as out:
    out.write(struct.pack('<I', n))
    for i in range(n):
        kind = rng.choices(range(11), [2, 3, 3, 5, 5, 1, 1, 1, 1, 1, 1])[0]
        d, x, s0, cls = make(rng, kind)
        uc.mem_write(DATA, d); uc.mem_write(STK, bytes([0xa5]) * 0x20000)
        st.update(log=[], rng=rng)
        r, fl = run(kind, x, s0)
        out.write(struct.pack('<II6QII4I', kind, cls, *[v & (2**64 - 1) for v in (x + [0] * 6)[:6]], fb(s0), r, *fl))
        out.write(struct.pack('<I', len(st['log'])))
        for e in st['log']: out.write(struct.pack('<I%dI' % len(e), len(e), *e))
        out.write(d + rd(DATA, SIZE))
NOP = struct.pack('<I', 0xd503201f)
want = set()
for a, c in FUNCS.values(): want |= {a + 4 * i for i in range(c) if img[a - B + 4 * i:a - B + 4 * i + 4] not in (NOP, bytes(4))}
print('coverage: %d / %d' % (len(want & hits), len(want)), file=sys.stderr)
print('unreached: ' + ' '.join('%x' % a for a in sorted(want - hits)), file=sys.stderr)
