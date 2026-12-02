# Runs the engine's vfx_emitter_init (0x8125b9c0: an emitter's setup) under unicorn on random and edge inputs, and writes
# each case with the engine's results for host_libs.cpp (libs' vfx_EmitterInit). It runs the linear allocator, the channel
# lookup (f_814640c0), the buffer setups, the sorts and the system's callback loops.
# Logging stubs with random results: the functions of the emitter (finding values), modules, renderers, their resources,
# the random source, the GPU heap and the system callbacks (vtable slots), and vfx_boot_effect_hot_b,
# vfx_attr_buffer_init, f_812bcb50 (a GPU buffer's setup), gfx_buffer_map, f_812bd260 (the GPU's alignment; not logged).
# The image's PAC instructions are patched to nop / ret.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/vfx_emitter_init/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 result, u32 alignment, u32 log entries (u32 count, u32 words), the region before and after
# (SIZE bytes each).
import random, struct, sys
import numpy as np
from unicorn import *
from unicorn.arm64_const import *

B, DATA, SIZE, STUB, VT, STK, END = 0x80000000, 0x10000000, 0x8000, 0x20000000, 0x21000000, 0x400000, 0x500000
img = np.frombuffer(open('work/re/oot/export/image.bin', 'rb').read(), dtype='<u4').copy()
img[(img == 0xd503237f) | (img == 0xd50323ff)] = 0xd503201f
img[img == 0xd65f0fff] = 0xd65f03c0
INIT, CHANNELS, RECORDS, BUFFER, MAP, ALIGN = 0x8125b9c0, 0x812ef8c0, 0x812efb80, 0x812bcb50, None, 0x812bd260
MEMCPY, MEMSET = 0x83c62370, 0x83c62360
# gfx_buffer_map: the call at 0x8125d750
MAP = 0x8125d750 + ((int(img[(0x8125d750 - B) // 4]) & 0x3ffffff) << 2) if True else 0
if MAP >= 0x8125d750 + (1 << 27): MAP -= 1 << 28
PATCHED = (CHANNELS, RECORDS, BUFFER, MAP, ALIGN, MEMCPY, MEMSET)
for a in PATCHED: img[(a - B) // 4] = 0xd65f03c0
img = bytearray(img.tobytes())
FUNCS = {'init': (INIT, 2685), 'lookup': (0x814640c0, 48)}
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff); uc.mem_write(B, bytes(img))
uc.mem_map(DATA, 0x10000); uc.mem_map(STUB, 0x10000); uc.mem_map(VT, 0x10000); uc.mem_map(STK, 0x20000); uc.mem_map(END, 0x1000)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x4000)
EMITTER, MODULE, RENDERER, MODRES, RENRES, RANDOM, HEAP, CALLBACK = range(8)
for t in range(8):
    for i in range(0x100): uc.mem_write(VT + 0x800 * t + 8 * i, struct.pack('<Q', STUB + 0x1000 * t + 0x10 * i))
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
st = {}
X = [UC_ARM64_REG_X0 + i for i in range(9)]
R = uc.reg_read
def rd(a, n): return bytes(uc.mem_read(a, n))
def words(a, n): return list(struct.unpack('<%dI' % n, rd(a, 4 * n)))
def q(a): return struct.unpack('<Q', rd(a, 8))[0]
def low(v): return v & 0xffffffff
def fb(x): return struct.unpack('<I', struct.pack('<f', x))[0]
def alloc(a): return words(a + 8, 7) + [rd(a + 0x24, 1)[0]]
def text(p, n):
    h = n
    for c in rd(p, n): h = (h * 31 + c) & 0xffffffff
    return h
EM, SYS, ESET, OWNER, STATE, CTX, INFO, RAND, GHEAP, MRES, RRES, MODS, RENS, CBS, COBJ, VAL, CHAN, DESC, MLIST, RLIST, ATTR, MEM, GPU = (
    0, 0xc00, 0x1c00, 0x1d00, 0x2100, 0x2200, 0x2300, 0x2380, 0x23a0, 0x2400, 0x2480, 0x2500, 0x2600, 0x2700, 0x2740, 0x2800, 0x2900,
    0x2c00, 0x2d00, 0x2d40, 0x2e00, 0x3000, 0x5000)
NAMES = {b'EmissionTimeBased/StartFrame': 0, b'EmissionTimeBased/EmissionDuration': 1, b'EmissionDistanceBased/StartFrame': 2,
         b'EmissionDistanceBased/EmissionDuration': 3}
def on_stub(u, addr, size, ud):
    t, slot = (addr - STUB) >> 12, ((addr - STUB) & 0xfff) // 2
    x, rng, log = [R(r) for r in X], st['rng'], st['log']
    ev = [t << 12 | slot, low(x[0])]
    def ret(v): uc.reg_write(X[0], v); log.append(ev + [low(v)])
    if t == EMITTER:
        name = rd(x[2], x[3])
        ok = NAMES[name] in st['found'] if name in NAMES else rng.random() < 0.8
        v = DATA + VAL + 4 * rng.randrange(0x30) if ok else 0
        if v: uc.mem_write(x[1], struct.pack('<Q', v))
        ev.append(text(x[2], x[3])); log.append(ev + [low(v)])
    elif t in (MODULE, RENDERER):
        base, last = (0x3c8, 0x468) if t == MODULE else (0x448, 0x4c8)
        ok = rng.choice(st['ok'])
        if slot == (0x2b8 if t == MODULE else 0x2c8): uc.reg_write(X[0], words(x[0] + 0x20, 1)[0])
        elif slot == (0x2c0 if t == MODULE else 0x2d0): uc.reg_write(X[0], q(x[0] + 0x30))
        elif base <= slot <= last: ret(q(x[0] + 0x28) >> (slot - base) // 8 & 1)
        elif slot in ((0x310,) if t == MODULE else (0x338,)): ev += words(x[1], 14 if t == MODULE else 12); ret(ok)
        elif slot in ((0x318,) if t == MODULE else (0x340,)):
            ev += words(x[1], 12)
            if t == MODULE: ev.append(rd(x[1] + 0x30, 1)[0])
            else: ev += alloc(q(x[1] + 0x30)) + words(x[1] + 0x38, 8)
            ret(ok)
        elif t == RENDERER and slot == 0x4d0: ev += words(x[1], 14); ret(ok)
        elif slot == (0x320 if t == MODULE else 0x348): log.append(ev + words(x[1], 12))
        elif t == MODULE and slot == 0x398: ret(rng.choice([0, 0, 1]))
        elif slot == 0x288: ev.append(low(x[1])); ret(rng.choice([0, 1, 1, 2]))
        else: raise Exception('slot %d %x' % (t, slot))
    elif t in (MODRES, RENRES):
        if slot == 0x298:
            v = rng.choice([0, 0x10, 0x58, 0x130]); a = rng.choice([1, 8, 0x100])
            uc.reg_write(X[1], a); log.append(ev + [a, v]); uc.reg_write(X[0], v); return
        assert slot == (0x2e8 if t == MODRES else 0x2d0), hex(slot)
        n = 12 if t == MODRES else 14
        ev += words(x[1], n) + alloc(q(x[1] + 4 * n))
        ret(q(x[0] + 8) if rng.choice(st['ok']) else 0)
    elif t == RANDOM:
        assert slot == 0x28
        v = fb(rng.uniform(-1, 1)); uc.reg_write(UC_ARM64_REG_S0, v); log.append(ev + [v])
    elif t == HEAP:
        if slot == 0x10: ev += [low(x[1]), low(x[2])]; ret(rng.choice([0x100, 0x2000, 0, 2**64 - 1] if rng.random() < 0.3 else [0x300]))
        elif slot == 0x38: ret(0x12345000 + rng.randrange(99))
        elif slot == 0x58: ret(rng.randrange(99))
        else: raise Exception('heap')
    else:
        ev += [low(x[1]), low(x[2])] + words(x[3], {0x68: 12, 0x70: 14, 0x90: 14}.get(slot, 12))
        if slot == 0x78: ev.append(rd(x[3] + 0x30, 1)[0])
        if slot in (0x58, 0x80, 0xa8): log.append(ev)
        else: ret(rng.choice(st['ok']))
uc.hook_add(UC_HOOK_CODE, on_stub, begin=STUB, end=STUB + 0xffff)
def on_patched(u, addr, size, ud):
    x, rng, log, sp = [R(r) for r in X], st['rng'], st['log'], R(UC_ARM64_REG_SP)
    if addr == MEMCPY:
        if x[2]: uc.mem_write(x[0], rd(x[1], x[2]))
    elif addr == MEMSET:
        if x[2]: uc.mem_write(x[0], bytes([x[1] & 0xff]) * x[2])
    elif addr == ALIGN: uc.reg_write(X[0], st['align'])
    elif addr == CHANNELS:
        v = rng.choice(st['ok']); uc.reg_write(X[0], v)
        log.append([0x9000, low(x[0]), low(x[2]), low(x[3]), low(x[4])] + alloc(x[1]) + [v])
    elif addr == RECORDS:
        v = rng.choice(st['ok']); uc.reg_write(X[0], v)
        log.append([0x9001] + [low(x[i]) for i in (0, 2, 3, 4, 5, 6, 7)] + words(sp, 5) + [low(q(sp + 0x18)), low(q(sp + 0x20))] + alloc(x[1]) + [v])
    elif addr == BUFFER:
        log.append([0x9002, low(x[0]), low(x[1]), low(x[2]), low(x[3]), low(x[4]), low(x[5]), low(x[6]), low(x[7]), text(q(sp), q(sp + 8))])
    elif addr == MAP:
        assert x[0] == DATA + EM + 0x9c0
        uc.reg_write(X[0], DATA + GPU); log.append([0x9003, words(x[0] + 8, 1)[0]])
for a in PATCHED: uc.hook_add(UC_HOOK_CODE, on_patched, begin=a, end=a)
hits = set()
def block(u, addr, size, ud): hits.update(range(addr, addr + size, 4))
for a, c in FUNCS.values(): uc.hook_add(UC_HOOK_BLOCK, block, begin=a, end=a + 4 * c - 1)

def make(rng):
    d = bytearray(rng.randbytes(SIZE))
    def Q(o, v): struct.pack_into('<Q', d, o, v & (2**64 - 1))
    def w(o, v): struct.pack_into('<I', d, o, v & 0xffffffff)
    def f(o, v): struct.pack_into('<f', d, o, v)
    def P(o, v): Q(o, DATA + v)
    def obj(o, t): Q(o, VT + 0x800 * t)
    obj(EM, EMITTER); obj(RAND, RANDOM); obj(GHEAP, HEAP)
    nm, nr = rng.choice([0, 1, 2, 3, 4, 4]), rng.choice([0, 1, 2, 3, 4])
    for i in range(4):
        o = MODS + 0x40 * i; obj(o, MODULE); w(o + 0x20, rng.choice([-5, 0, 1, 2, 3])); Q(o + 0x28, rng.getrandbits(64)); P(o + 0x30, MRES + 0x20 * i)
        o = RENS + 0x40 * i; obj(o, RENDERER); w(o + 0x20, rng.choice([-5, 0, 1, 2, 3])); Q(o + 0x28, rng.getrandbits(64)); P(o + 0x30, RRES + 0x20 * i)
        obj(MRES + 0x20 * i, MODRES); P(MRES + 0x20 * i + 8, MODS + 0x40 * i); P(MLIST + 8 * i, MRES + 0x20 * i)
        obj(RRES + 0x20 * i, RENRES); P(RRES + 0x20 * i + 8, RENS + 0x40 * i); P(RLIST + 8 * i, RRES + 0x20 * i)
    if rng.random() < 0.02: Q(MLIST + 8 * rng.randrange(4), 0)
    if rng.random() < 0.02: Q(RLIST + 8 * rng.randrange(4), 0)
    # the emitter
    P(EM + 0x68, RAND); P(EM + 0x88, OWNER); d[EM + 0x81] = rng.choice([0, 1]); f(EM + 0xe8, rng.uniform(0, 9))
    for o in (0x530, 0x538, 0x540, 0x558, 0x560): P(EM + o, VAL + 4 * rng.randrange(0x30))
    for o in (0x730, 0x728, 0x738): P(EM + o, VAL)
    for i in range(16): f(EM + 0xac0 + 4 * i, rng.uniform(-9, 9))
    for i in range(0x40): f(VAL + 4 * i, rng.choice([1.0, 0.0, rng.uniform(-200, 200)]))
    if rng.random() < 0.7:
        for i in range(0x40): w(VAL + 4 * i, rng.randrange(100)) if i % 2 else None
    P(EM + 0x128, ATTR); size = rng.choice([0, 4, 0x20, 0x44]); Q(EM + 0x130, size); Q(EM + 0x138, 0x10)
    count = rng.choice([1, 1, 0, 2, 4]); w(EM + 0x150, count); b = rng.randrange(4); w(EM + 0x148, b); w(EM + 0x14c, rng.choice([b, b + 1, b - 1, b - 2, 3]))
    Q(EM + 0xa28, rng.choice([0x1000, 0x1000, 0x100])); d[EM + 0x1b8] = rng.choice([0, 0, 1]); P(EM + 0x1d8, GPU + 0x2000); Q(EM + 0x1c0, 0x100)
    P(EM + 0x2a8, GPU)
    w(EM + 0x198, rng.choice([0, 3])); w(EM + 0x268, rng.choice([0, 12, 14, 14])); d[EM + 0x280] = rng.choice([1, 1, 1, 0]); d[EM + 0x1b0] = 1
    if words_at(d, EM + 0x268) == 0: d[EM + 0x280] = rng.choice([0, 1])
    # the particle channels, larger ids first
    P(EM + 0x250, CHAN); d[EM + 0x260] = rng.choice([1, 1, 1, 1, 0])
    types = [6, 0, 2, 2, 2, 0, 0, 0, 0, 3, 3, 3, 0]
    ids = sorted((rng.getrandbits(60) for _ in range(14)), reverse=True)
    order = list(range(13)); rng.shuffle(order)
    for i, v in enumerate(ids):
        Q(CHAN + 0x30 * i, v); P(CHAN + 0x30 * i + 0x28, DESC + 0x10 * i); Q(DESC + 0x10 * i, v)
        kind, typ = rng.choice([1, 1, 1, 2, 3, 0]), rng.randrange(8)
        if i < 13:
            if rng.random() < 0.9: typ = types[order[i]]
            Q(OWNER + 0x320 + 8 * order[i], v if rng.random() < 0.9 else rng.getrandbits(60))
        w(DESC + 0x10 * i + 8, kind | typ << 2 | rng.getrandbits(20) << 7 | rng.getrandbits(5) << 27)
    # the owner
    P(OWNER + 0x30, STATE); w(OWNER + 0x70, rng.choice([1, 2, 4, 8, -4])); w(OWNER + 0x78, rng.choice([0, 1, 2, 5, 6]))
    w(OWNER + 0x7c, rng.choice([0, 0, 1, 3, 5])); P(OWNER + 0x98, MLIST); w(OWNER + 0xa0, nm); P(OWNER + 0xb0, RLIST); w(OWNER + 0xb8, nr)
    for o in range(0x288, 0x310, 8): Q(OWNER + o, DATA + VAL + 4 * rng.randrange(0x30) if rng.random() < 0.6 else 0)
    known = [bool(q_at(d, OWNER + 0x290 + 8 * i)) for i in range(4)]
    found = rng.choice([{0, 1, 2, 3}, {0, 1}, {2, 3}, {0, 1, 2}, {0, 1, 3}, {0, 2, 3}, {1, 2, 3}])
    have = {i for i in range(4) if known[i]} | found
    if not ({0, 1} <= have or {2, 3} <= have): found = {0, 1, 2, 3}
    w(STATE + 0x7c, rng.choice([0, 0x10, 0x44, -1])); w(STATE + 0x80, rng.choice([0, 0x10, 0x30])); w(STATE + 0x84, rng.choice([1, 1, 2, 3]))
    # the arguments
    P(CTX + 0x40, GHEAP); P(INFO, CTX); P(INFO + 0x18, SYS); P(INFO + 0x20, ESET); P(INFO + 0x30, MEM)
    Q(INFO + 0x38, rng.choice([0x2000] * 12 + [0, rng.randrange(0x400), rng.randrange(0x800)]))
    P(INFO + 0x40, GPU) if rng.random() < 0.5 else Q(INFO + 0x40, 0)
    Q(INFO + 0x58, rng.choice([0x3000] * 6 + [rng.randrange(0x2000)]))
    f(SYS + 0x700, 120.0); w(SYS + 0x568, rng.choice([1, 2, 3, 0]))
    for o in list(range(0xa30, 0xa81, 0x18)) + list(range(0xaa8, 0xaf1, 0x18)) + list(range(0xb20, 0xb69, 0x18)):
        P(SYS + o, CBS); w(SYS + o + 8, rng.choice([0, 0, 1, 2]))
    for i in range(2): P(CBS + 8 * i, COBJ + 0x10 * i); obj(COBJ + 0x10 * i, CALLBACK)
    return d, found
def words_at(d, o): return struct.unpack_from('<I', d, o)[0]
def q_at(d, o): return struct.unpack_from('<Q', d, o)[0]

n = int(sys.argv[2]) if len(sys.argv) > 2 else 3000
rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
good = 0
with open(sys.argv[1], 'wb') as out:
    out.write(struct.pack('<I', n))
    for i in range(n):
        d, found = make(rng)
        uc.mem_write(DATA, bytes(d)); uc.mem_write(STK, bytes([0xa5]) * 0x20000)
        st.update(log=[], rng=rng, found=found, align=rng.choice([0x10, 0x20, 0x100]), ok=rng.choice([[1], [1], [1], [1] * 12 + [0]]))
        for k in range(29): uc.reg_write(UC_ARM64_REG_X0 + k, 0)
        for k in range(32): uc.reg_write(UC_ARM64_REG_Q0 + k, 0)
        for k, v in enumerate((DATA + EM, DATA + OWNER, DATA + INFO, 0x55, 0x66)): uc.reg_write(X[k], v)
        uc.reg_write(UC_ARM64_REG_SP, STK + 0x18000); uc.reg_write(UC_ARM64_REG_X30, END)
        uc.ctl_flush_tb()
        uc.emu_start(INIT, END, count=2000000)
        assert R(UC_ARM64_REG_PC) == END, hex(R(UC_ARM64_REG_PC))
        result = R(X[0]) & 1; good += result
        out.write(struct.pack('<III', result, st['align'], len(st['log'])))
        for e in st['log']: out.write(struct.pack('<I%dI' % len(e), len(e), *e))
        out.write(bytes(d) + rd(DATA, SIZE))
NOP = struct.pack('<I', 0xd503201f)
want = set()
for a, c in FUNCS.values(): want |= {a + 4 * i for i in range(c) if img[a - B + 4 * i:a - B + 4 * i + 4] not in (NOP, bytes(4))}
print('coverage: %d / %d; set up whole: %d of %d' % (len(want & hits), len(want), good, n), file=sys.stderr)
print('unreached: ' + ' '.join('%x' % a for a in sorted(want - hits)), file=sys.stderr)
