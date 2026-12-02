# Runs the engine's vfx_eset_init (0x8126f660: an effect set's setup) and f_8126ff40 (its emitters that start later) under
# unicorn on random and edge inputs, and writes each case with the engine's results for host_libs.cpp (libs'
# vfx_EmitterSetInit). It runs the linear allocator and the system's callback loops.
# Logging stubs with random results: the functions that find the set's values by name, the GPU heap's and the system
# callbacks' functions, vfx_emitter_init, f_812605c0 (an emitter's end), vfx_boot_effect_hot_b, vfx_attr_buffer_init,
# f_812bcb50 (a GPU buffer's setup) and gfx_buffer_map. The allocator's trace function (its slot +0x50) does nothing.
# The image's PAC instructions are patched to nop / ret.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/vfx_set_init/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 kind, u32 log entries (u32 count, u32 words), the region before and after (SIZE bytes each).
import random, struct, sys
import numpy as np
from unicorn import *
from unicorn.arm64_const import *

B, DATA, SIZE, STUB, VT, STK, END = 0x80000000, 0x10000000, 0x6800, 0x20000000, 0x21000000, 0x400000, 0x500000
img = np.frombuffer(open('work/re/oot/export/image.bin', 'rb').read(), dtype='<u4').copy()
img[(img == 0xd503237f) | (img == 0xd50323ff)] = 0xd503201f
img[img == 0xd65f0fff] = 0xd65f03c0
INIT, PENDING, EMITTER, FINISH, CHANNELS, RECORDS, BUFFER, MAP = (0x8126f660, 0x8126ff40, 0x8125b9c0, 0x812605c0, 0x812ef8c0, 0x812efb80,
                                                                  0x812bcb50, 0x800a8df0)
TRACE, TRACE2, STRLEN, STRNCPY = 0x814e6650, 0x814e6660, None, None
def bl_target(a):
    d = int(img[(a - B) // 4]) & 0x3ffffff
    return a + ((d - (1 << 26) if d >> 25 else d) << 2)
STRNCPY, STRLEN = 0x81463f20, bl_target(0x8126fc8c)
allocator = struct.unpack('<13Q', img.tobytes()[0x8489a260 - B:0x8489a260 - B + 104])
TRACE = allocator[10]
PATCHED = (EMITTER, FINISH, CHANNELS, RECORDS, BUFFER, MAP, TRACE, STRLEN, STRNCPY)
for a in PATCHED: img[(a - B) // 4] = 0xd65f03c0
img = bytearray(img.tobytes())
FUNCS = {'init': (INIT, 567), 'pending': (PENDING, 150)}
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff); uc.mem_write(B, bytes(img))
uc.mem_map(DATA, 0x10000); uc.mem_map(STUB, 0x4000); uc.mem_map(VT, 0x4000); uc.mem_map(STK, 0x20000); uc.mem_map(END, 0x1000)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x1000)
SET, HEAP, CALLBACK = range(3)
for t in range(3):
    for i in range(0x100): uc.mem_write(VT + 0x800 * t + 8 * i, struct.pack('<Q', STUB + 0x1000 * t + 0x10 * i))
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
st = {}
X = [UC_ARM64_REG_X0 + i for i in range(9)]
R = uc.reg_read
def rd(a, n): return bytes(uc.mem_read(a, n))
def words(a, n): return list(struct.unpack('<%dI' % n, rd(a, 4 * n)))
def q(a): return struct.unpack('<Q', rd(a, 8))[0]
def low(v): return v & 0xffffffff
def alloc(a): return words(a + 8, 7) + [rd(a + 0x24, 1)[0]]
def cstr(p):
    b = b''
    while (c := rd(p, 1)) != b'\0': b += c; p += 1
    return b
def text(p, n):
    h = n
    for c in rd(p, n): h = (h * 31 + c) & 0xffffffff
    return h
ESET, SYS, INFO, OWNER, STATE, CTX, GHEAP, EMS, EOWN, SLOTS, ORDER, VAL, CBS, COBJ, EPTR, IDX, EM, MEM, GPU = (
    0, 0x600, 0x1600, 0x1680, 0x1880, 0x1900, 0x1980, 0x19a0, 0x1a00, 0x2a00, 0x2b00, 0x2b40, 0x2bc0, 0x2c00, 0x2c40, 0x2c80, 0x3000,
    0x6000, 0x6400)
EMSIZE = 0xc00
def on_stub(u, addr, size, ud):
    t, slot = (addr - STUB) >> 12, ((addr - STUB) & 0xfff) // 2
    x, rng, log = [R(r) for r in X], st['rng'], st['log']
    ev = [t << 12 | slot, low(x[0])]
    def ret(v): uc.reg_write(X[0], v); log.append(ev + [low(v)])
    if t == SET:
        assert slot in (0x18, 0x28, 0x48), hex(slot)
        v = DATA + VAL + 4 * rng.randrange(0x10)
        r = rng.choice([0, 0, 0, 0, 0, 0, 1, 2, 3] if slot != 0x48 else [0, 0, 0, 1, 2, 3])
        if r == 0: uc.mem_write(x[1], struct.pack('<Q', v))
        ev += [text(x[2], x[3]), low(v)]; ret(r)
    elif t == HEAP: ret({0x38: 0x12345000, 0x58: 7}[slot] + rng.randrange(99))
    else:
        ev += [low(x[1]), low(x[2])] + words(x[3], 16 if slot == 0x18 else 14)
        if slot == 0x18: ev[4 + 13] = 0
        else: ev[4 + 11] = 0
        if slot == 0x30: log.append(ev)
        else: ret(rng.choice(st['ok']))
uc.hook_add(UC_HOOK_CODE, on_stub, begin=STUB, end=STUB + 0x3fff)
def on_patched(u, addr, size, ud):
    x, rng, log, sp = [R(r) for r in X], st['rng'], st['log'], R(UC_ARM64_REG_SP)
    if addr == STRLEN: uc.reg_write(X[0], len(cstr(x[0])))
    elif addr == STRNCPY: uc.mem_write(x[0], cstr(x[1])[:0x100])
    elif addr == CHANNELS:
        v = rng.choice(st['ok']); uc.reg_write(X[0], v)
        log.append([0x9000, low(x[0]), low(x[2]), low(x[3]), low(x[4])] + alloc(x[1]) + [v])
    elif addr == RECORDS:
        v = rng.choice(st['ok']); uc.reg_write(X[0], v)
        log.append([0x9001] + [low(x[i]) for i in (0, 2, 3, 4, 5, 6, 7)] + words(sp, 5) + [low(q(sp + 0x18)), low(q(sp + 0x20))] + alloc(x[1]) + [v])
    elif addr == BUFFER:
        log.append([0x9002, low(x[0]), low(x[1]), low(x[2]), low(x[3]), low(x[4]), low(x[5]), low(x[6]), low(x[7]), low(q(sp)), low(q(sp + 8))])
    elif addr == MAP:
        assert x[0] == DATA + ESET + 0x430
        v = DATA + GPU if rng.random() < 0.95 else 0
        uc.reg_write(X[0], v); log.append([0x9003, words(x[0] + 8, 1)[0], low(v)])
    elif addr == EMITTER:
        v = rng.choice(st['ok']); uc.reg_write(X[0], v)
        log.append([0x9004, low(x[0]), low(x[1]), low(x[3]), low(x[4])] + words(x[2], 26) + [v])
    elif addr == FINISH: log.append([0x9005, low(x[0])])
for a in PATCHED: uc.hook_add(UC_HOOK_CODE, on_patched, begin=a, end=a)
hits = set()
def block(u, addr, size, ud): hits.update(range(addr, addr + size, 4))
for a, c in FUNCS.values(): uc.hook_add(UC_HOOK_BLOCK, block, begin=a, end=a + 4 * c - 1)

def make(rng, kind):
    d = bytearray(rng.randbytes(SIZE))
    def Q(o, v): struct.pack_into('<Q', d, o, v & (2**64 - 1))
    def w(o, v): struct.pack_into('<I', d, o, v & 0xffffffff)
    def f(o, v): struct.pack_into('<f', d, o, v)
    def P(o, v): Q(o, DATA + v)
    Q(ESET, VT); Q(GHEAP, VT + 0x800)
    n = rng.choice([0, 1, 2, 3, 4, 4])
    P(ESET + 0x370, CTX); P(ESET + 0x378, OWNER); P(CTX + 0x40, GHEAP)
    P(ESET + 0x4a8, MEM + rng.choice([0, 8, 0x10])); Q(ESET + 0x4b0, rng.choice([0x400, 0x400, 0x400, 8, 0]))
    w(ESET + 0x60, rng.randrange(5)); w(ESET + 0x1c0 - 0, 0); w(ESET + 0x148 + 0x70, rng.choice([0, 1, 3])); Q(ESET + 0x150, rng.choice([0, 0x40]))
    d[ESET + 0xb4] = rng.choice([0, 1]); d[ESET + 0x410] = rng.choice([0, 1, 1]); Q(ESET + 0x498, rng.choice([0x400, 0x400, 0x400, 0x60]))
    P(ESET + 0x3f8, SLOTS); P(ESET + 0xc0, EPTR); w(ESET + 0xc8, n); P(ESET + 0xd8, ORDER); w(ESET + 0x1c, rng.choice([0, 1, 2, n, n]))
    for o in (0x1a, 0xb1): d[ESET + o] = rng.choice([0, 0, 0, 0, 0, 1])
    f(ESET + 0x390, rng.choice([0.0, 5.0, 5.5, 60.0]))
    P(OWNER + 0x48, STATE); P(OWNER + 0x28, EMS); w(STATE + 0x10, n); w(STATE + 0x5c, rng.choice([0, 0x10, 0x30])); P(OWNER + 0x1e0, IDX)
    w(OWNER + 0x1e8, rng.choice([0, 1, n, n]) if n else rng.choice([0, 0, -1]))
    for i in range(4):
        P(EPTR + 8 * i, EM + EMSIZE * i); P(EMS + 8 * i, EOWN + 0x400 * i); w(IDX + 4 * i, rng.randrange(max(n, 1)))
        Q(EOWN + 0x400 * i + 0x248, rng.choice([0, 0x10, 0x18, 0x40])); Q(EOWN + 0x400 * i + 0x250, rng.choice([1, 8, 0x40]))
        for o in (0x290, 0x2a0): Q(EOWN + 0x400 * i + o, DATA + VAL + 0x40 + 4 * rng.randrange(8) if rng.random() < 0.6 else 0)
        P(SLOTS + 0x30 * i, EM + EMSIZE * i + rng.choice([0, 0x10])); Q(SLOTS + 0x30 * i + 8, rng.randrange(0xb50, 0xc00))
        d[SLOTS + 0x30 * i + 0x20] = rng.choice([0, 1, 1]); w(SLOTS + 0x30 * i + 0x28, rng.choice([0, 1, 5, 6, 60]))
        d[EM + EMSIZE * i + 0x24] = rng.choice([0, 0, 0, 1]); d[EM + EMSIZE * i + 0x25] = rng.choice([0, 0, 0, 1])
    for i in range(0x10): w(VAL + 4 * i, rng.choice([0, 1, 0x100, rng.getrandbits(32)]))
    for i in range(8): w(VAL + 0x40 + 4 * i, rng.choice([0, 0, 1, 5, 60, 0xffffffff]))
    P(INFO + 8, SYS); w(SYS + 0x568, rng.choice([1, 2, 3]))
    for o in (0x9b8, 0x9d0, 0x9e8, 0xa00):
        P(SYS + o, CBS); w(SYS + o + 8, rng.choice([0, 0, 1, 2]))
    for i in range(2): P(CBS + 8 * i, COBJ + 0x10 * i); Q(COBJ + 0x10 * i, VT + 0x1000)
    return d

n = int(sys.argv[2]) if len(sys.argv) > 2 else 3000
rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
with open(sys.argv[1], 'wb') as out:
    out.write(struct.pack('<I', n))
    for i in range(n):
        kind = rng.choice([0, 0, 1])
        d = make(rng, kind)
        uc.mem_write(DATA, bytes(d)); uc.mem_write(STK, bytes([0xa5]) * 0x20000)
        st.update(log=[], rng=rng, ok=rng.choice([[1], [1], [1], [1] * 6 + [0]]))
        for k in range(29): uc.reg_write(UC_ARM64_REG_X0 + k, 0)
        uc.reg_write(X[0], DATA + ESET); uc.reg_write(X[1], DATA + INFO)
        uc.reg_write(UC_ARM64_REG_SP, STK + 0x18000); uc.reg_write(UC_ARM64_REG_X30, END); uc.ctl_flush_tb()
        uc.emu_start((INIT, PENDING)[kind], END, count=200000)
        assert R(UC_ARM64_REG_PC) == END, hex(R(UC_ARM64_REG_PC))
        if kind == 0: st['log'].append([0x9006, R(X[0]) & 1])
        out.write(struct.pack('<II', kind, len(st['log'])))
        for e in st['log']: out.write(struct.pack('<I%dI' % len(e), len(e), *e))
        out.write(bytes(d) + rd(DATA, SIZE))
NOP = struct.pack('<I', 0xd503201f)
want = set()
for a, c in FUNCS.values():
    for i in range(c):
        if img[a - B + 4 * i:a - B + 4 * i + 4] == bytes(4): break
        if img[a - B + 4 * i:a - B + 4 * i + 4] != NOP: want.add(a + 4 * i)
print('coverage: %d / %d' % (len(want & hits), len(want)), file=sys.stderr)
print('unreached: ' + ' '.join('%x' % a for a in sorted(want - hits)), file=sys.stderr)
