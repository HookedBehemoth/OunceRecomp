# Runs the engine's vegetation_ctx_update 0x80587c80..0x8058c690 (4790 instructions) under unicorn on random object graphs
# and writes each case with the engine's results for host_libs.cpp (libs/src/gsys/gsys_Foliage.cpp
# FoliageCullContext::UpdateCtxBlocks). Run from the image as is (PAC patched to nop / ret in the whole image): the update,
# the band helpers f_82c24cc0 / f_82c24d30 / f_82c1f8c0, the parameter getters f_82c0bf10 / f_8058c770 / f_80c61c40 and
# f_80dee360 (the local shadow caster's turf alpha). Stubbed and logged (host_libs.cpp answers the same):
#   the parameter cast (vfunc 0: a per-case table (object, type) -> result), the blocks' alignment vfunc +0x28 when not the
#   default (the block's +0x44), the update list's vfuncs +0x20 (ready: the object's byte +8 bit 0) and +0x50 (logged),
#   the wind source's vfunc +0x148 when not the default (the source + 0x100 + 0x10 k), the flag objects' vfunc +0x20 (the
#   object's +0x30), the NVN pool procs nvnMemoryPoolGetFlags (the pool's +0x108) / FlushMappedRange (logged),
#   gamedata_get_bool (the table's byte +0x30; logged with its hash), the environment value calls f_803e2a60 (the case's
#   key), f_802d4280 (the key as the object), f_803a8c20 (the object + 0x10), os_lock_mutex / os_unlock_mutex (logged),
#   libc_memcpy / libc_memset (done), math_powf / math_sqrtf (float32 results), f_8058cac0 (no effect: ret).
# Inputs: copies 0..6 (default or other alignment, layouts real or random with both stride columns, copy nibbles 0..2,
# pools CPU cached or not), UboBindless, the update list, the stage parameters with $parent chains and the two LOD settings
# (own bits, link generations, cast failures), the flag tables (probe chains, wrap, missing keys, ready counts), the
# environment values (sorted entries, hits and misses, the fallback), the wind (none, default, other), the light lists
# (0..20 nodes, ties, NaN distances, selectors past 1), the scene's unit / grid records, the system's LOD flags, the
# arguments' overrides, the LOD bands, float specials.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/ctx_update/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 chunk count, chunks (u64 address, u32 length, bytes) [the region before; the rest 0];
# u64 header[24] (C, view, args, the singletons F, LOD switch, flag table, game scene, wind manager, env values, the
# vtables UBO default / other, SSB default / other, object default, wind default, flag object, the env key, the wind
# source present, the stage type static, the LOD type static, 0, 0); the bands' 0x24 bytes; u32 blocks (u64 address);
# u32 cast entries (u64 object, u64 type, u64 result); u32 U ranges (u64 address, u64 bytes); u32 log entries (u64 tag,
# u64 n, u64 words[n]); u32 changed words (u32 offset, u32 value) of the region after.
import math, random, struct, sys
import numpy as np
from unicorn import *
from unicorn.arm64_const import *

B, FN, FN_END = 0x80000000, 0x80587c80, 0x8058c690
DATA, DSIZE = 0x10000000, 0x200000          # host_libs.cpp maps the same address
STK, STOP, STUB = 0x20000000, 0x20100000, 0x30000000
SP = STK + 0x80000
FLAG_HASH, GP14_HASH, ENV_KEY = 0xcea220d3, 0xebaec07f, 0x1a17bbc8
BANDS = 0x84d611dc
(T_UPDATE, T_FLUSH, T_GETBOOL, T_LOCK, T_UNLOCK, T_UNKNOWN_CAST) = range(1, 7)

img = np.frombuffer(open('work/re/oot/export/image.bin', 'rb').read(), dtype=np.uint8).copy()
w32 = img[:len(img) & ~3].view('<u4')
w32[(w32 == 0xd503237f) | (w32 == 0xd50323ff)] = 0xd503201f      # pacibsp / autibsp -> nop
w32[w32 == 0xd65f0fff] = 0xd65f03c0                               # retab -> ret
img = bytearray(img.tobytes())
def rd64(a): return struct.unpack_from('<Q', img, a - B)[0]
def rd32(a): return struct.unpack_from('<I', img, a - B)[0]
def bl_target(a):
    w = rd32(a); assert (w >> 26) == 0x25, hex(a)
    imm = w & 0x3ffffff
    if imm & 0x2000000: imm -= 0x4000000
    return a + 4 * imm
F = dict(memcpy=bl_target(0x80588854), memset=bl_target(0x80588aec), powf=bl_target(0x80588c74),
         lock=bl_target(0x80589494), unlock=bl_target(0x80589760), sqrtf=bl_target(0x8058ada0),
         gacq=bl_target(0x8058c11c), grel=bl_target(0x8058c144), getbool=0x8022d9c0, envget=0x803a8c20,
         envkey=0x803e2a60, envfind=0x802d4280, cac0=0x8058cac0, ad700=0x834ad700)
for a in F.values(): struct.pack_into('<I', img, a - B, 0xd65f03c0)
# the variables behind the GOT slots
V_F, V_SW, V_T, V_GS, V_WM, V_EV = (rd64(g) for g in (0x84c9f2c8, 0x84ca2e00, 0x84c9e180, 0x84c9e740, 0x84c9e898, 0x84c9e108))
UBO_ALIGN, SSB_ALIGN, READY_DEF, WIND_DEF = (rd64(g) for g in (0x84cb56e0, 0x84cb4fa8, 0x84ca3020, 0x84cad020))
assert UBO_ALIGN == 0x8002a580, hex(UBO_ALIGN)
P_NVNFLAGS, P_NVNFLUSH = rd64(0x84cad820), rd64(0x84cadbd0)
T_STAGE, T_LOD = rd64(0x84ca3288), rd64(0x84ca3298)
GUARDS = (rd64(0x84ca3290), rd64(0x84ca32a0))
STRIDES = bytes(img[0x83f49260 - B:0x83f49260 - B + 0x50])

uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
uc.mem_map(DATA, DSIZE); uc.mem_map(STK, 0x100000); uc.mem_map(STOP, 0x1000); uc.mem_map(STUB, 0x4000)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
S_CAST, S_ALIGN, S_READY, S_UPDATE, S_WIND, S_RCOUNT, S_NVNFLAGS, S_NVNFLUSH = (STUB + 0x10 * k for k in range(8))
VT = {name: STUB + 0x1000 + 0x200 * k for k, name in enumerate(
    ('param', 'ubo', 'ubo_alt', 'ssb', 'ssb_alt', 'obj', 'obj_alt', 'wind', 'wind_alt', 'flagobj'))}
stubs = bytearray(struct.pack('<I', 0xd65f03c0) * 0x1000)
for vt, ents in ((VT['param'], {0: S_CAST}), (VT['ubo'], {0x28: UBO_ALIGN}), (VT['ubo_alt'], {0x28: S_ALIGN}),
                 (VT['ssb'], {0x28: SSB_ALIGN}), (VT['ssb_alt'], {0x28: S_ALIGN}),
                 (VT['obj'], {0x20: READY_DEF, 0x50: S_UPDATE}), (VT['obj_alt'], {0x20: S_READY, 0x50: S_UPDATE}),
                 (VT['wind'], {0x148: WIND_DEF}), (VT['wind_alt'], {0x148: S_WIND}), (VT['flagobj'], {0x20: S_RCOUNT})):
    for o, fn in ents.items(): struct.pack_into('<Q', stubs, vt - STUB + o, fn)
uc.mem_write(STUB, bytes(stubs))
uc.mem_write(P_NVNFLAGS, struct.pack('<Q', S_NVNFLAGS)); uc.mem_write(P_NVNFLUSH, struct.pack('<Q', S_NVNFLUSH))

M64 = 0xffffffffffffffff
st = {}
def R(r): return uc.reg_read(r)
def X(i): return uc.reg_read(UC_ARM64_REG_X0 + i)
def Sbits(i): return uc.reg_read(UC_ARM64_REG_Q0 + i) & 0xffffffff
def log(tag, *w): st['log'].append([tag] + [x & M64 for x in w])
def u64(a): return struct.unpack('<Q', uc.mem_read(a, 8))[0]
def u32(a): return struct.unpack('<I', uc.mem_read(a, 4))[0]
def set_s0(bits): uc.reg_write(UC_ARM64_REG_Q0, bits & 0xffffffff)
def f2b(x):
    try: return struct.unpack('<I', struct.pack('<f', x))[0]
    except OverflowError: return 0x7f800000 if x > 0 else 0xff800000
def b2f(b): return struct.unpack('<f', struct.pack('<I', b))[0]
def ret0(v): uc.reg_write(UC_ARM64_REG_X0, v & M64)

def hooks():
    def on(addr, fn): uc.hook_add(UC_HOOK_CODE, lambda uc, a, sz, ud: fn(), begin=addr, end=addr)
    def cast():
        x0, x1 = X(0), X(1)
        t = 0 if x1 == T_STAGE else 1 if x1 == T_LOD else 9
        if t == 9: log(T_UNKNOWN_CAST, x0, x1)
        ret0(st['casts'].get((x0, t), 0))
    def powf():
        x, y = Sbits(0), Sbits(1)
        with np.errstate(all='ignore'):
            r = np.power(np.array([x], dtype='<u4').view(np.float32), np.array([y], dtype='<u4').view(np.float32))
        set_s0(int(r.view('<u4')[0]))
    def sqrtf():
        with np.errstate(all='ignore'):
            r = np.sqrt(np.array([Sbits(0)], dtype='<u4').view(np.float32))
        set_s0(int(r.view('<u4')[0]))
    def memcpy():
        d, s, n = X(0), X(1), X(2); uc.mem_write(d, bytes(uc.mem_read(s, n)))
    def memset():
        d, v, n = X(0), X(1), X(2); uc.mem_write(d, bytes([v & 0xff]) * n)
    def getbool():
        v = uc.mem_read(X(0) + 0x30, 1)[0]
        uc.mem_write(X(1), bytes([v])); log(T_GETBOOL, X(0), X(2) & 0xffffffff)
    for a, fn in ((S_CAST, cast), (F['powf'], powf), (F['sqrtf'], sqrtf), (F['memcpy'], memcpy), (F['memset'], memset),
                  (F['getbool'], getbool)):
        on(a, fn)
    on(S_ALIGN, lambda: ret0(u32(X(0) + 0x44)))
    on(S_READY, lambda: ret0(uc.mem_read(X(0) + 8, 1)[0] & 1))
    on(S_UPDATE, lambda: log(T_UPDATE, X(0), X(1) & 0xffffffff))
    on(S_WIND, lambda: ret0(X(0) + 0x100 + 0x10 * (X(1) & 0xffffffff)))
    on(S_RCOUNT, lambda: ret0(u32(X(0) + 0x30)))
    on(S_NVNFLAGS, lambda: ret0(u32(X(0) + 0x108)))
    on(S_NVNFLUSH, lambda: log(T_FLUSH, X(0), X(1), X(2)))
    on(F['envkey'], lambda: ret0(st['envkey']))
    on(F['envfind'], lambda: ret0(u64(X(0))))
    on(F['envget'], lambda: ret0(X(0) + 0x10))
    on(F['lock'], lambda: log(T_LOCK, X(0)))
    on(F['unlock'], lambda: log(T_UNLOCK, X(0)))
    on(F['gacq'], lambda: ret0(1))
    on(F['grel'], lambda: uc.mem_write(X(0), b'\x01'))

hits = set()
def cover():
    def blk(uc, a, sz, ud):
        if FN <= a < FN_END:
            for x in range(a, min(a + sz, FN_END), 4): hits.add(x)
    uc.hook_add(UC_HOOK_BLOCK, blk)

class Mem:
    def __init__(self): self.chunks, self.top = [], DATA + 0x100
    def alloc(self, n, align=16):
        self.top = (self.top + align - 1) & ~(align - 1)
        a = self.top; self.top += n
        assert self.top <= DATA + DSIZE, 'region full'
        return a
    def put(self, a, b):
        b = bytes(b); uc.mem_write(a, b); self.chunks.append((a, b))
    def new(self, b, align=16):
        a = self.alloc(len(b), align); self.put(a, b); return a
    def q(self, a, v): self.put(a, struct.pack('<Q', v & M64))
    def w(self, a, v): self.put(a, struct.pack('<I', v & 0xffffffff))
    def h(self, a, v): self.put(a, struct.pack('<H', v & 0xffff))
    def b(self, a, v): self.put(a, bytes([v & 0xff]))
    def f(self, a, *v): self.put(a, struct.pack('<%dI' % len(v), *v))

def rnd(rng, n): return bytearray(rng.getrandbits(8) for _ in range(n))
SPECIAL = [0x7fc00000, 0xffc00000, 0x7f800000, 0xff800000, 0, 0x80000000, 1, 0x7f7fffff, 0xff7fffff, 0x3f800000, 0xbf800000]
def rf(rng, scale, lo=None):
    k = rng.random()
    if k < st.get('special', 0.04): return rng.choice(SPECIAL)
    if k < 0.08: return f2b(float(rng.randint(-4, 4)))
    return f2b(rng.uniform(-scale if lo is None else lo, scale))
def rbyte(rng, p1=0.5): return 1 if rng.random() < p1 else rng.choice([0, 0, 2, rng.getrandbits(8)])

# the UboCtx layout as the game's (member offsets; the arrays' type 7: 4 words in both columns)
REAL = [(0x0, 7), (0x40, 7), (0x50, 7), (0x5c, 0), (0x60, 0), (0x64, 0), (0x68, 0), (0x70, 7), (0x90, 7), (0x4c0, 7),
        (0x520, 7), (0x640, 7), (0x650, 7), (0x660, 0)]
COUNTS = [4, 1, 1, 1, 1, 1, 1, 2, 0x43, 6, 18, 1, 1, 10]
def stride(t, packed): return STRIDES[t * 4 + (3 if packed else 2)]

def case(rng):
    m = Mem()
    st['rng'] = rng
    st['special'] = 0.25 if rng.random() < 0.15 else 0.03
    casts = {}
    opt = lambda p: rng.random() < p
    fl = lambda a, scale=100, n=1: m.f(a, *[rf(rng, scale) for _ in range(n)])
    ranges = []
    blocks = []

    # ---- blocks: an agl::UniformBlock / ShaderStorageBlock at a (0x88 / 0x90 bytes)
    def pool():
        p = m.alloc(0x118); m.w(p + 0x108, rng.choice([0, 4, 0x80000004, 0x80000000, rng.getrandbits(32)]))
        return p
    def ubo(a, size, ssb=False, layout=None, packed=False):
        alt = opt(0.2)
        m.q(a, VT['ssb_alt' if alt else 'ssb'] if ssb else VT['ubo_alt' if alt else 'ubo'])
        al = rng.choice([0x40, 0x100, 0x200, 0x10]) if alt else (0x100 if not ssb else rng.choice([0x40, 0x100, 0x20]))
        m.w(a + 0x44, al)
        if ssb: m.w(a + 0x88, al)
        cnt = rng.choice([1, 1, 2])
        nib = rng.choice([0, 1, 0, 1, 2])
        m.w(a + 0x40, size); m.h(a + 0x48, cnt); m.b(a + 0x4a, (nib << 4) | rng.getrandbits(4))
        m.b(a + 0x4b, (8 if packed else 0) | (rng.getrandbits(8) & ~8))
        m.q(a + 0x80, rng.getrandbits(40) & ~0xff)
        if layout: m.q(a + 0x10, layout)
        po = rng.choice([0, 0x100, 0x40])
        m.q(a + 0x20, po)
        m.q(a + 0x30, pool() if opt(0.8) else 0)
        if not ssb:
            per = (size + al - 1) & -al
            buf = m.alloc(po + per * cnt * 16 + 0x100, 0x100)
            mp = m.alloc(0x118); m.q(mp + 0x100, buf)
            mb = m.alloc(0x40); m.q(mb + 0x10, mp)
            m.q(a + 0x38, mb)
            m.q(a + 0x18, buf)
        blocks.append(a)
    def ssb_ring(n):
        arr = m.alloc(0x90 * max(n, 1))
        for k in range(max(n, 1)): ubo(arr + 0x90 * k, rng.choice([0x40, 0x100, 0x1000]), ssb=True)
        return arr
    def list_at(a, n=None):
        n = n if n is not None else rng.choice([1, 2, 2])
        m.w(a + 0xc, n); m.w(a + 0x10, rng.choice([0, 1, 2, 5])); m.w(a + 0x18, n); m.q(a + 0x20, ssb_ring(n))

    # ---- the copies' layout
    packed = opt(0.4)
    real = opt(0.5)
    mem = m.alloc(14 * 0xc)
    at = 0
    layout_size = 0
    m7 = None
    for i in range(14):
        if real: off, t = REAL[i]
        else:
            t = rng.choice([0, 1, 3, 7, 7, 7, 11, 13, 17, 19])
            while i in (0, 7, 8, 9, 10) and stride(t, packed) < 4:   # (vec4 arrays: elements not overlapping)
                t = rng.choice([0, 7, 11, 13, 17, 19])
            off = at
            span = max(16, stride(t, packed) * 4 * max(COUNTS[i] - 1, 0) + 16)
            at = (at + span + rng.choice([0, 4, 16])) & ~3
        m.w(mem + 0xc * i + 4, off); m.b(mem + 0xc * i + 0xa, t)
        span = max(16, stride(t, packed) * 4 * max(COUNTS[i] - 1, 0) + 16)
        layout_size = max(layout_size, off + span)
        if i == 7: m7 = (off, stride(t, packed) * 4)
    lay = m.alloc(8); m.q(lay, mem)
    size = (layout_size + 15) & ~15

    nc = rng.choice([0, 1, 1, 2, 3, 5, 6])
    copies = m.alloc(0x88 * max(nc, 1))
    for k in range(max(nc, 1)): ubo(copies + 0x88 * k, size, layout=lay, packed=packed)

    # ---- the view
    V = m.alloc(0x498); m.put(V, rnd(rng, 0x498))
    m.w(V, rng.getrandbits(32))
    eye = [rng.uniform(-500, 500) for _ in range(3)]
    m.f(V + 0x10, *[f2b(x) for x in eye]); fl(V + 0x1c, 10, 3); fl(V + 0x28, 1, 3); fl(V + 0x34, 10)
    m.w(V + 0x38, rng.choice([rf(rng, 1.5, 0.01), f2b(0.1), f2b(0.24542241), f2b(1.0), rf(rng, 2)]))
    for p in range(4): m.f(V + 0x48 + 16 * p, *[rf(rng, 1) for _ in range(3)], rf(rng, 60))
    rot = opt(0.6)
    cols = [[1, 0, 0], [0, 1, 0], [0, 0, 1]] if not rot else [[rng.uniform(-1, 1) for _ in range(3)] for _ in range(3)]
    for c in range(3): m.f(V + 0x148 + 16 * c, *[f2b(x) for x in cols[c]], rng.getrandbits(32))
    m.f(V + 0x178, *[f2b(-x) for x in eye], rng.getrandbits(32))
    m.w(V + 0x208, rf(rng, 10, 0.01)); m.w(V + 0x20c, rf(rng, 600, 20))
    fl(V + 0x230, 2, 24); fl(V + 0x2bc, 2, 0x48); fl(V + 0x3dc, 1, 3)
    fl(V + 0x3ec, 100, 0x20)
    A = m.alloc(0x30); fl(A, 2, 12); B4 = m.alloc(0x40); fl(B4, 2, 16)
    m.q(V + 0x470, A); m.q(V + 0x478, B4)
    m.w(V + 0x480, nc); m.q(V + 0x488, copies)

    # ---- the context
    C = m.alloc(0x2b00); m.put(C, rnd(rng, 0x2b00))
    m.w(C + 0x118, rng.getrandbits(32)); fl(C + 0x11c, 10)
    m.w(C + 0x138, rng.getrandbits(32))
    ubo(C + 0x2a8, 0x180)
    nobj = rng.choice([0, 0, 1, 2, 4])
    objs = m.alloc(8 * max(nobj, 1))
    for k in range(nobj):
        o = m.alloc(0x40); m.q(o, VT['obj_alt' if opt(0.5) else 'obj']); m.b(o + 8, rng.getrandbits(8))
        m.w(o + 0xc, rng.choice([3, 3, 1, 2, 0, 7, rng.getrandbits(32)])); m.q(objs + 8 * k, o)
    m.w(C + 0x278, nobj); m.q(C + 0x280, objs)
    fl(C + 0x348, 100, 0x15)
    m.w(C + 0x2a3c, rng.choice([rf(rng, 3), f2b(1.0), f2b(0.0), f2b(2.0)])); m.w(C + 0x2a40, rng.getrandbits(32))

    # the light lists
    def lights(head_at, n, node_off, size_, fill):
        nodes = []
        for k in range(n):
            a = m.alloc(size_ + 0x10); fill(a); nodes.append(a + node_off)
        ring = [head_at] + nodes
        for i, nd in enumerate(ring):
            m.q(nd, ring[i - 1]); m.q(nd + 8, ring[(i + 1) % len(ring)])
        m.w(head_at + 0x10, n if opt(0.95) or n < 2 else n); m.w(head_at + 0x14, node_off)
    def pos():
        if opt(0.04): return [0x7fc00000, rf(rng, 50), rf(rng, 50)]
        d = [rng.uniform(-80, 80), rng.uniform(-80, 80), rng.uniform(-150, 10)]
        if opt(0.3): d = [round(x / 20) * 20 for x in d]
        return [f2b(eye[i] + d[i]) for i in range(3)]
    for k in range(2):
        np_ = rng.choice([0, 1, 2, 3, 5, 9, 14, 20])
        def pfill(a):
            m.f(a, *pos(), rf(rng, 30, 0) if opt(0.9) else rf(rng, 30)); fl(a + 0x10, 100)
            m.put(a + 0x14, bytes([rbyte(rng), rbyte(rng), rbyte(rng), rng.getrandbits(8)]))
        lights(C + 0x3d0 + 0x800 * k, np_, 0x18, 0x18, pfill)
        nl = rng.choice([0, 1, 2, 3, 6, 13, 18])
        def lfill(a):
            m.f(a, *pos(), *pos(), rf(rng, 20, 0)); fl(a + 0x1c, 100)
            m.put(a + 0x20, bytes([rbyte(rng), rbyte(rng)]))
        lights(C + 0x13f8 + 0xb20 * k, nl, 0x28, 0x28, lfill)
    m.w(C + 0x3c8, rng.choice([0, 1, 1, 0, 2, 7])); m.w(C + 0x13f0, rng.choice([0, 1, 1, 0, 2, 9]))

    # ---- the scene
    S = m.alloc(0xf98); m.put(S, rnd(rng, 0xf98))
    for s in range(2):
        for kind in range(2):
            r = S + 0x598 + 0x90 * s + 0x48 * kind
            m.b(r + 8, rng.getrandbits(8)); m.w(r + 0x20, rng.choice([0, 1, 31, 32, 33, 100, rng.getrandbits(32)]))
            nh = rng.choice([1, 2, 3]); m.w(r + 0x1c, rng.choice([0, 1, 2, 4])); m.w(r + 0x28, nh); m.q(r + 0x30, ssb_ring(nh))
            nl_ = rng.choice([1, 2]); m.w(r + 0x38, nl_)
            la = m.alloc(0x28 * nl_)
            for i in range(nl_): list_at(la + 0x28 * i)
            m.q(r + 0x40, la)
    list_at(S + 0x6d0); list_at(S + 0x710)
    for g in range(6):
        r = S + 0x878 + 0x130 * g
        m.b(r + 8, rng.choice([0, 1, 1, 3, 2])); m.w(r + 0x14, rng.choice([0, 5, 64, 1000, rng.getrandbits(32)]))
        for o in range(0x18, 0x30, 4): m.w(r + o, rng.choice([0, 0, rf(rng, 2)]))
        ubo(r + 0x38, rng.choice([0x40, 0x400]), ssb=True)
        list_at(r + 0x108)
    m.q(C + 0x338, S)

    # ---- the stage parameters and LOD settings ($parent chains)
    def link(node, pool_, idx, t):
        k = rng.random()
        if idx == 0 or k < 0.2:
            m.q(node + 0x10, rng.choice([0, 0, 0, 1]) if k < 0.1 else 0); m.q(node + 0x18, 0); m.w(node + 0x20, rng.getrandbits(32))
            return
        gen = rng.getrandbits(32)
        obj = m.new(struct.pack('<QQ', VT['param'], 0))
        if opt(0.88): casts[(obj, t)] = pool_[rng.randrange(idx)]
        if opt(0.1): casts[(obj, 1 - t)] = pool_[rng.randrange(idx)]
        blk = m.new(struct.pack('<QII', obj if opt(0.9) else 0, 0, gen if opt(0.88) else gen ^ 1))
        m.q(node + 0x10, rng.choice([1, 1, 2, 1 << 40])); m.q(node + 0x18, blk if opt(0.93) else 0); m.w(node + 0x20, gen)
    lods = []
    for i in range(rng.randint(1, 4)):
        a = m.alloc(0x68); m.put(a, rnd(rng, 0x68)); m.q(a, VT['param'])
        for o in range(0x38, 0x5c, 4): fl(a + o, 200)
        if opt(0.7): m.f(a + 0x48, f2b(rng.uniform(0, 100)), f2b(rng.uniform(100, 200)))   # (a band as the game's: start < end)
        for o in range(0x5c, 0x65): m.b(a + o, rbyte(rng, 0.55))
        link(a, lods, i, 1); lods.append(a)
    stages = []
    for i in range(rng.randint(1, 4)):
        a = m.alloc(0xb8); m.put(a, rnd(rng, 0xb8)); m.q(a, VT['param'])
        m.q(a + 0x40, rng.choice(lods)); m.q(a + 0x48, rng.choice(lods))
        for o in range(0x50, 0x84, 4): fl(a + o, 100)
        if opt(0.7): m.w(a + 0x7c, f2b(rng.uniform(0, 40)))   # (TurfStart below the turf band's end 65)
        m.w(a + 0x70, rng.choice([0, 1, 5, 100, -3, rng.getrandbits(32)]))
        m.w(a + 0x68, rng.choice([rf(rng, 100), f2b(50.0), f2b(1.0)]))
        m.b(a + 0x92, rng.choice([0, 1, 2])); m.b(a + 0x93, rng.choice([0, 1, 2]))
        for o in range(0x9c, 0xb4): m.b(a + o, rbyte(rng, 0.55))
        link(a, stages, i, 0); stages.append(a)
    if opt(0.85):
        stg = m.alloc(0x158); m.q(stg + 0x150, stages[-1] if opt(0.9) else 0); m.q(C + 0x2a90, stg)
    else: m.q(C + 0x2a90, 0)
    m.w(C + 0x2a60, rng.choice([-1, 0, 1, 2, 7]))
    m.w(C + 0x2a74, rng.choice([rf(rng, 2), u32(stages[-1] + 0x78)]))
    fl(C + 0x2a7c, 10); fl(C + 0x2a84, 100); fl(C + 0x2a88, 10)

    # ---- the singletons
    Fs = m.alloc(0x2c0); m.q(Fs + 0x2b0, rng.getrandbits(64)); m.q(Fs + 0x2b8, rng.getrandbits(64))
    SW = m.alloc(0x28); m.w(SW + 0x20, rng.choice([0, 0, 1, 5]))
    T = m.alloc(0x90); m.put(T, rnd(rng, 0x90))
    def table(slots_off, n_off, arr_off, stride_, mkval, cnt_off):
        ns = rng.choice([0, 1, 2, 4, 7])
        nvals = rng.choice([0, 1, 2, 3])
        vals = m.alloc(stride_ * max(nvals, 1) + 0x40)
        for k in range(max(nvals, 1)): mkval(vals + k * stride_)
        m.q(T + arr_off, vals); m.w(T + n_off, nvals)
        if ns:
            words = []
            for k in range(ns):
                kk = rng.choice([0, FLAG_HASH, GP14_HASH, rng.getrandbits(32), rng.getrandbits(32)])
                words += [kk, rng.choice([0, 1, 2, 3, rng.getrandbits(32)])]
            m.q(T + slots_off, m.new(struct.pack('<%dI' % len(words), *words)) if opt(0.9) else 0)
        else: m.q(T + slots_off, 0 if opt(0.5) else m.new(bytes(16)))
        m.w(T + cnt_off, ns)
    table(0x20, 0x10, 0x18, 0x18, lambda a: m.b(a + 0x16, rng.choice([0, 1, 2, 3, rng.getrandbits(8)])), 0x2c)
    def fobj(a):
        m.q(a, VT['flagobj']); m.q(a + 0x28, m.new(struct.pack('<I', rng.getrandbits(32))))
        m.w(a + 0x30, rng.choice([0, 1, 2, -1]))
    table(0x80, 0x70, 0x78, 0x40, fobj, 0x8c)
    m.b(T + 0x30, rng.getrandbits(8))
    RS = m.alloc(0xef8); m.w(RS + 0xef4, rng.choice([rf(rng, 4), f2b(1.0), f2b(60.0)]))
    if opt(0.8):
        LS = m.alloc(0xa98); n = rng.choice([0, 1, 2, 3]); m.w(LS + 0xa88, n)
        ents = m.alloc(0x20 * max(n, 1))
        for k in range(max(n, 1)): m.q(ents + 0x20 * k + 0x10, m.alloc(0x7c8) if opt(0.8) else 0)
        m.q(LS + 0xa90, ents); m.q(RS + 0xba8, LS)
    GS = m.alloc(0x1f0); m.q(GS + 0x1e8, RS)
    WM = 0
    has_source = 0
    if opt(0.9):
        WM = m.alloc(0x580)
        if opt(0.85):
            W = m.alloc(0x12e0); m.q(W, VT['wind_alt' if opt(0.4) else 'wind']); fl(W + 0x100, 10, 8); fl(W + 0x12bc, 10, 8)
            m.q(WM + 0x578, W); has_source = 1
    EV = 0
    st['envkey'] = 0
    def valobj():
        o = m.alloc(0x158); fl(o + 0x10, 10)
        v = m.alloc(0x20); fl(v + 0x10, 10); m.q(o + 0x150, v if opt(0.85) else 0)
        return o
    if opt(0.9):
        EV = m.alloc(0x50)
        if opt(0.8): m.q(EV + 0x28, valobj())
        n = rng.choice([0, 1, 2, 3, 5, 8])
        keys = sorted(rng.choice([ENV_KEY - 1, ENV_KEY + 1, rng.getrandbits(32), rng.getrandbits(32)]) for _ in range(n))
        if n and opt(0.6): keys[rng.randrange(n)] = ENV_KEY; keys.sort()
        arr = m.alloc(8 * (n + 1))
        ex = m.alloc(0x10); m.w(ex, rng.getrandbits(32)); m.q(ex + 8, valobj()); m.q(arr + 8 * n, ex)   # (past the count)
        for k in range(n):
            e = m.alloc(0x10); m.w(e, keys[k]); m.q(e + 8, valobj() if opt(0.9) else 0); m.q(arr + 8 * k, e)
        m.w(EV + 0x40, n if opt(0.95) else rng.choice([-1, n + 1 if n else 0])); m.q(EV + 0x48, arr)
        if n == 0 and u32(EV + 0x40) != 0: m.w(EV + 0x40, 0)
        st['envkey'] = valobj() if opt(0.6) else 0
    bands = []
    for k in range(3): bands += [rf(rng, 100), rf(rng, 120)] if opt(0.3) else [f2b(rng.uniform(0, 50)), f2b(rng.uniform(60, 300))]
    bb = b''
    for k in range(3): bb += struct.pack('<II', bands[2 * k], bands[2 * k + 1]) + bytes([rbyte(rng, 0.8), 0, 0, 0])
    uc.mem_write(BANDS, bb)
    for var, v in zip((V_F, V_SW, V_T, V_GS, V_WM, V_EV), (Fs, SW, T, GS, WM, EV)): uc.mem_write(var, struct.pack('<Q', v))

    # ---- the arguments
    unset = lambda: 0x7fc00000 if opt(0.7) else rf(rng, 100)
    args = m.alloc(0x38)
    m.put(args, bytes([rng.choice([0, 0, 1, 2])]) + rnd(rng, 3) + struct.pack('<6I', *[unset() for _ in range(6)]) +
          bytes([rng.getrandbits(8), rng.getrandbits(8), 0, 0]) + struct.pack('<4I', *[rf(rng, 200) for _ in range(4)]) +
          bytes([rng.choice([0, 0, 1]), rng.getrandbits(8)]))
    st['casts'] = casts
    st['m7'] = m7
    hdr = [C, V, args, Fs, SW, T, GS, WM, EV, VT['ubo'], VT['ubo_alt'], VT['ssb'], VT['ssb_alt'], VT['obj'], VT['wind'],
           VT['flagobj'], st['envkey'], has_source, T_STAGE, T_LOD, 0, 0, 0, 0]
    return m, hdr, bb, blocks, (V, copies, nc, has_source)

def run(C, V, args):
    st['log'] = []
    uc.mem_write(STK, bytes(0x100000))
    for gd in GUARDS: uc.mem_write(gd, b'\x00' if st['rng'].random() < 0.1 else b'\x01')
    for i in range(29): uc.reg_write(UC_ARM64_REG_X0 + i, 0)
    for i in range(32): uc.reg_write(UC_ARM64_REG_Q0 + i, 0)
    uc.reg_write(UC_ARM64_REG_X0, C); uc.reg_write(UC_ARM64_REG_X1, V); uc.reg_write(UC_ARM64_REG_X2, args)
    uc.reg_write(UC_ARM64_REG_SP, SP); uc.reg_write(UC_ARM64_REG_X30, STOP)
    uc.ctl_flush_tb()
    try: uc.emu_start(FN, STOP, count=3000000)
    except UcError as ex: raise RuntimeError('%s at %x (lr %x)' % (ex, R(UC_ARM64_REG_PC), R(UC_ARM64_REG_X30)))
    assert uc.reg_read(UC_ARM64_REG_PC) == STOP, hex(uc.reg_read(UC_ARM64_REG_PC))

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 2000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    hooks(); cover()
    out.write(struct.pack('<I', n))
    zero = bytes(DSIZE)
    for k in range(n):
        uc.mem_write(DATA, zero)
        m, hdr, bb, blocks, (V, copies, nc, has_source) = case(rng)
        before = np.frombuffer(bytes(uc.mem_read(DATA, DSIZE)), dtype='<u4')
        run(hdr[0], hdr[1], hdr[2])
        after = np.frombuffer(bytes(uc.mem_read(DATA, DSIZE)), dtype='<u4')
        diff = np.nonzero(before != after)[0]
        # U: the wind words of the copies written when there is no wind source (the engine's registers)
        ranges = []
        if not has_source:
            off, strd = st['m7']
            for it in range(5):
                blk = copies + 0x88 * (it if it < nc else 0)
                d = u64(blk + 0x18)
                ranges += [(d + off, 16), (d + off + strd, 16)]
        out.write(struct.pack('<I', len(m.chunks)))
        for a, b in m.chunks: out.write(struct.pack('<QI', a, len(b)) + b)
        out.write(struct.pack('<24Q', *hdr))
        out.write(bb)
        out.write(struct.pack('<I', len(blocks)) + b''.join(struct.pack('<Q', a) for a in blocks))
        cl = sorted(st['casts'].items())
        out.write(struct.pack('<I', len(cl)))
        for (o, t), r in cl: out.write(struct.pack('<3Q', o, t, r))
        out.write(struct.pack('<I', len(ranges)) + b''.join(struct.pack('<QQ', a, s) for a, s in ranges))
        lg = st['log']
        out.write(struct.pack('<I', len(lg)))
        for e in lg: out.write(struct.pack('<QQ', e[0], len(e) - 1) + struct.pack('<%dQ' % (len(e) - 1), *e[1:]))
        out.write(struct.pack('<I', len(diff)))
        out.write(np.stack([diff.astype('<u4') * 4, after[diff]], axis=1).astype('<u4').tobytes())
    print('strides: ' + STRIDES.hex(), file=sys.stderr)
    print('coverage: %d / %d' % (len(hits), (FN_END - FN) // 4), file=sys.stderr)
    print('unreached: ' + ' '.join('%x' % a for a in range(FN, FN_END, 4) if a not in hits), file=sys.stderr)

main()
