# Runs the engine's scene_env_procedural_update 0x80494700..0x8049972c (5131 instructions) under unicorn on random object
# graphs and writes each case with the engine's results for host.cpp (hr/port/env/env_update.cpp) and host_libs.cpp
# (libs/src/gsys/gsys_Env.cpp). Run from the image as is (PAC patched to nop / ret in the whole image): the update, the
# parameter getters around it (f_80494240 .. f_8049af90, gfx_msep_*, scene_env_param_node_list / _handle_list), the
# parent functions f_831c8970 / f_831c8a10 / f_80839630 / f_80839480, f_831fad80 / f_831fada0, math_vec4_load /
# math_vec4_scale. The type statics' guards are set (their first-time init does not change results).
# Patched to ret and logged with their arguments (the port's hooks; host.cpp replays each result and write):
#   the vfunc 0 cast (a per-case table (object, type) -> result), volume_fog_update, fluid_update (writes 8 random
#   grid words), water_surface_sim_update (writes 4 random words), sky_atmosphere_update, scene_env_height_map_params
#   (writes 32 random bytes to x0 / x1), scene_env_height_map_params_b (the same to its stack outputs),
#   util_hash_murmur64a_cstr (random, 0 at times), the release filter [vtable+0x20] (random; one in five sets the
#   handle's count), the hash seed [vtable+0x60], the flag object's ready count [vtable+0x20], the caster's
#   [vtable+0x30] / [vtable+0x20] (random floats), scene_env_procedural_lights, f_8048fee0, f_831b0320,
#   ubo_view_m19_write (f_8007b3c0), f_80492e10, f_80493d90, f_80499dd0, sun_shadow_split_update, f_80494020,
#   light_local_shadow_update (with the position's bytes), f_80493950, f_80499c70, env_light_gather (f_80366e00),
#   os_lock_mutex / os_unlock_mutex, ubo_view_small_block_write, math_powf / math_log10f (float32 results computed here),
#   libc_memcpy (does the copy; logs the source bytes). __cxa_guard_acquire / release are patched to ret (acquire
#   returns 1, release sets the guard): a tenth of the cases clear the guards, so the statics' init blocks run.
# Inputs: phases 0..4 and others; random parameter node pools with parent chains (DAG), own bits, link generations, cast
# failures, groups (empty, chained, a wrapped count); the handle present or not, its reference count and release
# (queue full / not, zero hash); the flag tables (probe chains, wrap, missing key, ready counts); the event name (the
# literal itself, copies, near misses, cut sizes); null optional objects; index clamps; float specials.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/env_update/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 chunk count, chunks (u64 address, u32 length, bytes) [the data region before; the rest 0];
# u64 scene, args (the a1 block: frame, view, phase); u64 globals[10] (the values of the variables behind g_84c9e740,
# g_84c9e8a0, g_84c9e180, g_84c9e898, g_84c9e090, g_84c9e870, g_84ca0448 and the addresses 0x84ea1bd0 (the caster
# fallback), 0x83f04fc4, 0x83f28c88); u32 nodes (u64 address, u64 class: 0 a WaterFogParam entry, 1 the env parameter
# P's class, 2 the ModelLodParam, 3 a stage node); u32 cast entries (u64 object, u64 type, u64 result); u32 log entries (u64 tag,
# u64 n, u64 words[n]); u32 changed words (u32 offset, u32 value) of the region after.
import random, struct, sys
import numpy as np
from unicorn import *
from unicorn.arm64_const import *

B, FN, FN_END = 0x80000000, 0x80494700, 0x8049972c
DATA, DSIZE = 0x10000000, 0x100000          # host.cpp maps the same address
STK, STOP, STUB = 0x20000000, 0x20100000, 0x30000000
SP = STK + 0x80000
LITERAL = 0x83cb8b71                        # "Dm_SY_Ocarina"
FALLBACK = 0x84ea1bd0                       # the caster fallback object (the address g_84cb5848 holds)
VSETUP_A, VSETUP_B = 0x83f04fc4, 0x83f28c88
KEY = 0xaae0bd8b
# the variables behind the GOT slots (the values the slots hold)
V_PLAYER, V_X, V_T, V_E898, V_EVENT, V_LSOWNER, V_QUEUE = (0x84e5e258, 0x84eb19d0, 0x84ea42a8, 0x84e9eab0, 0x84eb4840,
                                                           0x84e41668, 0x84e9f7c8)
# the type statics (x1 of the cast) -> the port's ParamType
TYPES = {0x84e5da18: 0, 0x84e5da08: 0, 0x84e5d9b0: 0, 0x84df44c0: 1, 0x84dffa70: 2}
GUARDS = (0x84df44c8, 0x84dffa78, 0x84e5d9b8, 0x84e5da10, 0x84e5da20)
F = dict(volfog=0x80491580, fluid=0x8048b8a0, water=0x8048d9a0, sky=0x80499fc0, hmap=0x8048ea60, hmapb=0x8048f4e0,
         hash=0x80689bf0, lights=0x80493480, consume=0x8048fee0, ef8=0x831b0320, vsetup=0x8007b3c0, ph3=0x80492e10,
         ph4=0x80493d90, c10=0x80499dd0, split=0x80492370, d60=0x80494020, local=0x8049dd00, ca8=0x80493950,
         vblocks=0x80499c70, gather=0x80366e00, lock=0x83c62460, unlock=0x83c62470, small=0x80075d40, powf=0x83c61d10,
         log10f=0x83c61e30, memcpy=0x83c62370, gacq=0x83c61ca0, grel=0x83c61cb0)
# stubs reached through vtables (vtables in the stub page, the same every case)
S_CAST, S_SEED, S_V20, S_V30, S_READY, S_FILTER = (STUB + 0x10 * k for k in range(6))
VT_PARAM, VT_CASTER, VT_FLAG, VT_FILTER = STUB + 0x800, STUB + 0x900, STUB + 0xa00, STUB + 0xb00
# log tags (host.cpp / host_libs.cpp use the same)
(T_CAST, T_VOLFOG, T_FLUID, T_WATER, T_SKY, T_HMAP, T_HMAPB, T_FILTER, T_SEED, T_HASH, T_READY, T_V30, T_V20, T_LIGHTS,
 T_CONSUME, T_EF8, T_VSETUP, T_PH3, T_PH4, T_C10, T_SPLIT, T_D60, T_LOCAL, T_CA8, T_VBLOCKS, T_GATHER, T_LOCK, T_UNLOCK,
 T_SMALL, T_POWF, T_LOG10F, T_MEMCPY) = range(1, 33)

img = np.frombuffer(open('work/re/oot/export/image.bin', 'rb').read(), dtype=np.uint8).copy()
w32 = img[:len(img) & ~3].view('<u4')
w32[(w32 == 0xd503237f) | (w32 == 0xd50323ff)] = 0xd503201f      # pacibsp / autibsp -> nop
w32[w32 == 0xd65f0fff] = 0xd65f03c0                               # retab -> ret
img = bytearray(img.tobytes())
def rd64(a): return struct.unpack_from('<Q', img, a - B)[0]
assert rd64(0x84c9e740) == V_PLAYER and rd64(0x84cb5848) == FALLBACK and rd64(0x84c9dee0) == VSETUP_A
for name, a in F.items():
    struct.pack_into('<I', img, a - B, 0xd65f03c0)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
uc.mem_map(DATA, DSIZE); uc.mem_map(STK, 0x100000); uc.mem_map(STOP, 0x1000); uc.mem_map(STUB, 0x1000)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
stubs = bytearray(struct.pack('<I', 0xd65f03c0) * 0x400)
for vt, ents in ((VT_PARAM, {0: S_CAST, 0x60: S_SEED}), (VT_CASTER, {0: S_CAST, 0x20: S_V20, 0x30: S_V30}),
                 (VT_FLAG, {0x20: S_READY}), (VT_FILTER, {0x20: S_FILTER})):
    for o, fn in ents.items(): struct.pack_into('<Q', stubs, vt - STUB + o, fn)
uc.mem_write(STUB, bytes(stubs))
for gd in GUARDS: uc.mem_write(gd, b'\x01')
uc.mem_write(FALLBACK, struct.pack('<Q', VT_CASTER))
LIT_BYTES = bytes(uc.mem_read(LITERAL, 16))
assert LIT_BYTES[:14] == b'Dm_SY_Ocarina\0'

M64 = 0xffffffffffffffff
st = {}
def R(r): return uc.reg_read(r)
def X(i): return uc.reg_read(UC_ARM64_REG_X0 + i)
def Sbits(i): return uc.reg_read(UC_ARM64_REG_Q0 + i) & 0xffffffff
def log(tag, *w): st['log'].append([tag] + [x & M64 for x in w])
def u64(a): return struct.unpack('<Q', uc.mem_read(a, 8))[0]
def set_s0(bits): uc.reg_write(UC_ARM64_REG_Q0, bits & 0xffffffff)
def f2b(x):
    try: return struct.unpack('<I', struct.pack('<f', x))[0]
    except OverflowError: return 0x7f800000 if x > 0 else 0xff800000
def b2f(b): return struct.unpack('<f', struct.pack('<I', b))[0]

def hooks():
    def on(addr, fn): uc.hook_add(UC_HOOK_CODE, lambda uc, a, sz, ud: fn(), begin=addr, end=addr)
    rng = lambda: st['rng']
    def cast():
        x0, x1 = X(0), X(1)
        t = TYPES.get(x1, 9)
        r = st['casts'].get((x0, t), 0)
        st['castlog'].add((x0, t, r))
        log(T_CAST, x0, t, r); uc.reg_write(UC_ARM64_REG_X0, r)
    def words(a, n): return list(struct.unpack('<%dI' % n, uc.mem_read(a, 4 * n)))
    def randwords(n):
        return [rf(rng(), 1000) for _ in range(n)]
    def fluid():
        w = randwords(8); uc.mem_write(X(0) + 0x2860, struct.pack('<8I', *w)); log(T_FLUID, X(0), X(1), X(2), *w)
    def water():
        w = randwords(4); uc.mem_write(X(0) + 0x1c0, struct.pack('<4I', *w)); log(T_WATER, X(0), X(1), X(2), *w)
    def hmap():
        w = randwords(8)
        uc.mem_write(X(0), struct.pack('<4I', *w[:4])); uc.mem_write(X(1), struct.pack('<4I', *w[4:]))
        log(T_HMAP, X(0), X(1), X(2), X(3) & 0xffffffff, Sbits(0), *w)
    def hmapb():
        w = randwords(8)
        uc.mem_write(X(0), struct.pack('<4I', *w[:4])); uc.mem_write(X(1), struct.pack('<4I', *w[4:]))
        log(T_HMAPB, X(2), Sbits(0), *w)
    def filt():
        r = rng().choice([0, 1, 2, 3, rng().getrandbits(32)])
        rc = rng().choice([0, 1, 2, 3, -1]) if rng().random() < 0.2 else None
        if rc is not None: uc.mem_write(X(1) + 0x164, struct.pack('<i', rc))
        log(T_FILTER, X(0), X(1), r, rc is not None, (rc or 0) & 0xffffffff); uc.reg_write(UC_ARM64_REG_X0, r)
    def seed():
        r = rng().getrandbits(64); log(T_SEED, X(0), r); uc.reg_write(UC_ARM64_REG_X0, r)
    def hsh():
        r = rng().choice([0, rng().getrandbits(64), rng().getrandbits(64)])
        log(T_HASH, X(0), X(1), r); uc.reg_write(UC_ARM64_REG_X0, r)
    def ready():
        r = rng().choice([-1, 0, 1, 2, 5]) & M64; log(T_READY, X(0), r); uc.reg_write(UC_ARM64_REG_X0, r)
    def v30():
        r = rf(rng(), 100); log(T_V30, X(0), r); set_s0(r)
    def v20():
        r = rf(rng(), 2); log(T_V20, X(0), r); set_s0(r)
    def powf():
        x, y = Sbits(0), Sbits(1)
        # float32 powf with C's specials (overflow and 0^negative: infinity, a negative base's fraction: NaN)
        with np.errstate(all='ignore'):
            r = np.power(np.array([x], dtype='<u4').view(np.float32), np.array([y], dtype='<u4').view(np.float32))
        v = int(r.view('<u4')[0])
        log(T_POWF, x, y, v); set_s0(v)
    def log10f():
        x = Sbits(0)
        import math
        f = b2f(x)
        if f != f or f < 0: v = 0x7fc00000
        elif f == 0: v = 0xff800000
        elif f == float('inf'): v = 0x7f800000
        else: v = f2b(math.log10(f))
        log(T_LOG10F, x, v); set_s0(v)
    def memcpy():
        d, s, n = X(0), X(1), X(2)
        b = bytes(uc.mem_read(s, n)); uc.mem_write(d, b)
        pad = b + bytes(-len(b) % 4)
        log(T_MEMCPY, d, n, *struct.unpack('<%dI' % (len(pad) // 4), pad))
    simple = {
        F['volfog']: lambda: log(T_VOLFOG, X(0), X(1), X(2)),
        F['sky']: lambda: log(T_SKY, X(0), X(1) & 0xffffffff, X(2), Sbits(0), Sbits(1)),
        F['lights']: lambda: log(T_LIGHTS, X(0), X(1), X(2), X(3) & 0xffffffff),
        F['consume']: lambda: log(T_CONSUME, X(0), X(1) & 0xffffffff, X(2), X(3)),
        F['ef8']: lambda: log(T_EF8, X(0), X(1), X(2), X(3)),
        F['vsetup']: lambda: log(T_VSETUP, X(0), X(1) & 0xffffffff, X(2) & 0xffffffff, X(3) & 0xffffffff,
                                 X(4) & 0xffffffff, X(5), X(6)),
        F['ph3']: lambda: log(T_PH3, X(0), X(1), X(2)),
        F['ph4']: lambda: log(T_PH4, X(0), X(1), X(2), X(3)),
        F['c10']: lambda: log(T_C10, X(0), X(1) & 0xffffffff),
        F['split']: lambda: log(T_SPLIT, X(0), X(1) & 0xffffffff, X(2), X(3), X(4), X(5)),
        F['d60']: lambda: log(T_D60, X(0)),
        F['local']: lambda: log(T_LOCAL, X(0), X(1), X(2) & 0xffffffff, X(3), X(4), *words(X(5), 3), Sbits(0), Sbits(1)),
        F['ca8']: lambda: log(T_CA8, X(0), X(1) & 0xffffffff),
        F['vblocks']: lambda: log(T_VBLOCKS, X(0), X(1), X(2), X(3)),
        F['gather']: lambda: log(T_GATHER, X(0), X(1) & 0xffffffff),
        F['lock']: lambda: log(T_LOCK, X(0)),
        F['unlock']: lambda: log(T_UNLOCK, X(0)),
        F['small']: lambda: log(T_SMALL, X(0)),
    }
    for a, fn in simple.items(): on(a, fn)
    for a, fn in ((S_CAST, cast), (F['fluid'], fluid), (F['water'], water), (F['hmap'], hmap), (F['hmapb'], hmapb),
                  (S_FILTER, filt), (S_SEED, seed), (F['hash'], hsh), (S_READY, ready), (S_V30, v30), (S_V20, v20),
                  (F['powf'], powf), (F['log10f'], log10f), (F['memcpy'], memcpy)):
        on(a, fn)
    # __cxa_guard_acquire / release: the first-time init of a type static runs (cases with the guards cleared)
    def gacq(): uc.reg_write(UC_ARM64_REG_X0, 1)
    def grel(): uc.mem_write(X(0), b'\x01')
    on(F['gacq'], gacq); on(F['grel'], grel)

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
SPECIAL = [0x7fc00000, 0xffc00000, 0x7fa00000, 0x7f800000, 0xff800000, 0, 0x80000000, 1, 0x7f7fffff, 0xff7fffff,
           0x3f800000, 0xbf800000]
def rf(rng, scale):
    k = rng.random()
    if k < st.get('special', 0.06): return rng.choice(SPECIAL)
    if k < 0.1: return rng.getrandbits(32)
    if k < 0.2: return f2b(float(rng.randint(-4, 4)))
    return f2b(rng.uniform(-scale, scale))
def rbyte(rng, p1=0.5): return 1 if rng.random() < p1 else rng.choice([0, 0, 2, rng.getrandbits(8)])

def case(rng, phase):
    m = Mem()
    st['rng'] = rng
    st['special'] = 0.3 if rng.random() < 0.2 else 0.04
    casts = {}
    def fl(a, scale=100, n=1): m.f(a, *[rf(rng, scale) for _ in range(n)])
    opt = lambda p: rng.random() < p
    # ---- parameter node pools: env nodes (P class), entry nodes (WaterFogParam), lod nodes, stage nodes
    def link(node, pool, idx, t):
        # the header at node+0x10: has_parent, link block, generation; the parent among the pool's lower indices
        k = rng.random()
        if idx == 0 or k < 0.2:
            m.q(node + 0x10, rng.choice([0, 0, 0, 1, rng.getrandbits(64)]) if k < 0.1 else 0)
            m.q(node + 0x18, 0); m.w(node + 0x20, rng.getrandbits(32))
            return
        gen = rng.getrandbits(32)
        obj = m.new(struct.pack('<QQ', VT_PARAM, 0))
        tgt = pool[rng.randrange(idx)]
        if opt(0.88): casts[(obj, t)] = tgt
        if opt(0.1): casts[(obj, 1 - t if t < 2 else 0)] = tgt
        blk = m.new(struct.pack('<QII', obj if opt(0.9) else 0, 0, gen if opt(0.88) else gen ^ 1))
        m.q(node + 0x10, rng.choice([1, 1, 1, 2, 1 << 40]))
        m.q(node + 0x18, blk if opt(0.93) else 0)
        m.w(node + 0x20, gen)
    def node(randomize=True):
        a = m.alloc(0x400)
        m.put(a, rnd(rng, 0x400) if randomize else bytes(0x400))
        m.q(a, VT_PARAM)
        return a
    def own_bytes(a, offs, p=0.55):
        for o in offs: m.b(a + o, rbyte(rng, p))
    def group(a, pool):
        # a group at a (count +8, nodes +0x10, next +0x18) with 0..2 groups chained after it
        def one(g, last):
            c = rng.choice([0, 1, 1, 2, 3, 3] + ([0xffffffff] if opt(0.05) else []))
            n = max(1, c if c < 8 else 1)
            arr = m.new(b''.join(struct.pack('<Q', rng.choice(pool)) for _ in range(n)))
            m.w(g + 8, c); m.q(g + 0x10, arr); m.q(g + 0x18, 0)
        groups = [a] + [m.alloc(0x20) for _ in range(rng.choice([0, 0, 1, 2]))]
        for i, g in enumerate(groups):
            if g != a: m.put(g, rnd(rng, 0x20))
            one(g, i == len(groups) - 1)
            if i: m.q(groups[i - 1] + 0x18, g)
    def entry_fields(a):
        for o in range(0x38, 0x8c, 4): fl(a + o, rng.choice([1, 2, 50]))
        m.w(a + 0x8c, rng.choice([0, 1, 2, 3, 3, 4, rng.randint(-6, 62), 5, 7]))
        own_bytes(a, range(0x90, 0x9d))
    entries = []
    for i in range(rng.randint(1, 6)):
        a = node(); entry_fields(a); link(a, entries, i, 0); entries.append(a)
    envs = []
    for i in range(rng.randint(1, 4)):
        a = node()
        for o in range(0xa0, 0x1a0, 4): fl(a + o, rng.choice([2, 100]))
        own_bytes(a, list(range(0x1b0, 0x1f2)))
        m.q(a + 0x38, rng.choice(entries))
        group(a + 0x48, entries)
        link(a, envs, i, 0); envs.append(a)
    lods = []
    for i in range(rng.randint(1, 3)):
        a = node(False); fl(a + 0x54, 50); own_bytes(a, [0x5a]); link(a, lods, i, 0); lods.append(a)
    stages = []
    for i in range(rng.randint(1, 4)):
        a = node()
        m.q(a + 0x168, rng.getrandbits(36) | 0x100000000)
        group(a + 0x200, entries)
        m.w(a + 0x334, rng.choice([1, 2, 3, 4, 0, rng.getrandbits(32)]))
        m.b(a + 0x346, rng.choice([0, 0, 1, rng.getrandbits(8)]))
        own_bytes(a, [0x3aa, 0x3ab, 0x3c5, 0x3cc])
        link(a, stages, i, 1); stages.append(a)
    st['nodes'] = [(a, 0) for a in entries] + [(a, 1) for a in envs] + [(a, 2) for a in lods] + [(a, 3) for a in stages]
    def holder(n):
        h = m.alloc(0x158); m.q(h + 0x150, n); return h
    # ---- the scene
    S = m.alloc(0x1600); m.put(S, rnd(rng, 0x1600))
    def arr(count, stride, fill=None):
        n = max(1, count)
        a = m.alloc(stride * n)
        if fill: 
            for k in range(n): fill(a + k * stride)
        return a
    cnt = lambda: rng.choice([0, 1, 1, 2, 3])
    nitems = cnt()
    def item(a):
        m.put(a, rnd(rng, 0x8d0))
        if opt(0.6):
            o = m.alloc(0x48); fl(o + 0x38, 100, 3); m.q(a + 8, o)
        else: m.q(a + 8, 0)
        m.q(a + 0x10, rng.getrandbits(36))
    m.w(S + 0x988, nitems); m.q(S + 0x990, arr(nitems, 0x8d0, item))
    need = phase == 0
    if need or opt(0.8):
        ls = m.alloc(0x1b0); m.put(ls, rnd(rng, 0x1b0)); m.q(S + 0x9a8, ls)
    else: m.q(S + 0x9a8, 0)
    co = m.alloc(0x20); n = cnt(); m.w(co + 0x10, n)
    m.q(co + 0x18, arr(n, 0x7408, lambda r: (fl(r + 0x7358, 100), fl(r + 0x7364, 2)))); m.q(S + 0xb28, co)
    sun = m.alloc(0x100); m.put(sun, rnd(rng, 0x100)); n = cnt(); m.w(sun + 0x10, n)
    m.q(sun + 0x18, arr(n, 0x10, lambda r: m.put(r, rnd(rng, 0x10)))); m.q(S + 0xb30, sun)
    m.q(S + 0xb60, rng.getrandbits(36))
    flu = m.alloc(0x2900); m.w(flu + 8, rng.getrandbits(32)); fl(flu + 0x2860, 10, 8)
    m.h(flu + 0x2895, rng.getrandbits(16)); m.q(S + 0xb68, flu)
    b78 = m.alloc(0x18); n = cnt(); m.w(b78 + 8, n)
    m.q(b78 + 0x10, arr(n, 0x28, lambda r: m.put(r, rnd(rng, 0x28)))); m.q(S + 0xb78, b78)
    b90 = m.alloc(0x30); fl(b90 + 0x18, rng.choice([1e-3, 10])); fl(b90 + 0x28, rng.choice([1e-3, 10])); m.q(S + 0xb90, b90)
    m.q(S + 0xba0, rng.getrandbits(36))
    lsh = m.alloc(0xc30)
    for o in (0xb88, 0xba4, 0xba8, 0xc20, 0xc24): fl(lsh + o, 10)
    m.q(S + 0xba8, lsh)
    c00 = m.alloc(0x320); m.put(c00, rnd(rng, 0x320)); m.q(S + 0xc00, c00)
    if phase in (0, 1) or opt(0.7):
        c10 = m.alloc(0x40); m.put(c10, rnd(rng, 0x40)); m.q(S + 0xc10, c10)
    else: m.q(S + 0xc10, 0)
    vb = m.alloc(0x40); n = rng.choice([0, 1, 2, 3]); m.w(vb + 0x18, n)
    m.q(vb + 0x20, m.new(b''.join(struct.pack('<Q', rng.getrandbits(36)) for _ in range(max(n, 1))))); m.q(S + 0xc18, vb)
    vf = m.alloc(0x1300)
    for o in (0x1168, 0x116c, 0x1170, 0x11a8, 0x1258, 0x125c): fl(vf + o, 10)
    for o in (0x1274, 0x1275, 0x1276): m.b(vf + o, rbyte(rng, 0.4))
    ctx = m.alloc(0x200); m.q(vf + 0x1250, ctx); m.q(S + 0xc50, vf)
    ws = m.alloc(0x1d0); fl(ws + 0x1c0, 10, 4); m.q(S + 0xc58, ws)
    c60 = m.alloc(0x2a0); fl(c60 + 0x29c, 10); m.q(S + 0xc60, c60)
    def sky():
        a = m.alloc(0xc00); m.put(a, rnd(rng, 0xc00))
        for o in list(range(0x678, 0x9d0, 4)) + list(range(0xab0, 0xaf4, 4)): fl(a + o, rng.choice([1, 100]))
        if opt(0.1): m.f(a + 0x6c0, *rng.choice([[0, 0, 0], [0x7f7fffff, 0x7f7fffff, 0], [0x7f800000, 0, 0], [1, 1, 1]]))
        f_ = m.alloc(0xb78); m.b(f_, rbyte(rng, 0.7)); m.b(f_ + 2, rbyte(rng, 0.7)); fl(f_ + 0xb74, 10)
        m.q(a + 0x528, f_)
        m.w(a + 0xbc0, rng.getrandbits(32) | (0x44 if opt(0.6) else 0))
        return a
    m.q(S + 0xc98, sky()); m.q(S + 0xca0, sky())
    if opt(0.7):
        ca8 = m.alloc(0x1f0); n = cnt(); m.w(ca8 + 0x1c0, n); m.b(ca8 + 0x1e8, rng.getrandbits(8))
        m.q(ca8 + 0x1c8, arr(n, 0x388)); m.q(S + 0xca8, ca8)
    else: m.q(S + 0xca8, 0)
    m.q(S + 0xd28, holder(envs[-1])); m.q(S + 0xd50, holder(lods[-1]))
    m.q(S + 0xef8, rng.getrandbits(36) if opt(0.5) else 0)
    for o in (0xd94, 0xd98, 0xd9c, 0xdb0, 0xdbc, 0xdc4, 0xdc8, 0xdcc, 0xdd0, 0xddc, 0xde0, 0xde8, 0xe58, 0xe5c, 0xe68,
              0xe78, 0xe7c, 0xeb0, 0xeb4, 0xeb8, 0xed0, 0xef0, 0xef4, 0x14f8, 0x1508, 0x150c, 0x1528, 0x152c, 0x1534,
              0x1540, 0xd84, 0xd88, 0xd80):
        fl(S + o, rng.choice([1, 100, 1000]))
    fl(S + 0xdd4, rng.choice([1, 2]))
    for o in (0x1544, 0xe80, 0x11a0, 0x11a1, 0x11a2, 0x11a3, 0x11d5, 0x1555): m.b(S + o, rbyte(rng, 0.4))
    m.w(S + 0x153c, rng.choice([1, 2, 3, 4, 4, 0, rng.getrandbits(32)]))
    # ---- the frame
    Fm = m.alloc(0x3c00)
    m.b(Fm + 0x190c, rng.getrandbits(8)); m.b(Fm + 0x2ee2, rng.getrandbits(8)); fl(Fm + 0x3b40, rng.choice([0.1, 2]))
    n = cnt(); m.w(Fm + 0x130, n)
    def srec(r):
        if phase != 0 and opt(0.15): m.q(r + 0x5f0, 0)
        else:
            C = m.alloc(0x200); m.h(C + 0x8a, rng.getrandbits(16))
            def casterobj():
                o = m.new(struct.pack('<QQ', VT_CASTER, 0))
                if opt(0.8): casts[(o, 2)] = m.new(struct.pack('<QQ', VT_CASTER, 0))
                return o
            m.q(C + 0x80, casterobj() if opt(0.6) else 0)
            if opt(0.5):
                c1 = m.alloc(0x168); m.q(c1 + 0x160, casterobj() if opt(0.8) else 0); m.q(C + 0x1f0, c1)
            if opt(0.6):
                t = m.alloc(0x38); fl(t, 10, 14); m.q(C + 0x78, t)
            m.q(r + 0x5f0, C)
        x = m.alloc(0x108)
        if opt(0.8):
            l = m.alloc(0x50); m.put(l, rnd(rng, 0x50)); m.q(x + 0x100, l)
        m.q(r + 0x5f8, x)
    m.q(Fm + 0x138, arr(n, 0x5548, srec))
    if opt(0.7): casts[(FALLBACK, 2)] = m.new(struct.pack('<QQ', VT_CASTER, 0))
    ll = m.alloc(0x1100)
    for o in range(0x1008, 0x10ac, 0x20): fl(ll + o, 100)
    m.q(Fm + 0x168, ll)
    n = cnt(); m.w(Fm + 0xd58, n)
    m.q(Fm + 0xd60, arr(n, 0x15d0, lambda r: m.q(r + 0x378, m.new(struct.pack('<3I', *[rf(rng, 10) for _ in range(3)])))))
    if opt(0.8):
        c = m.alloc(0x530); fl(c + 0x528, 1); m.q(Fm + 0xcf8, c)
    a58 = m.alloc(0x1200)
    m.b(a58 + 0x148, rbyte(rng)); fl(a58 + 0x208, 10); m.w(a58 + 0x268, rng.choice([f2b(2), f2b(3), f2b(1.9), rf(rng, 4)]))
    m.b(a58 + 0x10e0, rbyte(rng, 0.7))
    if phase == 0 or opt(0.85): m.q(Fm + 0x1a58, a58)
    if opt(0.7):
        a70 = m.alloc(0x2c0); n = cnt(); m.w(a70 + 0x1c0, n); m.w(a70 + 0x278, rng.getrandbits(32))
        m.q(a70 + 0x1c8, arr(n, 0x140, lambda r: fl(r + 0x128, 10))); m.q(Fm + 0x1a70, a70)
    if opt(0.7):
        b28 = m.alloc(0x2c0); m.b(b28 + 0x2b0, rng.getrandbits(8)); m.q(Fm + 0x1b28, b28)
    vr = m.alloc(0x18); n = cnt(); m.w(vr + 8, n)
    m.q(vr + 0x10, arr(n, 0x53d8, lambda r: m.w(r + 4, rng.getrandbits(32)))); m.q(Fm + 0x1b70, vr)
    n = cnt(); m.w(Fm + 0x3278, n)
    m.q(Fm + 0x3280, arr(n, 0x830, lambda r: m.b(r + 0x810, rng.getrandbits(8))))
    f30 = m.alloc(0xb40); m.w(f30 + 0xb30, rng.choice([0, 1, 2, rng.getrandbits(32)])); m.q(Fm + 0x30f0, f30)
    # ---- the view
    V = m.alloc(0x5600)
    m.b(V + 8, rng.choice([0, 0, 1, 2, 3, 200])); m.w(V + 0x5d0, rng.getrandbits(32))
    m.b(V + 0x54df, rng.choice([0, 1, 2, -1, -100, 3])); m.b(V + 0x54e0, rng.choice([0, 1, 2]))
    cams = m.alloc(3 * 0x480); m.put(cams, rnd(rng, 3 * 0x480))
    for k in range(3):
        for o in (0x3c, 0x4c, 0x5c, 0x228, 0x22c): fl(cams + k * 0x480 + o, 1000)
    m.q(V + 0x18, cams)
    if opt(0.8):
        vs = m.alloc(0x130)
        m.w(vs + 0x14, rng.getrandbits(32)); m.w(vs + 0x114, rng.getrandbits(32))
        m.w(vs + 0x2c, rng.choice([-1, 0, 1, 5])); m.w(vs + 0x12c, rng.choice([-1, 0, 1, 5]))
        m.q(V + 0x600, vs)
    args = m.new(struct.pack('<QQi4x', Fm, V, phase))
    # ---- the globals
    P_ = m.alloc(0x300); m.put(P_, rnd(rng, 0x300)); fl(P_ + 0x29c, 100, 5)
    m.b(P_ + 0x2e5, rng.choice([0, 0, 1, 2]))
    X_ = m.alloc(0x40)
    if opt(0.85):
        H = m.alloc(0x168)
        nb = m.alloc(32); m.put(nb, rnd(rng, 32))
        m.q(H + 0x38, nb + 4); m.w(H + 0x40, rng.randint(0, 20)); m.w(H + 0x164, rng.choice([0, 1, 1, 2, 5]))
        top = stages[-1] if opt(0.9) else 0
        m.q(H + 0x150, top)
        if top and opt(0.9): casts[(top, 1)] = top
        m.q(X_ + 0x38, H)
    T = m.alloc(0x90)
    def table(slots_off, count_off, n_off, arr_off, stride, mkval, cnt_slot_off):
        ns = rng.choice([0, 1, 2, 4, 7])
        nvals = rng.choice([0, 1, 2, 3])
        vals = m.alloc(stride * max(nvals, 1) + 0x40)
        for k in range(max(nvals, 1)): mkval(vals + k * stride)
        m.q(T + arr_off, vals); m.w(T + n_off, nvals)
        if ns:
            words = []
            start = KEY % ns
            for k in range(ns):
                kk = rng.choice([0, KEY, rng.getrandbits(32), rng.getrandbits(32)]) if (k - start) % ns < rng.randint(1, ns) else rng.choice([0, rng.getrandbits(32)])
                words += [kk, rng.choice([0, 1, 2, 3, rng.getrandbits(32)])]
            m.q(T + slots_off, m.new(struct.pack('<%dI' % len(words), *words)) if opt(0.9) else 0)
        else: m.q(T + slots_off, 0 if opt(0.5) else m.new(bytes(16)))
        m.w(T + cnt_slot_off, ns)
    table(0x20, 0, 0x10, 0x18, 0x18, lambda a: m.b(a + 0x16, rng.getrandbits(8)), 0x2c)
    def fobj(a):
        m.q(a, VT_FLAG); m.q(a + 0x28, m.new(struct.pack('<I', rng.getrandbits(32))))
    table(0x80, 0, 0x70, 0x78, 0x40, fobj, 0x8c)
    e898 = m.alloc(0x4d8); m.b(e898 + 0x4d2, rng.getrandbits(8))
    ev = 0
    if opt(0.7):
        ev = m.alloc(0x70)
        if opt(0.85):
            no = m.alloc(0x18)
            k = rng.random()
            if k < 0.3: buf = LITERAL
            else:
                bb = m.alloc(32)
                s = rng.choice([b'Dm_SY_Ocarina\0', b'Dm_SY_Ocarina\0', b'Dm_SY_Ocarinb\0', b'Dm_SY_Ocarina2', b'Dm\0',
                                b'\0', b'Dm_SY_Ocarin\0'])
                m.put(bb, rnd(rng, 32)); m.put(bb + 4, s); buf = bb + 4
            m.q(no + 8, buf)
            m.w(no + 0x10, rng.randint(1, 14) if buf == LITERAL else rng.randint(0, 20))
            m.q(ev + 0x68, no)
        else: m.q(ev + 0x68, 0)
    cap = rng.choice([4, 8])
    ring = m.new(bytes(8 * cap))
    filt = m.new(struct.pack('<Q', VT_FILTER))
    q = m.alloc(0x78)
    m.q(q + 0x18, filt)
    head = rng.getrandbits(32)
    m.put(q + 0x60, struct.pack('<iIQII', cap, 0, ring, head, (head - rng.choice([0, 1, cap - 1, cap, cap + 3])) & 0xffffffff))
    glob = [P_, X_, T, e898, ev, rng.getrandbits(36), q]
    for var, v in zip((V_PLAYER, V_X, V_T, V_E898, V_EVENT, V_LSOWNER, V_QUEUE), glob): uc.mem_write(var, struct.pack('<Q', v))
    st['casts'] = casts
    return m, S, args, glob + [FALLBACK, VSETUP_A, VSETUP_B]

def run(S, args):
    st['log'] = []; st['castlog'] = set()
    uc.mem_write(STK, bytes(0x100000))
    for gd in GUARDS: uc.mem_write(gd, b'\x00' if st['rng'].random() < 0.1 else b'\x01')
    for i in range(29): uc.reg_write(UC_ARM64_REG_X0 + i, 0)
    for i in range(32): uc.reg_write(UC_ARM64_REG_Q0 + i, 0)
    uc.reg_write(UC_ARM64_REG_X0, S); uc.reg_write(UC_ARM64_REG_X1, args)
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
    phases = [0] * 12 + [1] * 5 + [2] * 3 + [3, 4, 4, -1, 5, 7]
    for k in range(n):
        uc.mem_write(DATA, zero)
        phase = rng.choice(phases)
        m, S, args, glob = case(rng, phase)
        before = np.frombuffer(bytes(uc.mem_read(DATA, DSIZE)), dtype='<u4')
        run(S, args)
        uc.mem_write(LITERAL, LIT_BYTES)
        after = np.frombuffer(bytes(uc.mem_read(DATA, DSIZE)), dtype='<u4')
        diff = np.nonzero(before != after)[0]
        out.write(struct.pack('<I', len(m.chunks)))
        for a, b in m.chunks: out.write(struct.pack('<QI', a, len(b)) + b)
        out.write(struct.pack('<QQ', S, args) + struct.pack('<10Q', *glob))
        out.write(struct.pack('<I', len(st['nodes'])))
        for a, c in st['nodes']: out.write(struct.pack('<QQ', a, c))
        cl = sorted(st['casts'].items())
        out.write(struct.pack('<I', len(cl)))
        for (o, t), r in cl: out.write(struct.pack('<3Q', o, t, r))
        lg = st['log']
        out.write(struct.pack('<I', len(lg)))
        for e in lg: out.write(struct.pack('<QQ', e[0], len(e) - 1) + struct.pack('<%dQ' % (len(e) - 1), *e[1:]))
        out.write(struct.pack('<I', len(diff)))
        out.write(np.stack([diff.astype('<u4') * 4, after[diff]], axis=1).astype('<u4').tobytes())
    reached = len(hits)
    print('coverage: %d / %d' % (reached, (FN_END - FN) // 4), file=sys.stderr)
    print('unreached: ' + ' '.join('%x' % a for a in range(FN, FN_END, 4) if a not in hits), file=sys.stderr)

main()
