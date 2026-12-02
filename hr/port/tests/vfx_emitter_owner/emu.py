# Runs the engine's 0x81267bc0 (an emitter owner's setup) under unicorn on random and edge inputs, and writes each case with
# the engine's results for host_libs.cpp (libs' vfx_EmitterOwner). It runs f_812686a0, f_812687a0 with its sorts, the memory
# size functions, the search for values and channel ids, and the linear allocator.
# Logging stubs with random results: the value finds, the GPU heap, the module factory's two makers, the modules' and
# renderers' Init, IsRateIgnored and particle counts, vfx_boot_effect_hot_b, vfx_attr_buffer_init, f_812723c0, f_812c5600,
# f_812c4fa0 (a shader's slot), f_812bcb50, gfx_buffer_map, vfx_ring_buffer_release. Stubs that answer from their input
# alone: the other module functions, cityhash64 (a short hash), f_812c6510, f_812ef780, f_812bd260 (an alignment).
# The image's PAC instructions are patched to nop / ret.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/vfx_emitter_owner/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 log entries (u32 count, u32 words), the region before and after (SIZE bytes each).
import random, struct, sys
import numpy as np
from unicorn import *
from unicorn.arm64_const import *

B, DATA, SIZE, STUB, VT, STK, END, TEMP = 0x80000000, 0x10000000, 0x2c00, 0x20000000, 0x21000000, 0x400000, 0x500000, 0x600000
img = np.frombuffer(open('work/re/oot/export/image.bin', 'rb').read(), dtype='<u4').copy()
img[(img == 0xd503237f) | (img == 0xd50323ff)] = 0xd503201f
img[img == 0xd65f0fff] = 0xd65f03c0
(CHANNELS, RECORDS, SHADER, GROUP, SLOT, ALIGN, BUFFER, MAP, RELEASE, HASH, MAXINT, EXTRA, STRLEN, STRNCPY, STRNCAT, MEMSET, MEMCPY, NEW,
 DELETE) = (0x812ef8c0, 0x812efb80, 0x812723c0, 0x812c5600, 0x812c4fa0, 0x812bd260, 0x812bcb50, 0x800a8df0, None, 0x80882590, 0x812c6510,
            0x812ef780, 0x83c61ee0, 0x83c61e20, 0x83c623a0, 0x83c62360, 0x83c62370, 0x83488c40, 0x83488de0)
def bl_target(a):
    d = int(img[(a - B) // 4]) & 0x3ffffff
    return a + ((d - (1 << 26) if d >> 25 else d) << 2)
RELEASE = bl_target(0x81268560)
assert bl_target(0x81268510) == MAP
TRACE = struct.unpack('<13Q', img.tobytes()[0x8489a260 - B:0x8489a260 - B + 104])[10]
PATCHED = (CHANNELS, RECORDS, SHADER, GROUP, SLOT, ALIGN, BUFFER, MAP, RELEASE, HASH, MAXINT, EXTRA, STRLEN, STRNCPY, STRNCAT, MEMSET, MEMCPY,
           NEW, DELETE, TRACE)
for a in PATCHED: img[(a - B) // 4] = 0xd65f03c0
img = bytearray(img.tobytes())
ENTRY = 0x81267bc0
FUNCS = ((ENTRY, 691), (0x812686a0, 64), (0x812687a0, 325), (0x81268cb0, 50), (0x81268da0, 32), (0x81268e20, 280), (0x81269280, 375),
         (0x81269860, 60), (0x8125b300, 301), (0x8125b7c0, 122))
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff); uc.mem_write(B, bytes(img))
for a, n in ((DATA, 0x3000), (STUB, 0x6000), (VT, 0x3000), (STK, 0x20000), (END, 0x1000), (TEMP, 0x1000)): uc.mem_map(a, n)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x1800)
OWNER, HEAP, FACTORY, MODULE, RENDERER, TEMPORARY = range(6)
for t in range(6):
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
def text(s):
    h = len(s)
    for c in s: h = (h * 31 + c) & 0xffffffff
    return h
def hash64(s):
    h = len(s)
    for c in s: h = (h * 0x100000001b3 ^ c) & (2**64 - 1)
    return h
def zstr(p): return text(cstr(p))
(OWN, STATE, INFO, CTX, GHEAP, FACT, SYS, SETOWN, TMP, MODS, RENS, DESCS, NAMES, MLIST, RLIST, LAYOUT, CDESC, SNAMES, SKEYS, SHASH, SPANS,
 IDX, VAL, ATTR, MEM, GPU) = (0, 0x400, 0x500, 0x580, 0x600, 0x620, 0x640, 0xbc0, 0xc00, 0xd00, 0x1500, 0x1900, 0x1a00, 0x1c00, 0x1d00,
                              0x1e00, 0x1e40, 0x1f00, 0x1f20, 0x1f60, 0x1f80, 0x1fa0, 0x1fc0, 0x2000, 0x2200, 0x2a00)
def on_stub(u, addr, size, ud):
    t, slot = (addr - STUB) >> 12, ((addr - STUB) & 0xfff) // 2
    x, rng, log = [R(r) for r in X], st['rng'], st['log']
    ev = [t << 12 | slot, low(x[0])]
    def ret(v): uc.reg_write(X[0], v); log.append(ev + [low(v)])
    def table(i): return struct.unpack('<I', rd(x[0] + 0x10 + 4 * i, 4))[0]
    if t == OWNER:
        assert slot in (0x18, 0x28, 0x40, 0x48), hex(slot)
        v, r = DATA + VAL + 4 * rng.randrange(0x10), rng.choice([0, 0, 0, 0, 1, 2, 3])
        if r == 0: uc.mem_write(x[1], struct.pack('<Q', v))
        ev += [text(rd(x[2], x[3])), low(v)]; ret(r)
    elif t == HEAP:
        if slot == 0x10:
            ev += [low(x[1]), low(x[2])]; ret(rng.choice([0x40, 0x100, 0x100, 0, 0x7f0] + [2**64 - 1] * st['bad']))
        else: ret({0x38: 0x12345000, 0x58: 7}[slot] + rng.randrange(99))
    elif t == FACTORY:
        name = cstr(x[1 if slot in (0x10, 0x20) else 2])
        if slot == 0x10: uc.reg_write(X[0], name[0] == ord('M'))
        elif slot == 0x20: uc.reg_write(X[0], name[0] == ord('R'))
        else:
            n = 6 if slot == 0x18 else 5
            ev += [low(v) for v in x[1:n + 1 - (slot == 0x18) + (slot == 0x18)]]
            if slot == 0x18: k = st['mods']; st['mods'] += 1; v = DATA + MODS + 0x100 * k
            else: k = st['rens']; st['rens'] += 1; v = DATA + RENS + 0x100 * k
            if st['bad'] and rng.random() < 0.1: v = 0
            ret(v)
    elif t == MODULE:
        if slot == 0x2b8: ev += [zstr(x[1])] + words(x[2], 14); ret(rng.choice([1] * 8 + [0] * st['bad']))
        elif slot == 0x2d8: uc.reg_write(X[0], q(x[0] + 8))
        elif slot == 0x2b0: uc.reg_write(X[0], table(0)); uc.reg_write(X[1], table(1))
        elif slot == 0x280: uc.reg_write(X[0], table(2))
        elif slot == 0x338: uc.reg_write(X[0], table(3))
        elif slot == 0x330: uc.reg_write(X[0], table(4))
        elif slot == 0x318: ret(rng.randrange(2))
        elif slot in (0x320, 0x328):
            ev += words(x[1], 3) + [rd(x[1] + 12, 1)[0]] + ([low(x[2])] if slot == 0x328 else []); ret(rng.randrange(40))
        else: assert 0, hex(slot)
    elif t == RENDERER:
        if slot == 0x2a0: ev += [zstr(x[1])] + words(x[2], 10); ret(rng.choice([1] * 8 + [0] * st['bad']))
        elif slot == 0x290: uc.reg_write(X[0], table(0)); uc.reg_write(X[1], table(1))
        elif slot == 0x298: uc.reg_write(X[0], table(5)); uc.reg_write(X[1], table(6))
        elif slot == 0x2d8: uc.reg_write(X[0], table(3))
        elif slot == 0x280: uc.reg_write(X[0], table(2))
        else: assert 0, hex(slot)
    else:
        if slot == 0x18: uc.reg_write(X[0], st['temp']); st['temp'] += 0x100
        else: assert slot in (0x10, 0x48, 0x50, 0x60), hex(slot)
uc.hook_add(UC_HOOK_CODE, on_stub, begin=STUB, end=STUB + 0x5fff)
def on_patched(u, addr, size, ud):
    x, rng, log, sp = [R(r) for r in X], st['rng'], st['log'], R(UC_ARM64_REG_SP)
    def ret(v): uc.reg_write(X[0], v)
    if addr == STRLEN: ret(len(cstr(x[0])))
    elif addr == STRNCPY: uc.mem_write(x[0], cstr(x[1])[:x[2]].ljust(x[2], b'\0'))
    elif addr == STRNCAT: uc.mem_write(x[0] + len(cstr(x[0])), cstr(x[1])[:x[2]] + b'\0')
    elif addr == MEMSET: uc.mem_write(x[0], bytes([x[1] & 255]) * x[2])
    elif addr == MEMCPY: uc.mem_write(x[0], rd(x[1], x[2]))
    elif addr == NEW: ret(0)
    elif addr == HASH: ret(hash64(rd(x[0], x[1])))
    elif addr == MAXINT:
        d = q(x[0] + 0x20); uc.mem_write(x[1], rd(d + 8, 8))
    elif addr == EXTRA:
        n, m = words(x[0] + 8, 1)[0], words(x[1] + 8, 1)[0]
        ret(n * 24 + m * 8 + (low(q(x[1])) & 0xff)); uc.reg_write(X[1], 0x20)
    elif addr == ALIGN: ret(0x100 if low(x[1]) == 0x10 else 0x40)
    elif addr == CHANNELS:
        v = rng.choice(st['ok']); ret(v)
        log.append([0x9000, low(x[0]), low(x[2]), low(x[3]), low(x[4])] + alloc(x[1]) + [v])
    elif addr == RECORDS:
        v = rng.choice(st['ok']); ret(v)
        log.append([0x9001] + [low(x[i]) for i in (0, 2, 3, 4, 5, 6, 7)] + words(sp, 5) + [low(q(sp + 0x18)), low(q(sp + 0x20))] + alloc(x[1]) + [v])
    elif addr == BUFFER:
        log.append([0x9002] + [low(v) for v in x[:8]] + [low(q(sp)), low(q(sp + 8))])
    elif addr == MAP:
        log.append([0x9003, words(x[0] + 8, 1)[0], DATA + GPU]); ret(DATA + GPU)
    elif addr == RELEASE: log.append([0x9004, low(x[0])])
    elif addr == SHADER:
        v = rng.choice([0x56780000, 0x56780000, 0x56780000, 0]); ret(v); log.append([0x9005, low(x[0]), low(x[1]), x[1] >> 32, v])
    elif addr == GROUP:
        v = rng.choice([8, 64, 1]); uc.mem_write(x[1], struct.pack('<I', v)); log.append([0x9006, low(x[0]), v])
    elif addr == SLOT:
        assert x[1] == 5
        v = rng.choice([0xff, 0x80, 0, 3, 0x7f]); ret(v); log.append([0x9007, low(x[0]), low(x[2]), text(rd(x[3], x[4])), v])
for a in PATCHED: uc.hook_add(UC_HOOK_CODE, on_patched, begin=a, end=a)
hits = set()
def block(u, addr, size, ud): hits.update(range(addr, addr + size, 4))
for a, c in FUNCS: uc.hook_add(UC_HOOK_BLOCK, block, begin=a, end=a + 4 * c - 1)

def make(rng):
    d = bytearray(rng.randbytes(SIZE))
    def Q(o, v): struct.pack_into('<Q', d, o, v & (2**64 - 1))
    def w(o, v): struct.pack_into('<I', d, o, v & 0xffffffff)
    def P(o, v): Q(o, DATA + v)
    Q(OWN, VT); Q(GHEAP, VT + 0x800); Q(FACT, VT + 0x1000); Q(TMP, VT + 0x2800); Q(TMP + 8, VT + 0x2800)
    P(INFO, CTX); P(INFO + 8, FACT); P(INFO + 0x18, SYS); P(INFO + 0x28, SETOWN); P(INFO + 0x38, SPANS); P(INFO + 0x40, SPANS + 0x10)
    P(INFO + 0x48, MEM + rng.choice([0, 1, 2, 8])); Q(INFO + 0x50, rng.choice([0x700, 0x700, 0x700, 0x700, 0x700, rng.randrange(0x200), 0]))
    P(CTX + 0x30, TMP); P(CTX + 0x40, GHEAP); w(SYS + 0x78, rng.choice([1, 2, 3]))
    w(OWN + 0x1a8 + 0x70, rng.choice([0, 1])); P(OWN + 0x1a8, ATTR); Q(OWN + 0x1b0, rng.choice([0, 0x40, 0x41])); Q(OWN + 0x1b8, 0x10)
    w(OWN + 0x1c8, rng.choice([0, 1, 2])); w(OWN + 0x1cc, rng.choice([-1, 1, 2, 3])); w(OWN + 0x1d0, rng.choice([1, 2, 4, 0]))
    Q(OWN + 0x80, 0); w(OWN + 0x88, 0)   # no compute shader yet
    d[OWN + 0xc8] = rng.choice([0, 1, 1])
    names = [b'M%d' % i for i in range(5)] + [b'R%d' % i for i in range(3)] + [b'X%d' % i for i in range(3)]
    def name(i, s): d[NAMES + 0x20 * i:NAMES + 0x20 * i + len(s) + 1] = s + b'\0'
    for i, s in enumerate(names): name(i, s)
    name(11, b'_0'); name(12, rng.choice([b'_1', b'_00', b'x'])); name(13, rng.choice([b'Emitter', b'e', b'A/LongerEmitterName']))
    P(STATE, NAMES + 0x20 * 13)
    for lst, o, pool, most in ((MLIST, 0x38, [0, 1, 2, 3, 4, 8, 9], 8), (RLIST, 0x48, [5, 6, 7, 10], 4)):
        n, stride = rng.randrange(most), rng.choice([8, 16, 24])
        P(STATE + o, lst); w(STATE + o + 8, n); w(STATE + o + 12, stride)
        for i in range(n): P(lst + stride * i, NAMES + 0x20 * rng.choice(pool))
    for o in (0x18, 0x28):
        P(STATE + o, LAYOUT); w(STATE + o + 8, rng.choice([0, 1, 2, 4])); w(STATE + o + 12, 8)
    own_name = cname(d, NAMES + 0x20 * 13)
    for i in range(4):
        P(LAYOUT + 8 * i, CDESC + 0x10 * i); w(CDESC + 0x10 * i + 8, rng.randrange(400))
        if rng.random() < 0.3: Q(CDESC + 0x10 * i, hash64(own_name + b'/ParticleLifetime/ParticleLifespan'))
    n = rng.choice([0, 0, 1, 2, 3])
    P(STATE + 0x58, SNAMES); P(STATE + 0x60, SKEYS); P(STATE + 0x68, SHASH); w(STATE + 0x70, n); w(STATE + 0x74, rng.choice([8, 16]))
    for i in range(3):
        k = rng.choice([11, 11, 12]); P(SNAMES + 8 * i, NAMES + 0x20 * k)
        Q(SHASH + 8 * i, hash64(b'_0') if rng.random() < 0.6 else 5)
    for o in (0x78, 0x7c, 0x80): w(STATE + o, rng.choice([0, 0x10, 0x30, 0x44]))
    w(STATE + 0x84, rng.choice([0, 1, 1, 2, 2])); w(OWN + 0x70, rng.choice([1, 8, 64, 16]))
    for i in range(2):
        P(SPANS + 0x10 * i, IDX + 0x10 * i); w(SPANS + 0x10 * i + 8, rng.choice([0, 1, 3, 8]))
    for i in range(8):
        o = MODS + 0x100 * i; Q(o, VT + 0x1800); P(o + 8, DESCS + 0x20 * rng.randrange(8))
    for i in range(4): Q(RENS + 0x100 * i, VT + 0x2000)
    for i in range(12):
        o = MODS + 0x100 * i
        for k, v in enumerate((rng.choice([0, 0x10, 0x33]), rng.choice([1, 8, 0x10]), rng.randrange(4), rng.randrange(2), rng.randrange(2),
                               rng.choice([0, 0x40, 0x50]), rng.choice([1, 0x40, 0x100]))): w(o + 0x10 + 4 * k, v)
    for i in range(8): Q(DESCS + 0x20 * i + 0x18, rng.getrandbits(64) if i else rng.getrandbits(33))
    return d
def cname(d, o): return bytes(d[o:d.index(0, o)])

n = int(sys.argv[2]) if len(sys.argv) > 2 else 2000
rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
with open(sys.argv[1], 'wb') as out:
    out.write(struct.pack('<I', n))
    for i in range(n):
        d = make(rng)
        uc.mem_write(DATA, bytes(d)); uc.mem_write(STK, bytes([0xa5]) * 0x20000)
        bad = rng.random() < 0.25
        st.update(log=[], rng=rng, bad=int(bad), ok=[1] * 6 + [0] if bad else [1], mods=0, rens=0, temp=TEMP)
        for k in range(29): uc.reg_write(UC_ARM64_REG_X0 + k, 0)
        for k, v in enumerate((DATA + OWN, DATA + STATE, DATA + INFO, DATA + NAMES + 0x1c0, 9)): uc.reg_write(X[k], v)
        uc.reg_write(UC_ARM64_REG_SP, STK + 0x18000); uc.reg_write(UC_ARM64_REG_X30, END); uc.ctl_flush_tb()
        try: uc.emu_start(ENTRY, END, count=400000)
        except UcError: print("case", i, hex(R(UC_ARM64_REG_PC)), hex(R(UC_ARM64_REG_X30)), [hex(R(X[k])) for k in range(9)]); raise
        assert R(UC_ARM64_REG_PC) == END, hex(R(UC_ARM64_REG_PC))
        st['log'].append([0x9008, R(X[0]) & 1])
        out.write(struct.pack('<I', len(st['log'])))
        for e in st['log']: out.write(struct.pack('<I%dI' % len(e), len(e), *e))
        out.write(bytes(d) + rd(DATA, SIZE))
NOP = struct.pack('<I', 0xd503201f)
want = set()
for a, c in FUNCS:
    for i in range(c):
        if img[a - B + 4 * i:a - B + 4 * i + 4] == bytes(4): break
        if img[a - B + 4 * i:a - B + 4 * i + 4] != NOP: want.add(a + 4 * i)
print('coverage: %d / %d' % (len(want & hits), len(want)), file=sys.stderr)
print('unreached: ' + ' '.join('%x' % a for a in sorted(want - hits)), file=sys.stderr)
