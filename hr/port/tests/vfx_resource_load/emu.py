# Runs the engine's 0x81272760 (an effect file's load) and its four look-ups under unicorn and writes each case with the
# engine's results for host_libs.cpp, whose head comment has the notes.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/vfx_resource_load/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 log entries (u32 count, u32 words), the region before and after (SIZE bytes each).
import random, struct, sys
import numpy as np
from unicorn import *
from unicorn.arm64_const import *

B, DATA, SIZE, STUB, VT, STK, END, TEMP = 0x80000000, 0x10000000, 0x7000, 0x20000000, 0x21000000, 0x400000, 0x500000, 0x600000
img = np.frombuffer(open('work/re/oot/export/image.bin', 'rb').read(), dtype='<u4').copy()
img[(img == 0xd503237f) | (img == 0xd50323ff)] = 0xd503201f
img[img == 0xd65f0fff] = 0xd65f03c0
TRACE = struct.unpack('<13Q', img.tobytes()[0x8489a260 - B:0x8489a260 - B + 104])[10]
(SETUP, SHADER, RELEASE, OPEN, SIZEOF, MESH, CTOR, SETOWNER, HASH, NUMLL, PRIME, STRLEN, MEMSET, MEMCPY, MEMCMP) = (
    0x81279cd0, 0x81279ec0, 0x81273c00, 0x80792df0, 0x83c62400, 0x812a9700, 0x81271230, 0x81271340, 0x80882590, 0x80881470, 0x83c62410,
    0x83c61ee0, 0x83c62360, 0x83c62370, 0x83c61f00)
PATCHED = (SETUP, SHADER, RELEASE, OPEN, SIZEOF, MESH, CTOR, SETOWNER, HASH, NUMLL, PRIME, STRLEN, MEMSET, MEMCPY, MEMCMP)
NULLED = (TRACE, 0x80792e30)   # the memory pool's setup
for a in PATCHED + NULLED: img[(a - B) // 4] = 0xd65f03c0
img = bytearray(img.tobytes())
ENTRY = 0x81272760
FINDS = (0x81275060, 0x812751a0, 0x812752e0, 0x812753e0)
FUNCS = ((ENTRY, 1320), (0x812749a0, 137), (0x81274cd0, 60), (0x81274e80, 60), (0x81274dc0, 46), (0x81275060, 73), (0x812751a0, 73),
         (0x812752e0, 64), (0x812753e0, 57))
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff); uc.mem_write(B, bytes(img))
for a, n in ((DATA, SIZE), (STUB, 0x1000), (VT, 0x1000), (STK, 0x20000), (END, 0x1000), (TEMP, 0x40000)): uc.mem_map(a, n)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
for i in range(0x100): uc.mem_write(VT + 8 * i, struct.pack('<Q', STUB + 0x10 * i))
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
st = {}
X = [UC_ARM64_REG_X0 + i for i in range(9)]
R = uc.reg_read
def rd(a, n): return bytes(uc.mem_read(a, n))
def words(a, n): return list(struct.unpack('<%dI' % n, rd(a, 4 * n)))
def low(v): return v & 0xffffffff
def cstr(p):
    b = b''
    while (c := rd(p, 1)) != b'\0': b += c; p += 1
    return b
def hash64(s):
    h = len(s)
    for c in s: h = (h * 0x100000001b3 ^ c) & (2**64 - 1)
    return h
def number(p):
    n = 0
    for c in cstr(p):
        if not 48 <= c < 58: break
        n = n * 10 + c - 48
    return n
RES, RDATA, INFO, CTX, HEAP, FACT, SYS, SETS, SHADERS, COMPUTE, TEXTURES, MESHES, FILES, TABLES, STR, MEM = (
    0, 0x200, 0x2c0, 0x300, 0x380, 0x3a0, 0x3c0, 0x400, 0x5a0, 0x680, 0x760, 0x840, 0x900, 0xb00, 0x1800, 0x2800)
# Calls of the allocator from here are the file's own memory. The others are the maps' (0x48 bytes: their heads).
OWN = ((ENTRY, 1320), (0x812749a0, 137), (0x81274cd0, 60), (0x81274e80, 60), (0x81274dc0, 46))
def on_stub(u, addr, size, ud):
    slot = (addr - STUB) // 2
    x, rng, log, lr = [R(r) for r in X], st['rng'], st['log'], R(UC_ARM64_REG_X30)
    own = any(a <= lr < a + 4 * n for a, n in OWN)
    if slot == 0x18 and own and x[1] != 0x48:
        v = (st['mem'] + x[2] - 1) & -x[2]
        if st['bad'] and rng.random() < 0.06: v = 0
        else: st['mem'] = v + x[1]
        assert st['mem'] <= DATA + SIZE
        uc.reg_write(X[0], v); log.append([slot, low(x[0]), low(x[1]), low(x[2]), v])
    elif slot == 0x18:
        v = (st['temp'] + 15) & -16; st['temp'] = v + x[1]; uc.reg_write(X[0], v)
        assert st['temp'] <= TEMP + 0x40000
    elif slot == 0x60:
        v = rng.randrange(2); uc.reg_write(X[0], v); log.append([slot, low(x[0]), v])
    else: assert slot in (0x10, 0x48, 0x50), hex(slot)
uc.hook_add(UC_HOOK_CODE, on_stub, begin=STUB, end=STUB + 0xfff)
def prime(n):
    while n < 2 or any(n % k == 0 for k in range(2, int(n**0.5) + 1)): n += 1
    return n
def on_patched(u, addr, size, ud):
    x, rng, log = [R(r) for r in X], st['rng'], st['log']
    def ret(v): uc.reg_write(X[0], v)
    ok = rng.choice([1] * 12 + [0]) if st['bad'] else 1
    if addr == STRLEN: ret(len(cstr(x[0])))
    elif addr == MEMSET: uc.mem_write(x[0], bytes([x[1] & 255]) * x[2])
    elif addr == MEMCPY: uc.mem_write(x[0], rd(x[1], x[2]))
    elif addr == MEMCMP: ret(0 if rd(x[0], x[2]) == rd(x[1], x[2]) else 1)
    elif addr == HASH: ret(hash64(rd(x[0], x[1])))
    elif addr == NUMLL: ret(number(x[0]))
    elif addr == PRIME: ret(prime(x[0]))
    elif addr == SIZEOF: ret(0x1000)
    elif addr == SETUP:
        uc.mem_write(x[0], struct.pack('<Q', x[2])); ret(ok); log.append([0x9000, low(x[0]), low(x[1]), low(x[2]), low(x[3]), ok])
    elif addr == SHADER:
        v = 0x56780000 + rng.randrange(0x1000); ret(v); log.append([0x9001, low(x[0]), low(x[1]), v])
    elif addr == RELEASE: log.append([0x9002, low(x[0])] + words(x[1], 8))
    elif addr == OPEN: log.append([0x9003, low(x[0])])
    elif addr == MESH: ret(ok); log.append([0x9004] + [low(v) for v in x[:6]] + [ok])
    elif addr == CTOR: log.append([0x9005, low(x[0])])
    elif addr == SETOWNER: ret(ok); log.append([0x9006, low(x[0]), low(x[1])] + words(x[2], 12) + [low(x[3]), low(x[4]), ok])
for a in PATCHED: uc.hook_add(UC_HOOK_CODE, on_patched, begin=a, end=a)
hits = set()
def block(u, addr, size, ud): hits.update(range(addr, addr + size, 4))
for a, c in FUNCS: uc.hook_add(UC_HOOK_BLOCK, block, begin=a, end=a + 4 * c - 1)

def make(rng):
    d = bytearray(rng.randbytes(SIZE))
    d[MEM:] = bytes(SIZE - MEM); d[RES:RES + 0x200] = bytes(0x200)
    def Q(o, v): struct.pack_into('<Q', d, o, v & (2**64 - 1))
    def w(o, v): struct.pack_into('<I', d, o, v & 0xffffffff)
    def P(o, v): Q(o, DATA + v)
    at = [STR, TABLES]
    def string(s):
        o = at[0]; d[o:o + len(s) + 1] = s + b'\0'; at[0] += len(s) + 1
        assert at[0] <= MEM
        return o
    def space(n):
        o = at[1]; at[1] += n
        assert at[1] <= STR
        return o
    d[RES + 0x31] = 1; w(RES + 0x28, 7)
    Q(HEAP, VT); Q(HEAP + 8, VT)
    P(INFO, FACT); P(INFO + 8, SYS); P(INFO + 0x10, CTX); P(CTX + 0x30, HEAP)
    def keys(n, repeat): return [rng.randrange(12) for _ in range(n)] if repeat else rng.sample(range(12), n)
    def table(o, numbers, value, stride, spoil):
        n = len(numbers)
        names, values, hashes = space(8 * n), space(stride * n), space(8 * n)
        P(o, names); P(o + 8, values); P(o + 0x10, hashes); w(o + 0x18, n); w(o + 0x1c, stride)
        for i, k in enumerate(numbers):
            s = b'%d' % k
            P(names + 8 * i, string(s)); w(values + stride * i, value())
            Q(hashes + 8 * i, 5 if rng.random() < spoil else hash64(s))
        if n > 1 and rng.random() < spoil: Q(hashes, struct.unpack_from('<Q', d, hashes + 8)[0])   # the hash of another name
    def items(o, base, count, stride):
        P(o, base); w(o + 8, count); w(o + 0xc, stride)
    ns = rng.choice([0, 1, 2, 3, 4]); items(RDATA + 0x30, SETS, ns, 0x68)
    for i in range(ns):
        P(SETS + 0x68 * i, string(bytes(rng.choices(b'abcXYZ_09', k=rng.choice([0, 1, 5, 18, 19, 20, 38, 94, 95, 96, 120])))))
    spoil = 0.08 if rng.random() < 0.3 else 0
    for o, base in ((0x60, SHADERS), (0x70, COMPUTE)):
        n, stride = rng.randrange(4), rng.choice([0x30, 0x38]); items(RDATA + o, base, n, stride)
        for i in range(n): table(base + stride * i + 0x10, keys(rng.randrange(5), rng.random() < 0.3), lambda: rng.randrange(100), rng.choice([4, 8]), spoil)
    n, stride = rng.randrange(4), rng.choice([0x38, 0x40]); items(RDATA + 0x80, TEXTURES, n, stride)
    for i in range(n):
        f = FILES + 0x80 * rng.randrange(3) if rng.random() < 0.2 else FILES + 0x80 * i
        P(TEXTURES + stride * i, f)
        table(TEXTURES + stride * i + 0x10, keys(rng.randrange(6), rng.random() < 0.2), lambda: rng.randrange(8), rng.choice([4, 8]),
              0.15 if rng.random() < 0.3 else 0)
    for i in range(3):
        f = FILES + 0x80 * i; counts = space(8); pointers = space(0x48)
        P(f + 0x28, pointers + 8); P(f + 0x38, counts); w(counts + 4, 0)
        Q(f + 0x48, struct.unpack_from('<Q', d, f + 0x40)[0]); Q(f + 0x50, 0)   # what the engine writes there
    n, stride, left = rng.choice([0, 1, 1, 1, 2, 9, 10]), rng.choice([0x38, 0x40]), 4
    base = MESHES if n < 4 else space(stride * n)
    items(RDATA + 0x90, base, n, stride)
    for i in range(n):
        o = base + stride * i; m = rng.randrange(left + 1) if i != n - 1 or rng.random() < 0.5 else left
        left -= m
        P(o + 0x28, SYS); w(o + 0x30, m); w(o + 0x34, 0x498)
        table(o + 8, keys(rng.randrange(4) if n < 4 else 0, False), lambda: rng.randrange(4), rng.choice([4, 8]), 0)
    return d

def run(entry, args):
    uc.mem_write(STK, bytes([0xa5]) * 0x20000)
    for k in range(29): uc.reg_write(UC_ARM64_REG_X0 + k, 0)
    for k, v in enumerate(args): uc.reg_write(X[k], v)
    uc.reg_write(UC_ARM64_REG_SP, STK + 0x18000); uc.reg_write(UC_ARM64_REG_X30, END); uc.ctl_flush_tb()
    try: uc.emu_start(entry, END, count=2000000)
    except UcError: print(hex(R(UC_ARM64_REG_PC)), hex(R(UC_ARM64_REG_X30)), [hex(R(X[k])) for k in range(9)]); raise
    assert R(UC_ARM64_REG_PC) == END, hex(R(UC_ARM64_REG_PC))
    return R(X[0])

n = int(sys.argv[2]) if len(sys.argv) > 2 else 1500
rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
with open(sys.argv[1], 'wb') as out:
    out.write(struct.pack('<I', n))
    for i in range(n):
        d = make(rng)
        uc.mem_write(DATA, bytes(d)); uc.mem_write(TEMP, bytes([0xa5]) * 0x40000)
        st.update(log=[], rng=rng, bad=rng.random() < 0.35, mem=DATA + MEM, temp=TEMP)
        ok = run(ENTRY, (DATA + RES, DATA + RDATA, DATA + INFO, 0x1234, DATA + STR, 9)) & 1
        st['log'].append([0x9007, ok])
        after = rd(DATA, SIZE)
        if ok:
            for key in range(13):
                for k, f in enumerate(FINDS):
                    v = run(f, (DATA + RES, key)); st['log'].append([0x9008 + k, key, low(v)])
        out.write(struct.pack('<I', len(st['log'])))
        for e in st['log']: out.write(struct.pack('<I%dI' % len(e), len(e), *e))
        out.write(bytes(d) + after)
NOP = struct.pack('<I', 0xd503201f)
want = set()
for a, c in FUNCS:
    for i in range(c):
        if img[a - B + 4 * i:a - B + 4 * i + 4] == bytes(4): break
        if img[a - B + 4 * i:a - B + 4 * i + 4] != NOP: want.add(a + 4 * i)
print('coverage: %d / %d' % (len(want & hits), len(want)), file=sys.stderr)
print('unreached: ' + ' '.join('%x' % a for a in sorted(want - hits)), file=sys.stderr)
