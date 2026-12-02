# Runs the engine's water_surface_sim_update 0x8048d9a0 (with its getters 0x8048d940..0x8048f4d8 and the parent
# functions 0x80839480 / 0x80839a90 / 0x831db490 / 0x82bf1860 from the image) under unicorn on random object graphs
# and writes the cases with the engine's results and the call log for host_libs.cpp. pacibsp / retab / autibsp are patched
# to nop / ret / nop; the type statics' guards are set (the first-time init has no effect on the results).
# Stubbed (each logged with its arguments and its result; host_libs.cpp replays the log and checks the arguments):
#   the vfunc 0 cast (returns [object+8]), f_8035a0f0 (the camera: 0 or a random camera), the IntParam getter
#   [vtable+0x80] (a random int), scene_env_height_map_params (writes 32 random bytes to x0 / x1), the release filter
#   [vtable+0x20] (random; one in five sets the handle's count to 0..3 or -1), the hash seed [vtable+0x60] (random), util_hash_murmur64a_cstr (random, 0 at times), the
#   block alignment [vtable+0x28] (a power of two or random), libc_memcpy (logs dst and the 0x80 source bytes, writes
#   nothing), nvnMemoryPoolGetFlags (random), nvnMemoryPoolFlushMappedRange (logs).
# Usage (repository root):
#   work/venv/bin/python -I hr/port/tests/water_surface_sim_update/emu.py <cases.bin> [n] [seed]
# File: u32 n, then per case: u32 chunk count, chunks (u64 address, u32 length, bytes), u64 params[3] (sim, frame,
# view), u64 globals[7] (the objects g_84c9e870, g_84c9e878, g_84c9e740, g_84c9e888, g_84c9e8a0, g_84c9e090,
# g_84ca0448 hold), u8 residue[0x80] (the stack bytes of the cUBO at entry), u32 log entry count, entries (u64 tag,
# u64 n, u64 words[n]), u32 crc32 of the data region after the call.
import os, random, struct, sys, zlib
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
img = bytearray(open(IMG, 'rb').read())
RET = 0xd65f03c0
for lo, hi in ((0x8048d940, 0x8048f4d8), (0x80839480, 0x80839530), (0x80839a90, 0x80839b40),
               (0x831db490, 0x831db540), (0x82bf1860, 0x82bf1910)):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)   # pacibsp / autibsp -> nop
        if w == 0xd65f0fff: struct.pack_into('<I', img, a - B, RET)                         # retab -> ret
F_CAM, F_HMAP, F_HASH, F_COPY = 0x8035a0f0, 0x8048ea60, 0x80689bf0, 0x8572f020
for a in (F_CAM, F_HMAP, F_HASH, F_COPY): struct.pack_into('<I', img, a - B, RET)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
DATA, DSIZE = 0x10000000, 0x80000           # host_libs.cpp maps the same address
STK, STOP, STUB = 0x20000000, 0x20100000, 0x30000000
uc.mem_map(DATA, DSIZE)
uc.mem_map(STK, 0x100000)
uc.mem_map(STOP, 0x1000)
uc.mem_map(STUB, 0x1000)
uc.mem_write(STUB, struct.pack('<I', RET) * 0x400)
SP = STK + 0x80000
S_CAST, S_INT, S_FILTER, S_SEED, S_ALIGN, S_FLAGS, S_FLUSH = (STUB + 0x10 * k for k in range(7))
# the type statics (addresses the casts take) and their guards; the pfn slots
T_STAGE_STATIC, T_ENV_STATIC, T_WSIM_STATIC = 0x84df44c0, 0x84e41658, 0x84e5e1b0
T_ENV_STATICS = (T_WSIM_STATIC, T_ENV_STATIC)
for gd in (0x84df44c8, 0x84e5e1b8, 0x84e41660): uc.mem_write(gd, b'\x01')
uc.mem_write(T_STAGE_STATIC, struct.pack('<Q', 0x849a5bb0))
for s in T_ENV_STATICS: uc.mem_write(s, struct.pack('<Q', 0x84994a78))
uc.mem_write(0x84d673b8, struct.pack('<Q', S_FLAGS))
uc.mem_write(0x84d67390, struct.pack('<Q', S_FLUSH))
GLOBALS = [0x84e41668, 0x84e9ee58, 0x84e5e258, 0x84eb19e0, 0x84eb19d0, 0x84eb4840, 0x84e9f7c8]
NAMES = {0x83d056b9: b'HyruleField_Adult', 0x83cba692: b'HyruleField_Child', 0x83cf9938: b'KakarikoVillage',
         0x83e0675c: b'Dungeon'}
DEFAULT_GETTERS = [0x834afa20, 0x834b03c0, 0x834aff10]

# log tags (host_libs.cpp uses the same)
T_CAST, T_CAM, T_INT, T_HMAP, T_FILTER, T_SEED, T_HASH, T_ALIGN, T_COPY, T_FLAGS, T_FLUSH = range(1, 12)
M64 = 0xffffffffffffffff
st = {'log': [], 'rng': None}
def reg(r): return uc.reg_read(r)
def log(tag, *w): st['log'].append([tag] + [x & M64 for x in w])
def u64(a): return struct.unpack('<Q', uc.mem_read(a, 8))[0]

def hooks():
    def on(addr, fn): uc.hook_add(UC_HOOK_CODE, lambda uc, a, sz, ud: fn(), begin=addr, end=addr)
    def cast():
        x0, x1 = reg(UC_ARM64_REG_X0), reg(UC_ARM64_REG_X1)
        t = {T_ENV_STATIC: 0, T_STAGE_STATIC: 1, T_WSIM_STATIC: 2}.get(x1, 9)   # host_libs.cpp: SimParamType
        r = u64(x0 + 8)   # (pure: host_libs.cpp answers the same, by the type)
        st['casts'].append((x0, t, r)); uc.reg_write(UC_ARM64_REG_X0, r)
    def cam():
        r = st['cam']
        log(T_CAM, reg(UC_ARM64_REG_X0), r); uc.reg_write(UC_ARM64_REG_X0, r)
    def intget():
        x0 = reg(UC_ARM64_REG_X0); r = st['rng'].choice([0, 1, -1, st['rng'].getrandbits(32)]) & 0xffffffff
        log(T_INT, x0, r); uc.reg_write(UC_ARM64_REG_X0, r)
    def hmap():
        b = bytes(st['rng'].getrandbits(8) for _ in range(32))
        uc.mem_write(reg(UC_ARM64_REG_X0), b[:16]); uc.mem_write(reg(UC_ARM64_REG_X1), b[16:])
        log(T_HMAP, reg(UC_ARM64_REG_X2), reg(UC_ARM64_REG_X3), reg(UC_ARM64_REG_S0) & 0xffffffff,
            *struct.unpack('<8I', b))
    def filt():
        rng = st['rng']; r = rng.choice([0, 1, 2, 3, rng.getrandbits(32)])
        # at times the filter changes the handle's count (the release's final cas then fails: the engine decrements again)
        rc = rng.choice([0, 1, 2, 3, -1]) if rng.random() < 0.2 else None
        if rc is not None: uc.mem_write(reg(UC_ARM64_REG_X1) + 0x164, struct.pack('<i', rc))
        log(T_FILTER, reg(UC_ARM64_REG_X0), reg(UC_ARM64_REG_X1), r, rc is not None, rc or 0)
        uc.reg_write(UC_ARM64_REG_X0, r)
    def seed():
        r = st['rng'].getrandbits(64)
        log(T_SEED, reg(UC_ARM64_REG_X0), r); uc.reg_write(UC_ARM64_REG_X0, r)
    def hsh():
        r = st['rng'].choice([0, st['rng'].getrandbits(64), st['rng'].getrandbits(64)])
        log(T_HASH, reg(UC_ARM64_REG_X0), reg(UC_ARM64_REG_X1), r); uc.reg_write(UC_ARM64_REG_X0, r)
    def align():
        uc.reg_write(UC_ARM64_REG_X0, st['align'])
    def copy():
        st['copies'].append(reg(UC_ARM64_REG_X0))
        uc.mem_write(reg(UC_ARM64_REG_X0), bytes(uc.mem_read(reg(UC_ARM64_REG_X1), reg(UC_ARM64_REG_X2))))
    def flags():
        r = struct.unpack('<I', uc.mem_read(reg(UC_ARM64_REG_X0) + 0x108, 4))[0]
        uc.reg_write(UC_ARM64_REG_X0, r)
    def flush(): log(T_FLUSH, reg(UC_ARM64_REG_X0), reg(UC_ARM64_REG_X1), reg(UC_ARM64_REG_X2))
    for a, fn in ((S_CAST, cast), (F_CAM, cam), (S_INT, intget), (F_HMAP, hmap), (S_FILTER, filt), (S_SEED, seed),
                  (F_HASH, hsh), (S_ALIGN, align), (F_COPY, copy), (S_FLAGS, flags), (S_FLUSH, flush)):
        on(a, fn)

COVER = {0x8048e234: 'bit6 clear', 0x8048e260: 'bit5 clear', 0x8048da64: 'no height', 0x8048e250: 'height',
         0x8048e204: 'return', 0x8048e274: 'short d', 0x8048e280: 'inf d', 0x8048e258: 'paused',
         0x8048dc48: 'stage', 0x8048dc80: 'env int', 0x8048e3dc: 'env empty', 0x8048dd8c: 'other name',
         0x8048dcf4: 'not adult', 0x8048e408: 'release', 0x8048e454: 'ring push', 0x8048ddc4: 'obj090',
         0x8048e0c8: 'hmap', 0x8048e820: 'flush', 0x8048e2c8: 'parent', 0x8048f498: 'int call',
         0x8048d964: 'name parent', 0x8048e978: 'normal parent'}
hits = dict.fromkeys(COVER, 0)
def cover():
    def on(uc, a, sz, ud): hits[a] += 1
    for a in COVER: uc.hook_add(UC_HOOK_CODE, on, begin=a, end=a)

class Mem:
    def __init__(self): self.chunks, self.top = [], DATA
    def alloc(self, n, align=16):
        self.top = (self.top + align - 1) & ~(align - 1)
        a = self.top; self.top += n
        assert self.top <= DATA + DSIZE
        return a
    def put(self, a, b):
        b = bytes(b); uc.mem_write(a, b); self.chunks.append((a, b))
    def new(self, b, align=16):
        a = self.alloc(len(b), align); self.put(a, b); return a

def rnd(rng, n): return bytearray(rng.getrandbits(8) for _ in range(n))
def fb(x): return struct.unpack('<I', struct.pack('<f', x))[0]
SPECIAL = [0x7fc00000, 0xffc00000, 0x7f800000, 0xff800000, 0, 0x80000000, 1, 0x7f7fffff, 0xff7fffff]
def rf(rng, scale):
    k = rng.random() if st['special'] else 0.15 + 0.85 * rng.random()
    if k < 0.08: return rng.choice(SPECIAL)
    if k < 0.12: return rng.getrandbits(32)
    if k < 0.2: return fb(float(rng.randint(-20, 20)))
    return fb(rng.uniform(-scale, scale))

def vtable(m, entries):
    t = bytearray(0x90)
    for off, fn in entries.items(): struct.pack_into('<Q', t, off, fn)
    return m.new(t)

def header(rng, m, buf, parents):
    # the ParamHeader fields: has_parent, link -> block {object -> [object+8] the cast result, generation}
    vt = st['vt_param']
    struct.pack_into('<QQ', buf, 0, vt, rng.choice([1] * 6 + [0]))
    k = rng.random()
    if k < 0.25 or not parents:
        struct.pack_into('<Q', buf, 0x10, rng.choice([0, 0, rng.getrandbits(64)]) if k < 0.25 else 0)
        struct.pack_into('<Q', buf, 0x18, 0)
        return
    gen = rng.getrandbits(32)
    tgt = rng.choice(parents + [0])
    obj = m.new(struct.pack('<QQ', vt, tgt))
    blk = m.new(struct.pack('<QII', rng.choice([obj, obj, obj, 0]), 0, gen if rng.random() < 0.85 else gen ^ 1))
    struct.pack_into('<QQI', buf, 0x10, 1, rng.choice([blk, blk, blk, 0]), gen)

def chain(rng, m, size, make, n):
    # n nodes, each may link to one made before it (the parents)
    made = []
    for _ in range(n):
        b = make()
        header(rng, m, b, made)
        made.append(m.new(b))
    return made[-1]

def case(rng):
    m = Mem()
    st['rng'] = rng
    st['casts'], st['copies'] = [], []
    st['align'] = rng.choice([1, 0x40, 0x100])
    st['special'] = rng.random() < 0.3   # (the rest of the cases has ordinary floats only)
    st['vt_param'] = vtable(m, {0: S_CAST, 0x60: S_SEED})
    # the water sim param chain
    def wsp():
        b = rnd(rng, 0x78)
        for i, o in enumerate(range(0x38, 0x5c, 4)):
            struct.pack_into('<I', b, o, rng.choice([1, 6, 0, -3 & 0xffffffff]) if o in (0x44, 0x4c) else rf(rng, 20))
        for o in range(0x6c, 0x75): b[o] = rng.choice([0, 1, 2, 3])
        return b
    p = chain(rng, m, 0x78, wsp, rng.randint(1, 3))
    holder = rnd(rng, 0x158); struct.pack_into('<Q', holder, 0x150, p); holder = m.new(holder)
    # records
    recs = bytearray()
    blk_vt = vtable(m, {0x28: S_ALIGN})
    for _ in range(4):
        r = rnd(rng, 0x8b8)
        ent = m.new(struct.pack('<II', rng.getrandbits(32), rng.choice([0, 0x10])))
        lay = m.new(struct.pack('<Q', ent))
        inner = rnd(rng, 0x108); struct.pack_into('<Q', inner, 0x100, m.alloc(0x800, 64)); inner = m.new(inner)
        mem = rnd(rng, 0x18); struct.pack_into('<Q', mem, 0x10, inner); mem = m.new(mem)
        b = 0x810
        struct.pack_into('<Q', r, b, blk_vt)
        struct.pack_into('<Q', r, b + 0x10, lay)
        struct.pack_into('<Q', r, b + 0x20, rng.choice([0, 0x40, 0x30]))
        pool = rnd(rng, 0x118); struct.pack_into('<I', pool, 0x108, rng.choice([0, 4, 0xfffffff, rng.getrandbits(32)]))
        struct.pack_into('<Q', r, b + 0x30, rng.choice([0, m.new(pool)]))
        struct.pack_into('<Q', r, b + 0x38, mem)
        struct.pack_into('<I', r, b + 0x40, rng.choice([0x80, 0x100, 0xc0]))
        struct.pack_into('<H', r, b + 0x48, rng.choice([1, 2, 3]))
        r[b + 0x4a] = rng.choice([2, 0x12])
        struct.pack_into('<ii', r, 0x8a0, rng.randint(-50, 50), rng.randint(-50, 50))
        recs += r
    recs_a = m.new(recs)
    sim = rnd(rng, 0x1f0)
    sim[0xc] = 1 if rng.random() < 0.95 else rng.choice([0, 2])
    struct.pack_into('<I', sim, 8, rng.getrandbits(32))
    struct.pack_into('<IIQ', sim, 0x20, rng.choice([0, 1, 2, 3, 4]), 0, recs_a)
    struct.pack_into('<I', sim, 0x1e0, rf(rng, 100))
    struct.pack_into('<Q', sim, 0x1e8, holder)
    sim_a = m.new(sim)
    st['sim'] = sim_a
    frame = m.alloc(0x1b34)
    m.put(frame + 0x1b30, struct.pack('<I', rng.choice([0, 0x80000000, fb(1 / 30), fb(1e-8), rf(rng, 1)])))
    view = m.new(bytes([0] * 8 + [rng.choice([0, 1, 2, 3, 200])] + [0] * 7))
    # A, 878, 740
    a = rnd(rng, 0x470)
    struct.pack_into('<I', a, 0x2fc, rng.choice([0, 0x200, rng.getrandbits(32)]))
    struct.pack_into('<I', a, 0x3ac, rf(rng, 100))
    struct.pack_into('<I', a, 0x468, rng.choice([0x7fc00000, 0x7fc00000, rf(rng, 100)]))
    o878 = rnd(rng, 0x128); struct.pack_into('<I', o878, 0x120, rng.choice([0, 0x200, rng.getrandbits(32)]))
    o740 = rnd(rng, 0x2b8); struct.pack_into('<I', o740, 0x2b0, rng.choice([fb(16), fb(17), 0x7fc00000, rf(rng, 40)]))
    # the camera
    cam = 0
    if rng.random() < 0.92:
        rec = rnd(rng, 0x50)
        eye = [rf(rng, 1000) for _ in range(3)]
        look = [rf(rng, 1000) for _ in range(3)]
        k = rng.random()
        if k < 0.1: look = list(eye)
        elif k < 0.15 and st['special']: look = [fb(3e38), fb(-3e38), fb(3e38)]; eye = [fb(-3e38), fb(3e38), fb(-3e38)]
        struct.pack_into('<6I', rec, 0x38, *(eye + look))
        cam = m.new(struct.pack('<QQ', 0, m.new(rec)))
    st['cam'] = cam
    # the stage
    def ip(parent):
        b = rnd(rng, 0x28)
        fn = rng.choice(DEFAULT_GETTERS + [S_INT])
        struct.pack_into('<Q', b, 0, vtable(m, {0x80: fn}))
        struct.pack_into('<Q', b, 0x10, parent)
        return b
    def envn():
        b = rnd(rng, 0x90)
        s = rng.choice([b'', b'x', b'Default'])
        struct.pack_into('<Q', b, 0x38, m.new(s + b'\0'))
        par = m.new(ip(0)) if rng.random() < 0.4 else 0
        b[0x40:0x68] = ip(par)
        b[0x86] = rng.choice([0, 1]); b[0x88] = rng.choice([0, 1])
        return b
    env = chain(rng, m, 0x90, envn, rng.randint(1, 3))
    def stn():
        b = rnd(rng, 0x3c8)
        nm = rng.choice(list(NAMES) + ['copy', 'copy', 'other'])
        if nm == 'copy': nm = m.new(rng.choice(list(NAMES.values())) + b'\0')
        elif nm == 'other': nm = m.new(rng.choice([b'Dungeon2', b'Dungeo', b'', b'HyruleField_Adul']) + b'\0')
        struct.pack_into('<Q', b, 0x100, nm)
        struct.pack_into('<Q', b, 0x168, env)
        struct.pack_into('<I', b, 0x2c4, rng.choice([0xf, 0xf, 0, rng.getrandbits(32)]))
        for o in (0x371, 0x3b9, 0x3c5): b[o] = rng.choice([0, 1])
        return b
    node = chain(rng, m, 0x3c8, stn, rng.randint(1, 3))
    nb_len = rng.randint(1, 12)
    nbuf = m.new(rnd(rng, 16))
    h = rnd(rng, 0x168)
    struct.pack_into('<Q', h, 0, 0)
    struct.pack_into('<Qi', h, 0x38, nbuf, nb_len)
    struct.pack_into('<Q', h, 0x150, rng.choice([node, node, node, 0]))
    struct.pack_into('<i', h, 0x164, rng.choice([0, 0, 1, 2, 5]))
    hh = m.new(h)
    d = m.new(struct.pack('<7QQ', 0, 0, 0, 0, 0, 0, 0, rng.choice([hh, hh, hh, 0])))
    o090 = m.new(struct.pack('<13QQ', *([0] * 13), rng.choice([0, 0, 1]))) if rng.random() < 0.5 else 0
    cap = rng.choice([4, 8])
    ring = m.new(bytes(8 * cap))
    filt = m.new(struct.pack('<Q', vtable(m, {0x20: S_FILTER})))
    q = bytearray(0x78)
    struct.pack_into('<Q', q, 0x18, filt)
    head = rng.getrandbits(32)
    struct.pack_into('<iIQII', q, 0x60, cap, 0, ring, head, (head - rng.choice([0, 1, cap - 1, cap, cap + 3])) & 0xffffffff)
    qa = m.new(q)
    objs = [m.new(a), m.new(o878), m.new(o740), rng.getrandbits(40), d, o090, qa]
    for gaddr, v in zip(GLOBALS, objs): uc.mem_write(gaddr, struct.pack('<Q', v))
    # the stack residue
    resid = bytes(rnd(rng, 0x80))
    uc.mem_write(SP - 0x120 + 8, resid)
    st['log'] = []
    uc.reg_write(UC_ARM64_REG_X0, sim_a); uc.reg_write(UC_ARM64_REG_X1, frame); uc.reg_write(UC_ARM64_REG_X2, view)
    uc.reg_write(UC_ARM64_REG_SP, SP); uc.reg_write(UC_ARM64_REG_X30, STOP)
    uc.ctl_flush_tb()
    before = bytes(uc.mem_read(DATA, DSIZE))
    uc.emu_start(0x8048d9a0, STOP, count=2000000)
    assert uc.reg_read(UC_ARM64_REG_PC) == STOP
    return m, [sim_a, frame, view], objs, resid, list(st['log']), [(o, w) for o, w in enumerate(struct.unpack('<%dI' % (DSIZE // 4), uc.mem_read(DATA, DSIZE)))
            if w != struct.unpack_from('<I', before, 4 * o)[0]] if bytes(uc.mem_read(DATA, DSIZE)) != before else []

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 3000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    hooks(); cover()
    seen = set()
    uc.hook_add(UC_HOOK_BLOCK, lambda u, a, s, d: seen.update(range(a, a + s, 4)))
    out.write(struct.pack('<I', n))
    zero = bytes(DSIZE)
    dump = int(os.environ.get('WSSU_DUMP', '-1'))     # debugging: the data region after case k to <cases.bin>.mem
    for k in range(n):
        uc.mem_write(DATA, zero)
        m, params, objs, resid, lg, crc = case(rng)
        if k == dump: open(sys.argv[1] + '.mem', 'wb').write(bytes(uc.mem_read(DATA, DSIZE)))
        out.write(struct.pack('<I', len(m.chunks)))
        for a, b in m.chunks: out.write(struct.pack('<QI', a, len(b)) + b)
        out.write(struct.pack('<3Q', *params) + struct.pack('<7Q', *objs) + resid)
        out.write(struct.pack('<I', len(lg)))
        for e in lg: out.write(struct.pack('<QQ', e[0], len(e) - 1) + struct.pack('<%dQ' % (len(e) - 1), *e[1:]))
        out.write(struct.pack('<QI', st['sim'], len(st['copies']))); out.write(struct.pack('<%dQ' % len(st['copies']), *st['copies']))
        out.write(struct.pack('<I', st['align']))
        out.write(struct.pack('<I', len(crc)))
        for o, w in crc: out.write(struct.pack('<II', 4 * o, w))
        out.write(struct.pack('<I', len(st['casts'])))
        for e in st['casts']: out.write(struct.pack('<QQQ', *e))
    total = [a for lo, hi in ((0x8048d9a0, 0x8048e93c), (0x8048e940, 0x8048ea5c)) for a in range(lo, hi, 4)]
    print('coverage: %d / %d' % (sum(a in seen for a in total), len(total)), file=sys.stderr)
    print('unreached: ' + ' '.join('%x' % a for a in total if a not in seen)[:900], file=sys.stderr)
    print('blocks: ' + ', '.join('%s %d' % (COVER[a], hits[a]) for a in COVER), file=sys.stderr)

main()
