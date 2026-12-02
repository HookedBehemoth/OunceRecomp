# Runs the engine's per-frame functions of one effect emitter under unicorn on random and edge inputs, and writes each
# case with the engine's results for host_libs.cpp (libs' vfx_EmitterCalc, vfx_ParticleCalc).
# Kinds: 0 vfx_emitter_calc, 1 the CPU particles (f_8125ff80), 2 the restart (f_81260460), 3 kill all (f_81262600),
# 4 stop (f_812616b0) and finish (f_812605c0), 5 the modules' state (f_812615c0). Kind 0 runs the others of its tree.
# The modules', renderers' and system callbacks' functions are logging stubs with random results and side effects. The
# channel update f_812f5340 only logs; the system's tick, time span and memset are done here.
# The image's PAC instructions are patched to nop / ret.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/vfx_emitter_calc/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 kind, f32 step (as u32), u32 result, u32 log entries (u32 count, u32 words), the region
# before and after (SIZE bytes each).
import random, struct, sys
import numpy as np
from unicorn import *
from unicorn.arm64_const import *

B, DATA, SIZE, STUB, STK, END = 0x80000000, 0x10000000, 0x6000, 0x20000000, 0x400000, 0x500000
img = np.frombuffer(open('work/re/oot/export/image.bin', 'rb').read(), dtype='<u4').copy()
img[(img == 0xd503237f) | (img == 0xd50323ff)] = 0xd503201f
img[img == 0xd65f0fff] = 0xd65f03c0
CALC, CPUCALC, RESTART, KILL, CHANNELS = 0x8125f0e0, 0x8125ff80, 0x81260460, 0x81262600, 0x812f5340
def target(at):                                               # of a bl
    w = int(img[(at - B) // 4])
    assert w >> 26 == 0x25, hex(at)
    o = w & 0x3ffffff
    return at + 4 * (o - (o >> 25 << 26))
TICK, SPAN, MEMSET = target(0x8125f114), target(0x8125ff30), target(0x8125f600)
for a in (CHANNELS, TICK, SPAN, MEMSET): img[(a - B) // 4] = 0xd65f03c0
img = bytearray(img.tobytes())
FUNCS = {'calc': (CALC, 918), 'cpu': (CPUCALC, 307), 'restart': (RESTART, 82), 'kill': (KILL, 109), 'stop': (0x812616b0, 9),
         'finish': (0x812605c0, 4), 'state': (0x812615c0, 46), 'begin': (0x812adea0, 24), 'end': (0x812adf00, 24)}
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
def accessor(a):
    w = words(a, 12)
    w[1] = 0                                                  # never written
    return w
# the region
EM, ESET, SYS, LIFE, CPU, ATTR, MODS, MOBJ, RENS, ROBJ, VTM, VTR, VTC, CBS, COBJ, UDATA, VAL, INFO, OWNER, LISTS, LIVE = (
    0x100, 0xd40, 0x1140, 0x1f40, 0x2000, 0x2400, 0x3000, 0x3040, 0x3140, 0x3160, 0x3200, 0x3600, 0x3c00, 0x3e00, 0x3e40,
    0x3f00, 0x4000, 0x4200, 0x4300, 0x4500, 0x4600)
N = 16
# stubs. Modules: 0 begin, 1 calc, 2 post, 3 finish, 4 particle pre, 5 particle calc, 6 kill, 7 restart, 8 state.
# Renderers: 10 begin, 11 calc, 12 second, 13 post, 14 second, 15 finish, 16 particle, 17 kill, 18 restart, 19 mask,
# 20 / 21 properties. System: 30 kill, 31 begin, 32 end. 40: the channel update.
MOD_SLOTS = {0x330: 0, 0x338: 1, 0x340: 2, 0x350: 3, 0x360: 4, 0x368: 5, 0x370: 6, 0x388: 7, 0x390: 8}
REN_SLOTS = {0x358: 10, 0x360: 11, 0x4d8: 12, 0x368: 13, 0x4e0: 14, 0x378: 15, 0x388: 16, 0x390: 17, 0x3a8: 18,
             0x3c0: 19, 0x3d8: 20, 0x3e0: 21}
SYS_SLOTS = {0xd0: 30, 0x180: 31, 0x188: 32}
INFO_WORDS = {0: 11, 2: 13, 3: 13, 7: 11, 10: 9, 11: 9, 12: 9, 13: 11, 14: 11, 15: 11, 18: 9}
def stub(k): return STUB + 16 * k
def on_stub(u, addr, size, ud):
    k = (addr - STUB) // 16
    x, rng = [R(r) for r in X], st['rng']
    ev = [k, x[0] & 0xffffffff]
    if k in (0, 1, 2, 5, 4, 8, 10, 11, 12, 13, 14, 16): ev.append(R(UC_ARM64_REG_S0))
    if k in INFO_WORDS: ev += words(x[1], INFO_WORDS[k])
    if k == 7: ev += words(x[1] + 0x30, 6)
    if k == 1:
        ev += words(x[1], 11) + words(x[1] + 0x30, 6)
        v = rng.choice([0] * 12 + [1, 2])                     # finished by the module; the emission turned off
        if v == 1: uc.mem_write(DATA + EM + 0x25, b'\1')
        if v == 2: uc.mem_write(DATA + EM + 0x83, b'\0')
        ev.append(v)
    elif k in (3, 15):
        v = rng.choice([1, 1, 1, 0]); uc.reg_write(X[0], v); ev.append(v)
    elif k in (4, 5, 16):
        ev += accessor(x[1]) + words(x[2], 10 if k == 4 else 16)
        slot = struct.unpack('<2Q', rd(x[1] + 0x20, 16))
        old = struct.unpack('<13f', rd(slot[1], 52))
        s = rng.choice([0.0, 0.0, 0.0, 1e-6, 1e-3, 1.0])
        new = list(old)
        for i in range(3): new[i] += rng.uniform(-s, s)
        m = rng.choice([None, 0.0, 1e-3, 1.0])
        if m is not None:
            for i in range(3): new[3 + i] = rng.uniform(-m, m)
        new = [fb(v) for v in new]
        ud_ = rng.getrandbits(32)
        uc.mem_write(slot[1], struct.pack('<13I', *new)); uc.mem_write(x[2] + (0x20 if k == 4 else 0x38), struct.pack('<Q', ud_))
        ev += new + [ud_]
    elif k in (6, 17, 30): ev += accessor(x[1]) + words(x[2], 8)
    elif k == 8:
        v = rng.choice([0, 0, 0, 2, 2, 1]); uc.reg_write(X[0], v); ev += [x[1] & 0xffffffff, v]
    elif k == 19:
        v = rng.getrandbits(32); uc.reg_write(X[0], v); ev.append(v)
    elif k in (20, 21):
        v = rng.choice([0, 0, 1]); uc.reg_write(X[0], v); ev.append(v)
    elif k in (31, 32): ev += [x[1] & 0xffffffff, x[2] & 0xffffffff]
    st['log'].append(ev)
uc.hook_add(UC_HOOK_CODE, on_stub, begin=STUB, end=STUB + 0x400)
def on_system(u, addr, size, ud):
    x = [R(r) for r in X]
    if addr == TICK:
        st['tick'] += 1000; uc.reg_write(X[0], st['tick'])
    elif addr == SPAN: uc.reg_write(X[0], x[0] * 3 & (2**64 - 1))
    elif addr == MEMSET: uc.mem_write(x[0], bytes([x[1] & 0xff]) * x[2])
    else: st['log'].append([40, x[0] & 0xffffffff] + words(x[1], 3))
for a in (CHANNELS, TICK, SPAN, MEMSET): uc.hook_add(UC_HOOK_CODE, on_system, begin=a, end=a)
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
    return R(X[0]) & 0xffffffff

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
    stride = 0x80
    cap = rng.choice([1, 2, 5, N, N])
    P(EM + 0x1f8, ATTR); q(EM + 0x208, stride); w(EM + 0x218, N); w(EM + 0x21c, -1); d[EM + 0x280] = rng.choice([1, 1, 1, 1, 0])
    P(EM + 0x970, LIFE); P(EM + 0x988, CPU); P(EM + 0xf0, UDATA); P(EM + 0x68, VAL + 0x100)
    vec(ATTR, stride * N // 4)
    time = rng.choice([0.0, rng.uniform(0, 100), float(rng.randrange(0, 60))])
    f(EM + 0xe8, time)
    mode = rng.choice(['mixed', 'mixed', 'alive', 'dead'])
    for i in range(N):
        a, b = {'mixed': (rng.choice([-1.0, time, time - rng.uniform(0, 30), time + 1, 0.0, time - 10, time - 0.5]), rng.choice([0, 1, 10, 60])),
                'alive': (max(0.0, time - rng.uniform(0, 2)), 50), 'dead': (rng.choice([-1.0, 0.0]), 0)}[mode]
        f(LIFE + 8 * i, a); w(LIFE + 8 * i + 4, b)
        vec(CPU + 0x34 * i, 13)
        for o in (0x00, 0x0c):
            if rng.random() < (0.15 if o == 0 else 0.45): d[CPU + 0x34 * i + o:CPU + 0x34 * i + o + 12] = bytes(12)
    tail, head = rng.randrange(cap), rng.randrange(cap)
    if rng.random() < 0.15: tail = head
    if rng.random() < 0.1: tail = head = -1
    w(EM + 0x7c, cap); w(EM + 0xc8, head); w(EM + 0xcc, tail); w(EM + 0xd0, rng.randrange(20))
    P(EM + 0x2c8, LIVE); w(EM + 0x2d0, rng.choice([N, N + 1]))
    if kind == 1 and rng.random() < 0.03: w(EM + 0x7c, 0)
    w(EM + 0x20, rng.choice([1, 1, 2, 2, 3]))
    for o in (0x25, 0x26, 0x27): d[EM + o] = rng.choice([0, 0, 1])
    if kind == 0: d[EM + 0x25] = 0
    if kind in (0, 4): d[EM + 0x26] = rng.choice([0, 1])
    for o in (0x81, 0x82, 0x83): d[EM + o] = rng.choice([0, 0, 1])
    f(EM + 0xc0, rng.choice([0.0, time, time - 20])); f(EM + 0xc4, rng.choice([0.0, time, time - 20]))
    f(EM + 0xdc, rng.uniform(0, 9)); f(EM + 0xe4, rng.uniform(0, 9)); f(EM + 0xec, rng.choice([time, time + 5, time, time + 1]))
    f(EM + 0xd4, 0.3); f(EM + 0xd8, 0.4); f(EM + 0xe0, 0.7)
    q(EM + 0x28, rng.getrandbits(64)); q(EM + 0xa0, rng.getrandbits(8)); q(EM + 0xa8, rng.getrandbits(8))
    if rng.random() < 0.5: P(EM + 0x108, VAL + 0xf0)
    else: q(EM + 0x108, 0)
    P(EM + 0x88, OWNER)
    d[OWNER + 0x19] = rng.choice([0, 1]); d[OWNER + 0x1a] = rng.choice([0, 0, 0, 1]); d[OWNER + 0x1b] = rng.choice([0, 1])
    w(OWNER + 0x74, rng.choice([0, 5, 20, int(time)]))
    # modules, renderers, callbacks
    nm, nr = rng.randrange(0, 5), rng.randrange(0, 4)
    P(EM + 0x38, MODS); w(EM + 0x40, nm); P(EM + 0x50, RENS); w(EM + 0x58, nr)
    for i in range(5): P(MODS + 8 * i, MOBJ + 0x20 * i); P(MOBJ + 0x20 * i, VTM)
    for i in range(4): P(RENS + 8 * i, ROBJ + 0x20 * i); P(ROBJ + 0x20 * i, VTR)
    for t, s in ((VTM, MOD_SLOTS), (VTR, REN_SLOTS), (VTC, SYS_SLOTS)):
        for o, k in s.items(): q(t + o, stub(k))
    at = LISTS
    for o in (0x5f0, 0x608, 0x638, 0x650, 0x680):
        c = rng.randrange(0, nm + 1); P(EM + o, at); w(EM + o + 8, c)
        for i in range(c): d[at + i] = rng.randrange(nm)
        at += 8
    for o in (0x6b0, 0x6c8, 0x6f8):
        c = rng.randrange(0, nr + 1); P(EM + o, at); w(EM + o + 8, c)
        for i in range(c): d[at + i] = rng.randrange(nr)
        at += 8
    for o in (0xbe0, 0xda8, 0xdc0):
        P(SYS + o, CBS); w(SYS + o + 8, rng.choice([0, 0, 1, 2]))
    for i in range(2): P(CBS + 8 * i, COBJ + 0x10 * i); P(COBJ + 0x10 * i, VTC)
    f(SYS + 0x700, rng.choice([60.0, rng.uniform(0, 300)]))
    FS, IS, VS = [1, 0, 0, 10], [2, 0], [3, 4, 5, 0, 0, 0]
    ref(EM + 0x758, [1, 1, 1, 0], 0x34); ref(EM + 0x7a0, VS, 0)
    for o, s, at in ((0x878, IS, 0x38), (0x890, [0, 0, 1], 0x3c), (0x8a8, [0, 0, 3], 0x40), (0x8c0, [0, 0, 4], 0x4c), (0x8d8, [0, 0, 5], 0x58)):
        ref(EM + o, s, at)
    for o in (0x530, 0x538, 0x540, 0x558, 0x560):
        P(EM + o, VAL + 0x40 + (o - 0x530)); vec(VAL + 0x40 + (o - 0x530), 3, 200.0 if o == 0x538 else 5.0)
    vec(EM + 0x548, 3, 1.0); vec(EM + 0x568, 3, 1.0); vec(EM + 0xac0, 16); vec(ESET + 0x70, 16)
    P(INFO, SYS); P(INFO + 8, ESET); P(INFO + 0x10, ESET); w(INFO + 0x40, rng.randrange(99)); d[INFO + 0x50] = rng.choice([0, 1])
    return bytes(d), rng.choice([1.0, 0.5, 0.0, rng.uniform(0, 2)])

def run(kind, step):
    e, info = DATA + EM, DATA + INFO
    if kind == 0: call(CALC, [e, info], step)
    elif kind == 1: call(CPUCALC, [e, info], step)
    elif kind == 2: call(RESTART, [e, info], step)
    elif kind == 3: call(KILL, [e, info], step)
    elif kind == 4: call(0x812616b0 if step < 1 else 0x812605c0, [e], step)
    else: return call(0x812615c0, [e, info], step)
    return 0

n = int(sys.argv[2]) if len(sys.argv) > 2 else 6000
rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
with open(sys.argv[1], 'wb') as out:
    out.write(struct.pack('<I', n))
    for i in range(n):
        kind = rng.choices(range(6), [10, 6, 2, 2, 1, 1])[0]
        d, step = make(rng, kind)
        uc.mem_write(DATA, d); uc.mem_write(STK, bytes([0xa5]) * 0x20000)
        st.update(log=[], rng=rng, tick=0)
        r = run(kind, step)
        out.write(struct.pack('<IIII', kind, fb(step), r, len(st['log'])))
        for e in st['log']: out.write(struct.pack('<I%dI' % len(e), len(e), *e))
        out.write(d + rd(DATA, SIZE))
NOP = struct.pack('<I', 0xd503201f)
want = set()
for a, c in FUNCS.values(): want |= {a + 4 * i for i in range(c) if img[a - B + 4 * i:a - B + 4 * i + 4] not in (NOP, bytes(4))}
print('coverage: %d / %d' % (len(want & hits), len(want)), file=sys.stderr)
print('unreached: ' + ' '.join('%x' % a for a in sorted(want - hits)), file=sys.stderr)
