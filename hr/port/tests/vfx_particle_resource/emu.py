# Runs the engine's 0x8128e0c0 (a particle renderer's setup) under unicorn and writes each case with the engine's results
# for host_libs.cpp, whose head comment has the notes.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/vfx_particle_resource/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 log entries (u32 count, u32 words), the region before and after (SIZE bytes each).
import random, struct, sys
import numpy as np
from unicorn import *
from unicorn.arm64_const import *

B, DATA, SIZE, STUB, VT, STK, END = 0x80000000, 0x10000000, 0x5000, 0x20000000, 0x21000000, 0x400000, 0x500000
img = np.frombuffer(open('work/re/oot/export/image.bin', 'rb').read(), dtype='<u4').copy()
img[(img == 0xd503237f) | (img == 0xd50323ff)] = 0xd503201f
img[img == 0xd65f0fff] = 0xd65f03c0
(SHADER, TEXTURE, MESH, SLOT, ALIGN, DEPTH, BLEND, RASTER, VERTEX, HASH, NUM, NUMLL, PRINT, STRLEN, STRNCPY, STRNCAT, MEMSET, MEMCMP) = PATCHED = (
    0x8126a080, 0x8126a090, 0x80881400, 0x812bd080, 0x80f6ab00, 0x808815d0, 0x80881780, 0x80880530, 0x80442be0, 0x80882590, 0x814e6bb0,
    0x80881470, 0x83c61f10, 0x83c61ee0, 0x83c61e20, 0x83c623a0, 0x83c62360, 0x83c61f00)
NULLED = (0x80f6aaf0,)
for a in PATCHED + NULLED: img[(a - B) // 4] = 0xd65f03c0
img = bytearray(img.tobytes())
ENTRY = 0x8128e0c0
FUNCS = ((ENTRY, 1323), (0x81290e30, 47), (0x8087fec0, 168), (0x8128faf0, 127), (0x8128fcf0, 84), (0x8128f580, 122), (0x8128f780, 107),
         (0x8128f940, 54), (0x8128fa20, 49), (0x801a28b0, 137), (0x801a2530, 168), (0x808814e0, 57), (0x80441ee0, 92), (0x81463f80, 27))
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff); uc.mem_write(B, bytes(img))
for a, n in ((DATA, SIZE), (STUB, 0x7000), (VT, 0x4000), (STK, 0x20000), (END, 0x1000)): uc.mem_map(a, n)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x1c00)
RESOURCE, ALLOC, FACTORY, MODULE, PRIMITIVE, FALLBACK = range(6)
for t in range(5):
    for i in range(0x100): uc.mem_write(VT + 0x800 * t + 8 * i, struct.pack('<Q', STUB + 0x1000 * t + 0x10 * i))
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
st = {}
X = [UC_ARM64_REG_X0 + i for i in range(9)]
R = uc.reg_read
def rd(a, n): return bytes(uc.mem_read(a, n))
def words(a, n): return list(struct.unpack('<%dI' % n, rd(a, 4 * n)))
def q(a): return struct.unpack('<Q', rd(a, 8))[0]
def low(v): return v & 0xffffffff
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
def number(p):
    n = 0
    for c in cstr(p):
        if not 48 <= c < 58: break
        n = n * 10 + c - 48
    return n
(RES, RDATA, INFO, CTX, HEAP, FACT, GPU, OWN, PRIM, MODS, VNAMES, VKEYS, VHASH, TNAMES, TVALS, THASH, MNAMES, MVALS, MHASH, LIST, VAL,
 STR, MEM) = (0, 0x200, 0x2c0, 0x300, 0x380, 0x3a0, 0x3c0, 0x400, 0x4a0, 0x4c0, 0x500, 0x580, 0x680, 0x700, 0x720, 0x760, 0x780, 0x790,
              0x7a0, 0x7c0, 0x800, 0x900, 0x1000)
def on_stub(u, addr, size, ud):
    t, slot = (addr - STUB) >> 12, ((addr - STUB) & 0xfff) // 2
    x, rng, log = [R(r) for r in X], st['rng'], st['log']
    ev = [t << 12 | slot, low(x[0])]
    def ret(v): uc.reg_write(X[0], v); log.append(ev + [low(v)])
    if t == RESOURCE:
        if slot == 0x2b8: uc.reg_write(X[0], DATA + STR + 0x300); uc.reg_write(X[1], st['name']); return
        if slot == 0x2c8: uc.reg_write(X[0], DATA + OWN); return
        assert slot in (0x28, 0x40, 0x48), hex(slot)
        name = rd(x[2], x[3])
        v = DATA + VAL + (4 * rng.randrange(8) if slot == 0x28 else 0x40 + 4 * rng.randrange(16) if slot == 0x40 else 0x90 + rng.randrange(8))
        if name.startswith(b'DrawPass') or (name.startswith(b'DisplaySurface') and not st['seen']):
            st['seen'] |= name.startswith(b'Display')
            if rng.random() < 0.2: v = 0
        last = name.startswith((b'ParticleSet', b'LoopIn', b'ParticleSort', b'ParticleScaleB', b'ParticleRotation/ParticleI'))
        r = rng.choice([0, 0, 1, 2, 3]) if last else rng.choice([0] * 20 + [1, 2, 3]) if st['bad'] else 0
        if r == 0: uc.mem_write(x[1], struct.pack('<Q', v))
        if r and name.startswith(b'DrawPass'): st['seen'] = True   # the engine skips the first look-up of the surface type
        ev += [text(name), low(v)]; ret(r)
    elif t == ALLOC:
        if slot == 0x18:
            v, size_ = st['mem'], low(x[1])
            v = (v + x[2] - 1) & -x[2]
            if v + size_ > DATA + SIZE or (st['bad'] and rng.random() < 0.06): v = 0
            else: st['mem'] = v + size_
            ev += [size_, low(x[2])]; ret(v)
        elif slot == 0x60: ret(rng.randrange(2))
        else: assert slot in (0x48, 0x50), hex(slot)
    elif t == FACTORY:
        if slot == 0x30: uc.reg_write(X[0], cstr(x[1])[0] == ord('M'))
        else:
            assert slot == 0x38, hex(slot)
            ev += [low(x[1]), low(x[2]), low(x[3]), text(rd(x[4], x[5]))]
            v = DATA + MODS + 8 * st['mods']; st['mods'] += 1
            ret(0 if st['bad'] and rng.random() < 0.1 else v)
    elif t == MODULE:
        assert slot == 0x290, hex(slot)
        ev += [low(x[1])] + words(x[2], 10); ret(rng.choice([1] * 8 + [0] * st['bad']))
    elif t == PRIMITIVE:
        if slot == 0x18: ret(rng.randrange(4))
        elif slot == 0x20: ev += [low(x[1])]; ret(rng.randrange(6))
        else:
            assert slot == 0x70, hex(slot)
            ev += [low(v) for v in x[1:6]]
            for i in range(low(x[2])):
                a = [rng.getrandbits(32) for _ in range(10)]
                location = rng.choice([0, 1, 5, 14, 15, 20, 0xffff])
                a[0] = location << 16; a[4] = rng.choice([0, 0, 7]); a[5] = 0
                uc.mem_write(x[1] + 0x28 * i, struct.pack('<10I', *a)); ev += a
            for i in range(low(x[4])):
                a = [rng.getrandbits(32) for _ in range(4)]
                uc.mem_write(x[3] + 0x10 * i, struct.pack('<4I', *a)); ev += a
            log.append(ev)
    else:
        assert t == FALLBACK
        v = rng.choice([0x66660000, 0x66660010, 0] if st['bad'] else [0x66660000, 0x66660010])
        log.append([0x9008, low(x[1]), x[1] >> 32, low(x[2]), v]); uc.mem_write(x[0], struct.pack('<Q', v))
uc.hook_add(UC_HOOK_CODE, on_stub, begin=STUB, end=STUB + 0x5fff)
def on_patched(u, addr, size, ud):
    x, rng, log = [R(r) for r in X], st['rng'], st['log']
    def ret(v): uc.reg_write(X[0], v)
    if addr == STRLEN: ret(len(cstr(x[0])))
    elif addr == STRNCPY: uc.mem_write(x[0], cstr(x[1])[:x[2]].ljust(x[2], b'\0'))
    elif addr == STRNCAT: uc.mem_write(x[0] + len(cstr(x[0])), cstr(x[1])[:x[2]] + b'\0')
    elif addr == MEMSET: uc.mem_write(x[0], bytes([x[1] & 255]) * x[2])
    elif addr == MEMCMP: ret(0 if rd(x[0], x[2]) == rd(x[1], x[2]) else 1)
    elif addr == PRINT: uc.mem_write(x[0], cstr(x[2]).replace(b'%s', cstr(x[3]))[:x[1] - 1] + b'\0')
    elif addr == HASH: ret(hash64(rd(x[0], x[1])))
    elif addr in (NUM, NUMLL): ret(number(x[0]))
    elif addr == SLOT:
        v = rng.choice([0xff, 0x80, 0, 3, 0x7f, 0xff]); ret(v); log.append([0x9000, low(x[0]), low(x[1]), low(x[2]), text(rd(x[3], x[4])), v])
    elif addr in (SHADER, TEXTURE, MESH):
        v = rng.choice({SHADER: [0x56780000] * 5 + [0], TEXTURE: [0x55550000, 0x55550010, 0], MESH: [DATA + PRIM] * 3 + [0]}[addr])
        ret(v); log.append([{SHADER: 0x9001, TEXTURE: 0x9002, MESH: 0x9003}[addr], low(x[0]), low(x[1]), x[1] >> 32, low(v)])
    elif addr == ALIGN:
        v = rng.choice([0x40, 0x100]); ret(v); log.append([0x9004, low(x[0]), words(x[1] + 4, 1)[0], v])
    elif addr in (DEPTH, RASTER): log.append([0x9005 + (addr == RASTER), low(x[0]), low(x[1])] + words(x[2], 8))
    elif addr == BLEND: log.append([0x9007, low(x[0]), low(x[1])] + words(x[2], 6) + words(q(x[2] + 0x18), 8))
    elif addr == VERTEX: log.append([0x9009, low(x[0]), low(x[1])] + words(x[2], 6) + [low(x[3])])
for a in PATCHED: uc.hook_add(UC_HOOK_CODE, on_patched, begin=a, end=a)
hits = set()
def block(u, addr, size, ud): hits.update(range(addr, addr + size, 4))
for a, c in FUNCS: uc.hook_add(UC_HOOK_BLOCK, block, begin=a, end=a + 4 * c - 1)

def make(rng):
    d = bytearray(rng.randbytes(SIZE))
    d[MEM:] = bytes(SIZE - MEM)
    def Q(o, v): struct.pack_into('<Q', d, o, v & (2**64 - 1))
    def w(o, v): struct.pack_into('<I', d, o, v & 0xffffffff)
    def P(o, v): Q(o, DATA + v)
    at = [STR]
    def string(s):
        o = at[0]; d[o:o + len(s) + 1] = s + b'\0'; at[0] += len(s) + 1
        assert at[0] <= STR + 0x300
        return o
    Q(RES, VT); Q(HEAP + 8, VT + 0x800); Q(FACT, VT + 0x1000); Q(PRIM, VT + 0x2000)
    for i in range(4): Q(MODS + 8 * i, VT + 0x1800)
    # No arrays yet
    d[RES + 0x40:RES + 0x70] = bytes(0x30); d[RES + 0x10:RES + 0x28] = bytes(0x18)
    P(INFO, CTX); P(INFO + 8, FACT); P(INFO + 0x10, GPU); P(INFO + 0x18, OWN)
    P(CTX + 0x30, HEAP); Q(CTX + 0x70, STUB + 0x5000)
    if rng.random() < 0.1: Q(CTX + 0x70, 0)
    own = rng.choice([b'Emitter', b'E', b'A/LongerName']); P(OWN + 0x20, string(own)); Q(OWN + 0x28, len(own))
    st['name'] = len(b'Vfx2Particle'); d[STR + 0x300:STR + 0x30d] = b'Vfx2Particle\0'
    def table(o, names, values, hashes, strs, vals, stride, spoil):
        P(o, names); P(o + 8, values); P(o + 0x10, hashes); w(o + 0x18, len(strs)); w(o + 0x1c, stride)
        for i, s in enumerate(strs):
            P(names + 8 * i, string(s)); Q(values + stride * i, vals[i])
            Q(hashes + 8 * i, 5 if rng.random() < spoil else hash64(s))
    nv = rng.choice([0, 1, 2, 2, 3, 4, 9, 10])
    strs = [b'_%d' % (i % 8) for i in range(nv)]
    if rng.random() < 0.2: rng.shuffle(strs)
    table(RDATA + 0x30, VNAMES, VKEYS, VHASH, strs, [rng.getrandbits(64) for _ in strs], rng.choice([8, 16]), 0.1)
    if nv > 1 and rng.random() < 0.15:   # the hash of another name
        Q(VHASH, struct.unpack_from('<Q', d, VHASH + 8)[0])
    def num(): return DATA + string(b'%d' % rng.getrandbits(rng.choice([3, 20, 62])))
    pool = [b'NnVfx3SamplerTexture0', b'NnVfx3SamplerMask', b'NnVfx3SamplerA', b'NnVfx3Sampler']
    nt = rng.randrange(4)
    strs = [rng.choice(pool) for _ in range(nt)] if rng.random() < 0.15 else rng.sample(pool, nt)
    table(RDATA + 0x50, TNAMES, TVALS, THASH, strs, [num() for _ in strs], rng.choice([8, 16]), 0)
    nm = rng.choice([0, 1, 1, 2])
    table(RDATA + 0x70, MNAMES, MVALS, MHASH, [b'Mesh%d' % i for i in range(nm)], [num() for _ in range(nm)], 8, 0)
    n, stride = rng.randrange(4), rng.choice([8, 16])
    P(RDATA + 0x90, LIST); w(RDATA + 0x98, n); w(RDATA + 0x9c, stride)
    for i in range(n): P(LIST + stride * i, string(rng.choice([b'M%d', b'M%d', b'X%d']) % i))
    for i in range(16): w(VAL + 0x40 + 4 * i, rng.choice([-1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9]))
    for i in range(16): d[VAL + 0x90 + i] = rng.choice([0, 1, 1])
    return d

n = int(sys.argv[2]) if len(sys.argv) > 2 else 2000
rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
with open(sys.argv[1], 'wb') as out:
    out.write(struct.pack('<I', n))
    for i in range(n):
        d = make(rng)
        uc.mem_write(DATA, bytes(d)); uc.mem_write(STK, bytes([0xa5]) * 0x20000)
        st.update(log=[], rng=rng, bad=rng.random() < 0.4, seen=False, mem=DATA + MEM, mods=0)
        for k in range(29): uc.reg_write(UC_ARM64_REG_X0 + k, 0)
        for k, v in enumerate((DATA + RES, DATA + RDATA, DATA + INFO)): uc.reg_write(X[k], v)
        uc.reg_write(UC_ARM64_REG_SP, STK + 0x18000); uc.reg_write(UC_ARM64_REG_X30, END); uc.ctl_flush_tb()
        try: uc.emu_start(ENTRY, END, count=2000000)
        except UcError: print("case", i, hex(R(UC_ARM64_REG_PC)), hex(R(UC_ARM64_REG_X30)), [hex(R(X[k])) for k in range(9)]); raise
        assert R(UC_ARM64_REG_PC) == END, hex(R(UC_ARM64_REG_PC))
        st['log'].append([0x900a, R(X[0]) & 1])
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
