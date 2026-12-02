# Runs the engine's record mask cache, draw_deformable_model 0x80435bc0's block 0x80435fe0..0x80436140 with its
# branches 0x80436ca4..0x80436d18, 0x80436d7c..0x80436dd8, 0x80436e10, 0x80436ffc..0x8043701c and 0x80437e38 (entered
# at 0x80435fe0 after the pass gates, or 0x80435ff4 for pass 8 whose gate passed; stopped at 0x80436140 with the entry
# at [sp+0xd0]), under unicorn on random inputs, and writes the cases with the engine's results for host_libs.cpp
# (the port's host.cpp retired with the port). The registers are the function's at that point: x8 the draw context,
# x2 the cell holding it, w1 the drawer view, x15 the drawable (its cache +0x90 / +0x98), x25 its drawer S, w23 = w28 the pass byte, x19 = the
# worker count's chain head g_84eb0cf8, x30 = [g_84ca7c50] (the alternate far distance's holder); [sp+0x100] the
# context cell and [sp+0x108] the Ground stage. tera_view_mask_build 0x8043d720 runs from the image (libc_memset and
# the deformable list's mutex calls done here; its entry logged for host_libs.cpp's classifier) on tame inputs
# (finite, normal floats). The stubs, logged in order: os_get_tls_value (4, slot) and nn::os::GetCurrentCoreNumber (5).
# Usage (repository root):
#   work/venv/bin/python -I hr/port/tests/mask_cache/emu.py <cases.bin> [n] [seed]
# Case: as precull/emu.py's (u32 kind 0, the chunks, u64 params[16], the calls, the chunks after); params: the
# drawable, w1, the context, S, the stage, the pass, the cascade system, the TLS value, the core number, the alternate
# far distance's holder P ([P+0x1e0]), the TLS slot, the engine's entry ([sp+0xd0]), the worker count.
import random, re, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
img = bytearray(open(IMG, 'rb').read())
DATA, DSIZE = 0x10000000, 0x100000          # the hosts map the same addresses
STK = 0x20000000
SP = STK + 0x80000
G_CASCADE = 0x84eb0cf8                      # [[[g_84eb0cf8]+0x68]+0x138] = the cascade system; +0x240 the workers
ALT_FAR = 0x84e97e68                        # [g_84ca7c50]: the cell holding P (f[P+0x1e0])
TLS_SLOT = 0x84e9f7ac                       # [g_84ca78d0]: the TLS slot word
MEMSET, LOCK, UNLOCK, BUILD = 0x83c62360, 0x83c62460, 0x83c62470, 0x8043d720
TLS, CORE = 0x83c61cf0, 0x83c61f60
ENTRY, ENTRY_PASS8, END = 0x80435fe0, 0x80435ff4, 0x80436140
COVER = ((0x80435fe0, 0x80436140), (0x80436ca4, 0x80436d1c), (0x80436d7c, 0x80436ddc), (0x80436e10, 0x80436e18),
         (0x80436ffc, 0x80437020), (0x80437e38, 0x80437e40))
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)

SPECIAL_TAME = [0, 0x80000000, 0x3f800000, 0xbf800000]
def fbits(x): return struct.unpack('<I', struct.pack('<f', x))[0]
def rf(rng, scale=100.0):
    """A float for the build's inputs: finite and normal (the build's NaN / inf paths are terrain_view_mask's)"""
    r = rng.random()
    if r < 0.02: return rng.choice(SPECIAL_TAME)
    if r < 0.05: return fbits(float(rng.randint(-4, 4)))
    return fbits(rng.uniform(-scale, scale))

class Mem:
    """The data region: a bump allocator; every chunk goes to unicorn and into the case"""
    def __init__(self):
        self.chunks, self.top = [], DATA
    def alloc(self, n, align=16):
        self.top = (self.top + align - 1) & ~(align - 1)
        a = self.top
        self.top += n
        assert self.top <= DATA + DSIZE
        return a
    def put(self, a, b):
        """(the bytes go to the case as runs apart by 64 zero bytes or more: the region is zero elsewhere)"""
        b = bytes(b)
        uc.mem_write(a, b)
        start = 0
        for gap in list(re.finditer(rb'\0{64,}', b)) + [None]:
            end = gap.start() if gap else len(b)
            seg = b[start:end]
            lead = len(seg) - len(seg.lstrip(b'\0'))
            seg = seg.strip(b'\0')
            if seg: self.chunks.append((a + start + lead, seg))
            if gap: start = gap.end()
    def new(self, b, align=16):
        a = self.alloc(len(b), align)
        self.put(a, b)
        return a

def camera(rng, m):
    """A camera record's tera_view_mask_build part (0x270 bytes, the record's +0x60); 40% an orthographic box of
    half size L around the origin (planes -x, +x, -y, +y, -z, +z through its corners) that holds most records, so the
    occluder decides"""
    c = bytearray(rng.getrandbits(8) for _ in range(0x270))
    if rng.random() < 0.4:
        L = rng.uniform(50, 500)
        for off in range(0xd8, 0x108, 4): struct.pack_into('<f', c, off, 0.0)
        for k in range(3): struct.pack_into('<f', c, 0xd8 + 20 * k, 1.0)
        for off in range(0x188, 0x1b8, 4): struct.pack_into('<f', c, off, 0.0)
        for k in range(3): struct.pack_into('<f', c, 0x188 + 16 * k, L)
        normals = ((-1, 0, 0), (1, 0, 0), (0, -1, 0), (0, 1, 0), (0, 0, -1), (0, 0, 1))
        for k, n in enumerate(normals): struct.pack_into('<4f', c, 0x1f0 + 16 * k, *n, 0.0)
        struct.pack_into('<6f', c, 0x250, -L, -L, -L, L, L, L)
        c[0x268] = 0
        return c
    sc = rng.choice([1.0, 10.0, 1000.0])
    for off in range(0xd8, 0x108, 4): struct.pack_into('<I', c, off, rf(rng, 2.0))
    for off in range(0x188, 0x1b8, 4): struct.pack_into('<I', c, off, rf(rng, sc))
    for off in (0x1c8, 0x1cc): struct.pack_into('<I', c, off, fbits(rng.uniform(0.1, sc)))
    for off in range(0x1f0, 0x250, 4): struct.pack_into('<I', c, off, rf(rng, 1.0))
    for k in range(3):
        lo, hi = sorted((rng.uniform(-100 * sc, 100 * sc), rng.uniform(-100 * sc, 100 * sc)))
        if rng.random() < 0.1: lo, hi = hi, lo
        struct.pack_into('<f', c, 0x250 + 4 * k, lo); struct.pack_into('<f', c, 0x25c + 4 * k, hi)
    c[0x268] = rng.choice([0, 1, rng.getrandbits(8)])
    return c

def occluder(rng, m):
    """O (0x6e0 bytes, gsys::GridOccluder) with its cell arrays"""
    o = bytearray(0x6e0)
    W, H = rng.randint(1, 24), rng.randint(1, 24)
    stride = W + 1 + rng.randint(0, 3)
    nd = stride * (H + 1)
    near0 = rng.uniform(0, 200)
    def depth(): return fbits(near0 + rng.uniform(-150, 150))
    dc = bytearray(8 * nd)
    for i in range(nd):
        struct.pack_into('<I', dc, 8 * i, depth())
        dc[8 * i + 7] = rng.getrandbits(8) if rng.random() < 0.3 else 0
    npc = rng.randint(1, 100)
    pc = bytearray(12 * npc)
    for i in range(npc):
        struct.pack_into('<II', pc, 12 * i, depth(), depth())
        pc[12 * i + 8] = rng.getrandbits(8) if rng.random() < 0.2 else rng.choice([0, 4, 0xfc])
    nl = rng.randint(1, 6)
    lv = bytearray(6 * 6)
    for i in range(nl):
        struct.pack_into('<HHH', lv, 6 * i, rng.randint(0, W + 2), rng.randint(0, 0xffff), rng.randint(0, npc + 20))
    ad, ap, al = m.new(dc), m.new(pc), m.new(lv)
    struct.pack_into('<I', o, 0, rng.getrandbits(32))
    struct.pack_into('<i', o, 0x5c0, stride)
    struct.pack_into('<f', o, 0x5c8, rng.uniform(0.01, 5))
    struct.pack_into('<HH', o, 0x5d0, W, H)
    for k in range(2):
        struct.pack_into('<f', o, 0x5d4 + 4 * k, (W, H)[k] * 0.5)
        struct.pack_into('<f', o, 0x5dc + 4 * k, (W, H)[k] * 0.5)
    struct.pack_into('<Q', o, 0x668, ad)
    struct.pack_into('<f', o, 0x6a0, rng.uniform(-50, 100))
    struct.pack_into('<I', o, 0x6b0, npc); struct.pack_into('<Q', o, 0x6b8, ap)
    struct.pack_into('<I', o, 0x6c0, rng.choice([nl, nl, rng.randint(0, nl)])); struct.pack_into('<Q', o, 0x6c8, al)
    o[0x6da] = rng.choice([0xff, 0xff, 0x80, 0, 1, 2, 3, 4, 5, rng.getrandbits(8) & 7])
    o[0x6de] = 0
    o[0x6df] = rng.choice([0, 1, 1, 2])
    for r in range(3):
        for k in range(3): struct.pack_into('<I', o, 0x328 + 16 * r + 4 * k, rf(rng, 1.0))
        struct.pack_into('<I', o, 0x334 + 16 * r, rf(rng, 50.0))
    return m.new(o)

def cascade_system(rng, m, workers=0):
    """The cascade system X and the chain [[[g_84eb0cf8]+0x68]+0x138] to it ([[g_84eb0cf8]+0x68]+0x240: the worker
    count); returns X"""
    x = bytearray(0x1a00)
    x[0x4e0] = 1 if rng.random() < 0.9 else rng.choice([0, 2])
    x[0xa40] = 1 if rng.random() < 0.9 else rng.choice([0, 3])
    x[0x19f8] = rng.choice([0, 2]) if rng.random() < 0.9 else rng.choice([1, 3])
    ax = m.new(x)
    vc = rng.randint(1, 3)
    av = m.alloc(0x15d0 * vc)
    for v in range(vc):
        cc = rng.randint(1, 4)
        acs = m.alloc(0x628 * cc)
        for c in range(cc):
            cs = bytearray(0x628)
            n = rng.choice([0, 1, 4, 5, 6, 12, 16, 24, rng.randint(0, 24)])
            struct.pack_into('<i', cs, 0x490, n)
            for k in range(24):
                pl = [rf(rng, 1.0) for _ in range(3)] + [rf(rng, 200.0)]
                struct.pack_into('<4I', cs, 0x494 + 16 * k, *pl)
            m.put(acs + 0x628 * c, cs)
        hdr = bytearray(0x398)
        struct.pack_into('<IIQ', hdr, 0x388, rng.choice([cc, cc, rng.randint(0, cc)]), 0, acs)
        m.put(av + 0x15d0 * v, hdr)
    g = bytearray(0xe48)
    struct.pack_into('<Q', g, 0xae8, ax)
    struct.pack_into('<IIQ', g, 0xd58, rng.choice([vc, vc, rng.randint(0, vc)]), 0, av)
    struct.pack_into('<I', g, 0xe40, rng.getrandbits(32) if rng.random() < 0.5 else 0xffffffff)
    ag = m.new(g)
    a2 = bytearray(0x248)
    struct.pack_into('<Q', a2, 0x138, ag)
    a2[0x240] = workers
    aa2 = m.new(a2)
    a1 = m.new(b'\0' * 0x68 + struct.pack('<Q', aa2))
    uc.mem_write(G_CASCADE, struct.pack('<Q', a1))
    return ag

def deformables(rng, m, s, al):
    """The deformable list at al (S + 0x2d58, inside the drawer's bytes s at offset 0x2d58) and its objects"""
    nobj = rng.choice([0, 0, 1, 2, rng.randint(0, 6)])
    off = rng.choice([0x10, 0x100, 0x200])
    objs, qualifying = [], 0
    for i in range(nobj):
        o = bytearray(0x298)
        o[0x28] = rng.choice([0, 0, 0, 1, 0xff])
        for k in range(4): struct.pack_into('<I', o, 0x50 + 4 * k, rf(rng))
        struct.pack_into('<II', o, 0x68, rf(rng, 30.0), rf(rng, 30.0))
        fl = rng.getrandbits(32)
        if rng.random() < 0.6: fl |= 0xa
        if (fl & 0xa) == 0xa and qualifying >= 15: fl &= ~2
        if (fl & 0xa) == 0xa: qualifying += 1
        struct.pack_into('<I', o, 0x294, fl)
        objs.append((m.alloc(0x298), o))
    nodes = [a + off for a, _ in objs]
    ring = [al] + nodes
    for i, (a, o) in enumerate(objs):
        struct.pack_into('<QQ', o, off, ring[i], ring[(i + 2) % len(ring)])
        m.put(a, o)
    cnt = rng.choice([len(objs), len(objs), 1, 0]) if objs else rng.choice([0, 0, 1])
    struct.pack_into('<QQIi', s, 0x2d58, ring[-1], ring[1 % len(ring)], cnt, off)

def records(rng, m):
    """A stage's record list (count, the pointer array): records of 0x40 bytes, parents before children from the end"""
    n = rng.choice([0, 1, 2, rng.randint(0, 24)])
    used, recs = [0], []
    for i in range(n):
        recs.append((rng.randint(0, 0x7ff) if rng.random() < 0.97 else rng.randint(0x800, 0xffff), bytearray(0x40)))
    for i in range(n - 1, -1, -1):
        idx, r = recs[i]
        par = rng.choice(used) if rng.random() < 0.8 else rng.randint(0, 0x7ff)
        struct.pack_into('<HH', r, 0, idx, par)
        if idx <= 0x7ff: used.append(idx)
        sc = rng.choice([1.0, 30.0, 300.0])
        struct.pack_into('<5I', r, 8, rf(rng, sc), rf(rng, sc), fbits(rng.choice([1, 2, 4, 8, 16, 64]) * rng.uniform(0.5, 2)),
                         rf(rng, 30), rf(rng, 30))
    ptrs = [m.new(r) for _, r in recs]
    ap = m.new(b''.join(struct.pack('<Q', p) for p in ptrs) or b'\0' * 8)
    return n, ap

def pac_patch(ranges):
    for lo, hi in ranges:
        for a in range(lo, hi, 4):
            w = struct.unpack_from('<I', img, a - B)[0]
            if w == 0xd503237f: struct.pack_into('<I', img, a - B, 0xd503201f)     # pacibsp -> nop
            if w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)     # retab -> ret

def ret(uc):
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))

def build_hooks(calls):
    """libc_memset and the deformable list's mutex done here; tera_view_mask_build's entry logged (it runs from the
    image): (3, x0..x7, s0, [sp], [sp+8])"""
    def on_memset(uc, a, sz, ud):
        x0, w1, x2 = (uc.reg_read(r) for r in (UC_ARM64_REG_X0, UC_ARM64_REG_W1, UC_ARM64_REG_X2))
        uc.mem_write(x0, bytes([w1 & 0xff]) * x2)
        ret(uc)
    def on_ret(uc, a, sz, ud): ret(uc)
    def on_build(uc, a, sz, ud):
        sp = uc.reg_read(UC_ARM64_REG_SP)
        calls.append([3] + [uc.reg_read(UC_ARM64_REG_X0 + k) for k in range(8)] + [uc.reg_read(UC_ARM64_REG_S0)]
                     + list(struct.unpack('<QQ', uc.mem_read(sp, 16))))
    uc.hook_add(UC_HOOK_CODE, on_memset, begin=MEMSET, end=MEMSET)
    uc.hook_add(UC_HOOK_CODE, on_ret, begin=LOCK, end=LOCK)
    uc.hook_add(UC_HOOK_CODE, on_ret, begin=UNLOCK, end=UNLOCK)
    uc.hook_add(UC_HOOK_CODE, on_build, begin=BUILD, end=BUILD)

def coverage(ranges):
    seen = set()
    def on(uc, a, sz, ud): seen.add(a)
    for lo, hi in ranges: uc.hook_add(UC_HOOK_CODE, on, begin=lo, end=hi - 4)
    return seen

def write_case(out, kind, m, params, calls):
    out.write(struct.pack('<II', kind, len(m.chunks)))
    for a, b in m.chunks: out.write(struct.pack('<QI', a, len(b))); out.write(b)
    out.write(struct.pack('<16Q', *(params + [0] * (16 - len(params)))))
    out.write(struct.pack('<I', len(calls)))
    for c in calls: out.write(struct.pack('<12Q', *(c + [0] * (12 - len(c)))))
    for a, b in m.chunks:
        after = bytes(uc.mem_read(a, len(b)))
        if after == b: out.write(b'\0')
        else: out.write(b'\1'); out.write(after)


pac_patch(((0x8043d720, 0x8043e600), (0x834bcd60, 0x834bd0d4), (0x800a7f00, 0x800a7ff8)))
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
uc.mem_map(DATA, DSIZE)
uc.mem_map(STK, 0x100000)

calls = []
stub = {'tls': 0, 'core': 0}

def stub_hooks():
    def on_tls(uc, a, sz, ud):
        calls.append([4, uc.reg_read(UC_ARM64_REG_X0) & 0xffffffff])
        uc.reg_write(UC_ARM64_REG_X0, stub['tls'])
        ret(uc)
    def on_core(uc, a, sz, ud):
        calls.append([5])
        uc.reg_write(UC_ARM64_REG_X0, stub['core'])
        ret(uc)
    uc.hook_add(UC_HOOK_CODE, on_tls, begin=TLS, end=TLS)
    uc.hook_add(UC_HOOK_CODE, on_core, begin=CORE, end=CORE)

def ground_stage(rng, m):
    """The Ground stage: its records +0xa0 / +0xa8"""
    s = bytearray(0xb0)
    n, ap = records(rng, m)
    struct.pack_into('<iIQ', s, 0xa0, n, 0, ap)
    return m.new(s)

def drawer(rng, m):
    """S (0x2d78 bytes): its view entries +0x1e28 / +0x1e30 (+0xd0: the occluder), the deformable list +0x2d58"""
    s = bytearray(0x2d78)
    a = m.alloc(len(s))
    nv = rng.choice([1, 1, 2, 3, 0])
    ae = m.alloc(0xf8 * max(nv, 1))
    for v in range(max(nv, 1)):
        e = bytearray(rng.getrandbits(8) for _ in range(0xf8))
        struct.pack_into('<Q', e, 0xd0, occluder(rng, m) if rng.random() < 0.6 else 0)
        m.put(ae + 0xf8 * v, e)
    struct.pack_into('<iIQ', s, 0x1e28, nv, 0, ae)
    deformables(rng, m, s, a + 0x2d58)
    m.put(a, s)
    return a

def case(rng, m):
    workers = rng.choice([0, 1, 1, 2, 3, 4, rng.randint(0, 8)])
    ag = cascade_system(rng, m, workers)
    S = drawer(rng, m)
    stage = ground_stage(rng, m)
    w1 = rng.choice([0, 0, 1, 2, rng.randint(0, 5), rng.getrandbits(16), rng.getrandbits(32)])
    tera_view = rng.choice([0, 1, 2, rng.getrandbits(8)])
    cam = rng.choice([0, 0, 1, 2, 5, 6, 7, rng.randint(0, 9)])
    pass_ = rng.choice([0, 3, 7, 8, 1, 2, 5, 0, 3, 7, rng.getrandbits(8)])
    # the camera table: count slots (an index past it reads slot 0's stamp; the build reads the camera's own slot)
    count = rng.choice([cam + 1, cam + 1, rng.randint(0, 9)])
    nslots = max(count, cam + 1, 1)
    stamps = [rng.getrandbits(32) if rng.random() < 0.6 else rng.randint(0, 3) for _ in range(nslots)]
    slots = m.alloc(0x480 * nslots)
    for i in range(nslots):
        sl = bytearray(0x480)
        sl[0x60:0x60 + 0x270] = camera(rng, m)
        struct.pack_into('<I', sl, 0x46c, stamps[i])
        m.put(slots + 0x480 * i, sl)
    table = m.new(struct.pack('<QQIIQ', rng.getrandbits(64), rng.getrandbits(64), count, 0, slots))
    ctx = bytearray(rng.getrandbits(8) for _ in range(0x70))
    ctx[3] = rng.getrandbits(8) if rng.random() < 0.3 else ctx[3] & ~0x10
    struct.pack_into('<Q', ctx, 0x18, table)
    ctx[0x38], ctx[0x39], ctx[0x63] = tera_view, pass_, cam
    actx = m.new(ctx)
    cell = m.new(struct.pack('<Q', actx))
    # the cache: hits by key and stamp now and then (the key: drawer view << 16 | tera view << 8 | camera)
    key = ((w1 << 16) | (tera_view << 8) | cam) & 0xffffffff
    stamp = stamps[cam if cam < count else 0]
    n = rng.choice([0, 1, 2, 4, 8, rng.randint(0, 40)])
    ents = bytearray()
    for i in range(max(n, 1)):
        e = bytearray(rng.getrandbits(8) for _ in range(0x208))
        r = rng.random()
        if r < 0.15: struct.pack_into('<II', e, 0x200, stamp, key)
        elif r < 0.25: struct.pack_into('<II', e, 0x200, stamp ^ 1, key)
        elif r < 0.35: struct.pack_into('<II', e, 0x200, stamp, key ^ rng.choice([1, 0x100, 0x10000]))
        ents += e
    d = bytearray(0xa0)
    struct.pack_into('<Q', d, 0x18, S)
    struct.pack_into('<iIQ', d, 0x90, n, 0, m.new(ents))
    drawable = m.new(d)
    P = m.new(b'\0' * 0x1e0 + struct.pack('<f', rng.choice([-1.0, 0.0, rng.uniform(1, 5000), rng.uniform(0.1, 10)])))
    uc.mem_write(ALT_FAR, struct.pack('<Q', P))
    tls_slot = rng.getrandbits(32) if rng.random() < 0.3 else rng.randint(0, 8)
    uc.mem_write(TLS_SLOT, struct.pack('<I', tls_slot))
    stub['tls'] = rng.choice([0, 0, 1, 2, 3, 4, rng.randint(0, 40), rng.getrandbits(64)])
    stub['core'] = rng.choice([0, 1, 2, 3, rng.getrandbits(32)])
    del calls[:]
    uc.reg_write(UC_ARM64_REG_SP, SP)
    uc.mem_write(SP, bytes(0x120))
    uc.mem_write(SP + 0x100, struct.pack('<QQ', cell, stage))
    regs = {UC_ARM64_REG_X8: actx, UC_ARM64_REG_X2: cell, UC_ARM64_REG_X1: w1, UC_ARM64_REG_X15: drawable,
            UC_ARM64_REG_X25: S, UC_ARM64_REG_X23: pass_, UC_ARM64_REG_X28: pass_, UC_ARM64_REG_X19: G_CASCADE,
            UC_ARM64_REG_X30: ALT_FAR}
    for r in (UC_ARM64_REG_X0, UC_ARM64_REG_X3, UC_ARM64_REG_X4, UC_ARM64_REG_X5, UC_ARM64_REG_X16, UC_ARM64_REG_X17,
              UC_ARM64_REG_X18):
        uc.reg_write(r, rng.getrandbits(64))
    for r, v in regs.items(): uc.reg_write(r, v)
    uc.ctl_flush_tb()
    uc.emu_start(ENTRY_PASS8 if pass_ == 8 else ENTRY, END, count=5000000)
    assert uc.reg_read(UC_ARM64_REG_PC) == END, hex(uc.reg_read(UC_ARM64_REG_PC))
    entry = struct.unpack('<Q', uc.mem_read(SP + 0xd0, 8))[0]
    return [drawable, w1, actx, S, stage, pass_, ag, stub['tls'], stub['core'], P, tls_slot, entry, workers]

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 4000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    build_hooks(calls)
    stub_hooks()
    seen = coverage(COVER)
    zero = bytes(DSIZE)
    out.write(struct.pack('<I', n))
    counts = [0] * 6
    for i in range(n):
        uc.mem_write(DATA, zero)
        m = Mem()
        params = case(rng, m)
        for c in calls: counts[c[0]] += 1
        write_case(out, 0, m, params, calls)
    out.close()
    total = sum((hi - lo) // 4 for lo, hi in COVER)
    print('calls: build %d, tls %d, core %d' % (counts[3], counts[4], counts[5]), file=sys.stderr)
    print('coverage: %d / %d' % (len(seen), total), file=sys.stderr)
    print('unreached: %s' % ' '.join('%x' % a for lo, hi in COVER for a in range(lo, hi, 4) if a not in seen), file=sys.stderr)

main()
