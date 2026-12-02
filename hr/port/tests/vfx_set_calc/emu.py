# Runs the engine's functions for one effect set's frame under unicorn on random and edge inputs, and writes each case
# with the engine's results for host_libs.cpp (libs' vfx_EmitterSetCalc, vfx_EmitterState, vfx_EmitterGpuData).
# Kinds: 0 vfx_calc_job, 1 vfx_calc_a, 2 vfx_calc_b, 3 the set's end (f_80137380), 4 vfx_eset_fade, 5 the set's GPU data
# (f_81270c20), 6 one emitter's (vfx_particle_stream_write), 7 vfx_system_wind_set. Each runs the ones it calls.
# Logging stubs with random results and side effects: the modules', renderers' and system callbacks' functions, and
# vfx_emitter_calc, f_81262600 (kill all; both have their own test, vfx_emitter_calc), vfx_eset_init, f_8126ff40 (the
# emitters that start later), f_812f5340 (the channel update). The system's functions are done here.
# The image's PAC instructions are patched to nop / ret.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/vfx_set_calc/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 kind, f32 step (as u32), u32 args[3], u32 log entries (u32 count, u32 words), the region
# before and after (SIZE bytes each).
import math, random, struct, sys
import numpy as np
from unicorn import *
from unicorn.arm64_const import *

B, DATA, SIZE, STUB, STK, END = 0x80000000, 0x10000000, 0x8000, 0x20000000, 0x400000, 0x500000
img = np.frombuffer(open('work/re/oot/export/image.bin', 'rb').read(), dtype='<u4').copy()
img[(img == 0xd503237f) | (img == 0xd50323ff)] = 0xd503201f
img[img == 0xd65f0fff] = 0xd65f03c0
JOB, CALCA, CALCB, FINISH, FADE, SETGPU, GPU, WIND = (0x8007f340, 0x81270540, 0x812707c0, 0x80137380, 0x8012f6e0, 0x81270c20,
                                                     0x81260600, 0x812ac520)
CALC, KILL, CHANNELS, INIT, PENDING = 0x8125f0e0, 0x81262600, 0x812f5340, 0x8126f660, 0x8126ff40
TICK, SPAN, FMOD, MEMCPY, MEMSET = 0x83c61fd0, 0x83c623e0, 0x83c61d80, 0x83c62370, 0x83c62360
PATCHED = (CALC, KILL, CHANNELS, INIT, PENDING, TICK, SPAN, FMOD, MEMCPY, MEMSET)
for a in PATCHED: img[(a - B) // 4] = 0xd65f03c0
img = bytearray(img.tobytes())
FUNCS = {'job': (JOB, 212), 'a': (CALCA, 155), 'b': (CALCB, 276), 'finish': (FINISH, 41), 'fade': (FADE, 41),
         'setgpu': (SETGPU, 72), 'gpu': (GPU, 620), 'pending': (0x812abbf0, 26), 'wind': (WIND, 2), 'windget': (0x812ac530, 2),
         'setbegin': (0x812adde0, 24), 'setend': (0x812ade40, 24), 'emstate': (0x812ad5e0, 43), 'gpucb': (0x812ad6a0, 24)}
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
# the region
EM, ESET, SYS, MODS, MOBJ, RENS, ROBJ, VTM, VTR, VTC, CBS, COBJ, VAL, INFO, OWNER, LISTS, LIVE, BITS, EMS, ORDER, DRAW, CORES, \
    MASKS, GROUP, COUNTS, RES, ATTR, MAPPED = (
        0x0, 0x3000, 0x3400, 0x4400, 0x4440, 0x4540, 0x4560, 0x4600, 0x4900, 0x4f00, 0x5100, 0x5140, 0x5200, 0x5400, 0x5500,
        0x5700, 0x5800, 0x5900, 0x5940, 0x5980, 0x59c0, 0x5a00, 0x5c00, 0x5d00, 0x5e00, 0x5e80, 0x6000, 0x6400)
EMSIZE = 0xc00
# stubs. Modules: 0 state, 1 GPU write. Renderers: 10 copy, 11 GPU write, 12 second. System: 30 set begin, 31 set end,
# 32 set state, 33 emitter state, 34 GPU write. 40 the channel update, 41 emitter calc, 42 kill all, 43 set init, 44 pending.
MOD_SLOTS = {0x390: 0, 0x378: 1}
REN_SLOTS = {0x2b0: 10, 0x398: 11, 0x4f0: 12}
SYS_SLOTS = {0x170: 30, 0x178: 31, 0xd8: 32, 0xe0: 33, 0xf0: 34}
def stub(k): return STUB + 16 * k
def on_stub(u, addr, size, ud):
    k = (addr - STUB) // 16
    x, rng = [R(r) for r in X], st['rng']
    ev = [k, x[0] & 0xffffffff]
    s0 = R(UC_ARM64_REG_S0)
    if k == 0: ev += [s0] + words(x[1], 9)
    elif k in (1, 11, 12): ev += words(x[1], 9)
    elif k == 10: ev.append(x[1] & 0xffffffff)
    elif k in (30, 31): ev += [x[1] & 0xffffffff] + words(x[2] + 8, 10)
    elif k == 32: ev += [s0, x[1] & 0xffffffff] + words(x[2], 6)
    elif k == 33: ev += [s0, x[1] & 0xffffffff] + words(x[2], 7)
    elif k == 34: ev += [x[1] & 0xffffffff] + words(x[2], 7)
    if k in (0, 32, 33):
        v = rng.choice([0, 0, 0, 0, 2, 2, 1]); uc.reg_write(X[0], v); ev.append(v)
    st['log'].append(ev)
uc.hook_add(UC_HOOK_CODE, on_stub, begin=STUB, end=STUB + 0x400)
def on_patched(u, addr, size, ud):
    x, rng = [R(r) for r in X], st['rng']
    s0 = R(UC_ARM64_REG_S0)
    f0 = struct.unpack('<f', struct.pack('<I', s0))[0]
    if addr == TICK:
        st['tick'] += 1000; uc.reg_write(X[0], st['tick'])
    elif addr == SPAN: uc.reg_write(X[0], x[0] * 3 & (2**64 - 1))
    elif addr == FMOD:
        f1 = struct.unpack('<f', struct.pack('<I', R(UC_ARM64_REG_S1)))[0]
        uc.reg_write(UC_ARM64_REG_S0, fb(math.fmod(f0, f1)))
    elif addr == MEMCPY:
        if x[2]: uc.mem_write(x[0], rd(x[1], x[2]))
    elif addr == MEMSET: uc.mem_write(x[0], bytes([x[1] & 0xff]) * x[2])
    elif addr == CHANNELS: st['log'].append([40, x[0] & 0xffffffff] + words(x[1], 3))
    elif addr == CALC:
        fin, live, mask = rng.choice([0, 0, 1]), rng.randrange(50), rng.getrandbits(32)
        uc.mem_write(x[0] + 0xd0, struct.pack('<I', live)); uc.mem_write(x[0] + 0x28, struct.pack('<Q', mask))
        uc.mem_write(x[0] + 0x25, bytes([fin]))
        st['log'].append([41, x[0] & 0xffffffff, s0] + words(x[1], 13) + words(x[1] + 0x38, 3) + [rd(x[1] + 0x50, 1)[0], fin, live, mask])
    elif addr == KILL: st['log'].append([42, x[0] & 0xffffffff] + words(x[1], 13))
    elif addr == INIT:
        v = rng.choice([1, 1, 0]); uc.reg_write(X[0], v)
        st['log'].append([43, x[0] & 0xffffffff, x[1] & 0xffffffff & 0, v])
    elif addr == PENDING:
        v = rng.choice([0, 1])
        uc.mem_write(x[0] + 0x1c, struct.pack('<I', v)); st['log'].append([44, x[0] & 0xffffffff, v])
for a in PATCHED: uc.hook_add(UC_HOOK_CODE, on_patched, begin=a, end=a)
hits = set()
def block(u, addr, size, ud): hits.update(range(addr, addr + size, 4))
for a, c in FUNCS.values(): uc.hook_add(UC_HOOK_BLOCK, block, begin=a, end=a + 4 * c - 1)

def call(pc, x, s0):
    for i in range(29): uc.reg_write(UC_ARM64_REG_X0 + i, x[i] if i < len(x) else 0)
    for i in range(32): uc.reg_write(UC_ARM64_REG_Q0 + i, 0)
    if pc == WIND: uc.reg_write(UC_ARM64_REG_Q0, int.from_bytes(rd(DATA + VAL, 16), 'little'))
    else: uc.reg_write(UC_ARM64_REG_S0, fb(s0))
    uc.reg_write(UC_ARM64_REG_NZCV, 0)
    uc.reg_write(UC_ARM64_REG_SP, STK + 0x18000); uc.reg_write(UC_ARM64_REG_X30, END)
    uc.ctl_flush_tb()
    uc.emu_start(pc, END, count=2000000)
    assert R(UC_ARM64_REG_PC) == END, hex(R(UC_ARM64_REG_PC))

def make(rng, kind):
    d = bytearray(rng.randbytes(SIZE))
    def q(o, v): struct.pack_into('<Q', d, o, v & (2**64 - 1))
    def w(o, v): struct.pack_into('<I', d, o, v & 0xffffffff)
    def f(o, v): struct.pack_into('<f', d, o, v)
    def P(o, v): q(o, DATA + v)
    def vec(o, n=3, s=10.0):
        for i in range(n): f(o + 4 * i, rng.uniform(-s, s))
    ne = rng.choice([0, 1, 2, 3, 4, 4])
    done = rng.random() < 0.3                                  # every emitter finished
    for k in range(4):
        e = EM + k * EMSIZE
        P(EMS + 8 * k, e if k < ne else 0)
        w(e + 0x20, rng.choice([1, 2, 3, 1])); d[e + 0x24] = rng.choice([1, 1, 1, 0])
        d[e + 0x25] = 1 if done else rng.choice([0, 0, 0, 0, 1]); d[e + 0x26] = 0; d[e + 0x80] = rng.choice([0, 1])
        q(e + 0x90, rng.choice([0, 0, 0, DATA + EM])); P(e + 0x88, OWNER + 0x80 * k)
        if rng.random() < 0.2: q(e + 0x88, 0) if kind >= 5 else None
        d[OWNER + 0x80 * k + 0x1b] = rng.choice([0, 1]); P(OWNER + 0x80 * k + 0x30, VAL + 0x100); d[VAL + 0x188] = rng.choice([0, 1, 1])
        if rng.random() < 0.2: q(OWNER + 0x80 * k + 0x30, 0)
        q(e + 0xa0, rng.getrandbits(8)); q(e + 0xa8, rng.getrandbits(8)); q(e + 0x28, rng.getrandbits(8))
        w(e + 0xd0, rng.randrange(0, 9)); f(e + 0xe8, rng.uniform(0, 60)); f(e + 0xe4, rng.uniform(0, 5))
        for o in (0xd4, 0xd8, 0xdc, 0xe0): f(e + o, rng.uniform(0, 5))
        w(e + 0x220, rng.choice([0, 1, 2, 8])); w(e + 0x218, rng.randrange(0, 8)); w(e + 0x21c, rng.randrange(0, 8))
        P(e + 0x38, MODS); P(e + 0x50, RENS); w(e + 0x40, 4); w(e + 0x58, 3)
        at = LISTS + 0x40 * k
        c = rng.choice([0, 0, 1, 2]); P(e + 0x680, at); w(e + 0x688, c); at += 8
        for i in range(8): d[at - 8 + i] = rng.randrange(4)
        for o, m in ((0x578, 3), (0x590, 3), (0x5a8, 4), (0x5c0, 3)):
            P(e + o, at); w(e + o + 8, rng.choice([0, 1, 2, 3]))
            for i in range(4): d[at + i] = rng.randrange(m)
            at += 8
        # the GPU buffers
        if rng.random() < 0.5: P(e + 0x108, VAL + 0x1c0)
        else: q(e + 0x108, 0)
        for o in (0x1b8, 0x288, 0x2e0): d[e + o] = rng.choice([1, 1, 0]); 
        P(e + 0x128, ATTR); b = rng.randrange(0, 0x30, 4); w(e + 0x140, b); w(e + 0x144, rng.choice([b, b + 4, b + 16, b - 4 if b else 0]))
        q(e + 0x1c0, 0x40); P(e + 0x1d8, MAPPED)
        P(e + 0x1f8, ATTR + 0x80); q(e + 0x200, 0x40); q(e + 0x208, 0x20); q(e + 0x290, 0x100); P(e + 0x2a8, MAPPED + 0x200)
        P(e + 0x2c8, LIVE); q(e + 0x2e8, 0x100); P(e + 0x300, MAPPED + 0x600)
        d[e + 0x4f0] = rng.choice([1, 1, 1, 0]); P(e + 0x508, MAPPED + 0xa00); q(e + 0x520, 0x200)
        for i in range(3):
            w(e + 0x110 + 4 * i, rng.choice([0x7fffffff, rng.randrange(8)])); w(e + 0x11c + 4 * i, rng.choice([-1, rng.randrange(8)]))
        for o in (0x530, 0x538, 0x540, 0x558, 0x560):
            P(e + o, VAL + 0x40 + (o - 0x530)); vec(VAL + 0x40 + (o - 0x530), 3, 200.0 if o == 0x538 else 5.0)
        vec(e + 0x548, 3, 1.0); vec(e + 0x568, 3, 1.0); vec(e + 0xac0, 16)
    for i in range(4): P(MODS + 8 * i, MOBJ + 0x20 * i); P(MOBJ + 0x20 * i, VTM)
    for i in range(3): P(RENS + 8 * i, ROBJ + 0x20 * i); P(ROBJ + 0x20 * i, VTR)
    for t, s in ((VTM, MOD_SLOTS), (VTR, REN_SLOTS), (VTC, SYS_SLOTS)):
        for o, k in s.items(): q(t + o, stub(k))
    # the set
    for o, n in ((0x18, 3), (0x19, 1), (0x1a, 1), (0x1b, 1), (0xb1, 1), (0xb2, 1), (0xd0, 1), (0xb5, 1)):
        d[ESET + o] = rng.choice([0, 0, 0, 1])
    if kind >= 5: d[ESET + 0x18] = rng.choice([1, 1, 1, 0])
    else: d[ESET + 0xd0] = rng.choice([0, 1])
    d[ESET + 0x1b] = rng.choice([0, 0, 0, 1]); w(ESET + 0x1c, rng.choice([0, 0, 1])); w(ESET + 0x24, rng.choice([0, 2, 4]))
    if rng.random() < 0.8: P(ESET + 0x48, BITS)
    else: q(ESET + 0x48, 0)
    index = rng.choice([0, 3, 63, 64, 100, 127])
    w(ESET + 0x5c, index if kind < 3 or rng.random() < 0.8 else -1)
    if kind == 2 or kind == 1 or kind == 0: pass
    w(ESET + 0x60, rng.randrange(4))
    P(ESET + 0xc0, EMS); w(ESET + 0xc8, ne); P(ESET + 0xd8, ORDER); P(ESET + 0xf0, DRAW)
    for i in range(4): P(ORDER + 8 * i, EM + EMSIZE * rng.randrange(4)) if rng.random() < 0.8 else q(ORDER + 8 * i, 0)
    q(ESET + 0x358, rng.choice([1, 2, 3])); q(ESET + 0x360, rng.choice([0, 0, 0, 5])); q(ESET + 0x368, rng.choice([0, 0, 0, 5]))
    t = rng.choice([0.0, float(rng.randrange(30)), rng.uniform(0, 30)])
    f(ESET + 0x390, t); f(ESET + 0x3b0, rng.choice([t, t + 1, t + 100, 60.0])); f(ESET + 0x3ac, rng.choice([0.0, 0.0, 0.25, 1.0, 2.0, 2.75, -1.0]))
    q(ESET + 0x38, rng.getrandbits(8)); q(ESET + 0x340, 0); q(ESET + 0x348, 4)
    for o in range(0x3c0, 0x3d4, 4): w(ESET + o, rng.randrange(9))
    vec(ESET + 0x70, 16); vec(ESET + 0x270, 20); vec(ESET + 0x300, 4); vec(ESET + 0x320, 8)
    # the system
    P(SYS + 8, BITS + 0x10); P(SYS + 0x10, BITS); P(SYS + 0x68, CORES); P(SYS + 0x4c0, GROUP); P(SYS + 0x4d8, COUNTS); P(SYS + 0x5b8, RES)
    w(SYS + 0x568, rng.choice([1, 2, 3])); f(SYS + 0x700, rng.choice([60.0, 120.0])); vec(SYS + 0xea0, 4)
    for o in (0xbf8, 0xc10, 0xc40, 0xd78, 0xd90):
        P(SYS + o, CBS); w(SYS + o + 8, rng.choice([0, 0, 1, 2]))
    for i in range(2): P(CBS + 8 * i, COBJ + 0x10 * i); P(COBJ + 0x10 * i, VTC)
    for c in range(2):
        for i in range(6): w(CORES + 0x80 * c + 0x18 + 4 * i, rng.randrange(99))
        w(CORES + 0x80 * c + 0x30, 3)
        for i, o in enumerate((0x38, 0x50, 0x68)): P(CORES + 0x80 * c + o, MASKS + 0x20 * i + 0x60 * c)
        P(GROUP + 0x18 * c, GROUP + 0x40 + 0x60 * c); w(COUNTS + 4 * c, rng.randrange(3))
    vec(VAL, 4); vec(ATTR, 0x100)
    for i in range(0x20): w(LIVE + 4 * i, rng.randrange(99))
    # the arguments
    core = rng.randrange(2)
    q(INFO, rng.getrandbits(32)); P(INFO + 8, SYS); P(INFO + 0x10, GROUP + 0x18 * core); P(INFO + 0x18, COUNTS + 4 * core)
    q(INFO + 0x20, rng.getrandbits(32)); d[INFO + 0x50] = rng.choice([0, 1])
    if kind == 5: P(INFO, SYS)
    if kind == 6:
        P(INFO, SYS); P(INFO + 8, ESET); w(INFO + 0x18, rng.randrange(3))
    a = [core, rng.choice([1, 2, 3, 0xff]), rng.choice([0, 1])]
    if kind >= 3: a[2] = rng.choice([0, 1])
    if kind == 5: a[0] = rng.randrange(3)
    return bytes(d), rng.choice([1.0, 0.5, 0.0, rng.uniform(0, 2)]), a

def run(kind, step, a):
    e, eset, info, sys_ = DATA + EM, DATA + ESET, DATA + INFO, DATA + SYS
    if kind == 0: call(JOB, [sys_, eset, a[1], a[0]], step)
    elif kind == 1: call(CALCA, [eset, info, a[0]], step)
    elif kind == 2: call(CALCB, [eset, info, a[0], a[2]], step)
    elif kind == 3: call(FINISH, [eset, a[2]], step)
    elif kind == 4: call(FADE, [eset, a[2]], step)
    elif kind == 5: call(SETGPU, [eset, a[0], info], step)
    elif kind == 6: call(GPU, [e, info], step)
    else: call(WIND, [sys_], step)

n = int(sys.argv[2]) if len(sys.argv) > 2 else 6000
rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
with open(sys.argv[1], 'wb') as out:
    out.write(struct.pack('<I', n))
    for i in range(n):
        kind = rng.choices(range(8), [8, 6, 6, 2, 2, 5, 4, 1])[0]
        d, step, a = make(rng, kind)
        uc.mem_write(DATA, d); uc.mem_write(STK, bytes([0xa5]) * 0x20000)
        st.update(log=[], rng=rng, tick=0)
        run(kind, step, a)
        out.write(struct.pack('<II3II', kind, fb(step), *a, len(st['log'])))
        for e in st['log']: out.write(struct.pack('<I%dI' % len(e), len(e), *e))
        out.write(d + rd(DATA, SIZE))
NOP = struct.pack('<I', 0xd503201f)
want = set()
for a, c in FUNCS.values(): want |= {a + 4 * i for i in range(c) if img[a - B + 4 * i:a - B + 4 * i + 4] not in (NOP, bytes(4))}
print('coverage: %d / %d' % (len(want & hits), len(want)), file=sys.stderr)
print('unreached: ' + ' '.join('%x' % a for a in sorted(want - hits)), file=sys.stderr)
