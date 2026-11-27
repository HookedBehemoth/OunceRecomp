# Runs the engine's tera_view_mask_camera_planes 0x8043e080, cull_occluder_rect_test 0x834bcd60,
# cull_occluder_box_test 0x834bcf00 (with cull_occluder_rect_points 0x800a7f00 from the image) and
# tera_view_mask_build 0x8043d720 (everything it calls from the image except libc_memset 0x83c62360 and
# os_lock_mutex / os_unlock_mutex 0x83c62460 / 0x83c62470, done here) under unicorn on random / edge inputs, and writes
# the cases with the engine's results for host.cpp. pacibsp / retab in those ranges are patched to nop / ret.
# Usage (repository root):
#   work/venv/bin/python -I hr/port/tests/terrain_view_mask/emu.py <cases.bin> [n_planes] [n_rect] [n_box] [n_build] [seed]
# Case: u32 kind, u32 chunk count, chunks (u64 address, u32 length, bytes) of the data region DATA (zero elsewhere),
# u64 params[16], u32 result, u32 out length, out bytes (the volume / the mask).
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
img = bytearray(open(IMG, 'rb').read())
for lo, hi in ((0x8043d720, 0x8043e600), (0x834bcd60, 0x834bd0d4), (0x800a7f00, 0x800a7ff8)):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w == 0xd503237f: struct.pack_into('<I', img, a - B, 0xd503201f)     # pacibsp -> nop
        if w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)     # retab -> ret
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
DATA, DSIZE = 0x10000000, 0x100000          # host.cpp maps the same addresses
STK, STOP = 0x20000000, 0x20100000
uc.mem_map(DATA, DSIZE)
uc.mem_map(STK, 0x100000)
uc.mem_map(STOP, 0x1000)
SP = STK + 0x80000
G_CASCADE = 0x84eb0cf8                      # [[[g_84eb0cf8]+0x68]+0x138] = the cascade system
MEMSET, LOCK, UNLOCK = 0x83c62360, 0x83c62460, 0x83c62470

SPECIAL = [0x7fc00000, 0xffc00000, 0x7f800001, 0x7fa00000, 0x7f800000, 0xff800000, 0, 0x80000000, 1, 0x80000001,
           0x007fffff, 0x00800000, 0x7f7fffff, 0xff7fffff, 0x3f800000, 0xbf800000]
def fbits(x): return struct.unpack('<I', struct.pack('<f', x))[0]
def rf(rng, scale=100.0, special=0.05):
    r = rng.random()
    if r < special: return rng.choice(SPECIAL)
    if r < special + 0.02: return rng.getrandbits(32)
    if r < special + 0.06: return fbits(rng.choice([-1, 1]) * 2.0 ** rng.uniform(-40, 40))
    if r < special + 0.10: return fbits(float(rng.randint(-4, 4)))
    return fbits(rng.uniform(-scale, scale))

class Mem:
    """The data region: a bump allocator; every chunk goes to unicorn and into the case."""
    def __init__(self):
        self.chunks, self.top = [], DATA
    def alloc(self, n, align=16):
        self.top = (self.top + align - 1) & ~(align - 1)
        a = self.top
        self.top += n
        assert self.top <= DATA + DSIZE
        return a
    def put(self, a, b):
        b = bytes(b)
        uc.mem_write(a, b)
        self.chunks.append((a, b))

def hooks():
    def on_memset(uc, a, sz, ud):
        x0, w1, x2 = (uc.reg_read(r) for r in (UC_ARM64_REG_X0, UC_ARM64_REG_W1, UC_ARM64_REG_X2))
        uc.mem_write(x0, bytes([w1 & 0xff]) * x2)
        uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
    def on_ret(uc, a, sz, ud):
        uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
    uc.hook_add(UC_HOOK_CODE, on_memset, begin=MEMSET, end=MEMSET)
    uc.hook_add(UC_HOOK_CODE, on_ret, begin=LOCK, end=LOCK)
    uc.hook_add(UC_HOOK_CODE, on_ret, begin=UNLOCK, end=UNLOCK)

# Coverage counters (printed to stderr): the paths of tera_view_mask_build and the occluder tests
COVER = {0x8043d874: 'camera planes', 0x8043da0c: 'cascade planes', 0x8043da5c: 'cascade per record', 0x8043db04:
         'deformable used', 0x8043dc4c: 'box test', 0x8043dbe0: 'plane test', 0x8043dc84: 'cascade record test',
         0x8043dd3c: 'occluder', 0x8043dde8: 'occluder inline', 0x8043e048: 'occluder box', 0x8043df48: 'inline pyramid cell',
         0x8043dfec: 'inline depth cell', 0x8043dd1c: 'marked', 0x834bcdf0: 'rect pyramid cell', 0x834bce98:
         'rect depth cell', 0x8043e15c: 'ortho far', 0x8043e52c: 'ortho no far', 0x8043e4a0: 'persp far',
         0x8043e5a4: 'persp no far'}
hits = dict.fromkeys(COVER, 0)
def cover():
    def on(uc, a, sz, ud): hits[a] += 1
    for a in COVER: uc.hook_add(UC_HOOK_CODE, on, begin=a, end=a)

def run(pc, regs, sregs=(), stack=b''):
    for r, v in regs: uc.reg_write(r, v)
    for r, v in sregs: uc.reg_write(r, v)
    uc.reg_write(UC_ARM64_REG_SP, SP)
    uc.mem_write(SP, stack.ljust(0x10, b'\0'))
    uc.reg_write(UC_ARM64_REG_X30, STOP)
    uc.ctl_flush_tb()
    uc.emu_start(pc, STOP, count=2000000)
    assert uc.reg_read(UC_ARM64_REG_PC) == STOP, hex(uc.reg_read(UC_ARM64_REG_PC))
    return uc.reg_read(UC_ARM64_REG_W0)

def camera(rng, m):
    c = bytearray(rng.getrandbits(8) for _ in range(0x270))
    sc = rng.choice([1.0, 10.0, 1000.0])
    for off in range(0xd8, 0x108, 4): struct.pack_into('<I', c, off, rf(rng, 2.0))
    for off in range(0x188, 0x1b8, 4): struct.pack_into('<I', c, off, rf(rng, sc))
    for off in (0x1c8, 0x1cc): struct.pack_into('<I', c, off, rf(rng, sc))
    for off in range(0x1f0, 0x250, 4): struct.pack_into('<I', c, off, rf(rng, 1.0))
    for k in range(3):
        lo, hi = rf(rng, 100 * sc), rf(rng, 100 * sc)
        a, b = struct.unpack('<2f', struct.pack('<2I', lo, hi))
        if a == a and b == b and a > b and rng.random() < 0.8: lo, hi = hi, lo
        struct.pack_into('<I', c, 0x250 + 4 * k, lo); struct.pack_into('<I', c, 0x25c + 4 * k, hi)
    a = m.alloc(0x270)
    m.put(a, c)
    return a

def far_value(rng):
    return rng.choice([fbits(-1.0), 0, 0x80000000, 0x7fc00000, 0xffc00000, rf(rng, 1000), fbits(rng.uniform(1, 5000)),
                       fbits(-rng.uniform(0, 10))])

def occluder(rng, m, with_view=True):
    """O (0x6e0 bytes) with its cell arrays; returns (O, depth cell count)"""
    o = bytearray(0x6e0)
    W, H = rng.randint(1, 40), rng.randint(1, 40)
    stride = W + 1 + rng.randint(0, 3)
    nd = stride * (H + 1)
    near0 = rng.uniform(0, 200)
    def depth(): return rf(rng, 1.0, 0.03) if rng.random() < 0.05 else fbits(near0 + rng.uniform(-150, 150))
    dc = bytearray(8 * nd)
    for i in range(nd):
        struct.pack_into('<I', dc, 8 * i, depth())
        dc[8 * i + 7] = rng.getrandbits(8) if rng.random() < 0.3 else 0
    npc = rng.randint(1, 300)
    pc = bytearray(12 * npc)
    for i in range(npc):
        struct.pack_into('<II', pc, 12 * i, depth(), depth())
        pc[12 * i + 8] = rng.getrandbits(8) if rng.random() < 0.2 else rng.choice([0, 4, 0xfc])
    nl = rng.randint(1, 6)
    lv = bytearray(6 * nl)
    for i in range(nl):
        struct.pack_into('<HHH', lv, 6 * i, rng.randint(0, W + 2), rng.randint(0, 0xffff), rng.randint(0, npc + 20))
    ad, ap, al = m.alloc(len(dc)), m.alloc(len(pc)), m.alloc(len(lv))
    m.put(ad, dc); m.put(ap, pc); m.put(al, lv)
    struct.pack_into('<I', o, 0, rng.getrandbits(32))
    struct.pack_into('<i', o, 0x5c0, stride)
    struct.pack_into('<I', o, 0x5c8, rf(rng, 1.0, 0.05) if rng.random() < 0.1 else fbits(rng.uniform(0.01, 5)))
    struct.pack_into('<HH', o, 0x5d0, W, H)
    for k in range(2):
        struct.pack_into('<I', o, 0x5d4 + 4 * k, rf(rng, 1, 0.03) if rng.random() < 0.05 else fbits((W, H)[k] * 0.5))
        struct.pack_into('<I', o, 0x5dc + 4 * k, rf(rng, 1, 0.03) if rng.random() < 0.05 else fbits((W, H)[k] * 0.5))
    struct.pack_into('<Q', o, 0x668, ad)
    struct.pack_into('<I', o, 0x6a0, rf(rng, 1.0, 0.05) if rng.random() < 0.1 else fbits(rng.uniform(-50, 100)))
    struct.pack_into('<I', o, 0x6b0, npc); struct.pack_into('<Q', o, 0x6b8, ap)
    struct.pack_into('<I', o, 0x6c0, rng.choice([nl, nl, rng.randint(0, nl)])); struct.pack_into('<Q', o, 0x6c8, al)
    o[0x6da] = rng.choice([0xff, 0xff, 0x80, 0, 1, 2, 3, 4, 5, rng.getrandbits(8) & 7])
    o[0x6de] = 0
    o[0x6df] = rng.choice([0, 1, 1, 2])
    for r in range(3):
        for k in range(3): struct.pack_into('<I', o, 0x328 + 16 * r + 4 * k, rf(rng, 1.0, 0.03))
        struct.pack_into('<I', o, 0x334 + 16 * r, rf(rng, 50.0, 0.03))
    a = m.alloc(0x6e0)
    m.put(a, o)
    return a, nd

def case_planes(rng, m):
    q = bytearray(rng.getrandbits(8) for _ in range(0xe8))
    aq = m.alloc(0xe8)
    m.put(aq, q)
    ac = camera(rng, m)
    far = far_value(rng)
    run(0x8043e080, [(UC_ARM64_REG_X0, aq), (UC_ARM64_REG_X1, ac)], [(UC_ARM64_REG_S0, far)])
    return [aq, ac, far], 0, bytes(uc.mem_read(aq, 0xe8))

def case_rect(rng, m):
    ao, nd = occluder(rng, m)
    o = uc.mem_read(ao, 0x6e0)
    W, H = struct.unpack_from('<HH', o, 0x5d0)
    r = [rng.randint(0, W), rng.randint(0, H), rng.randint(0, W), rng.randint(0, H)]
    if rng.random() < 0.6:
        if r[0] > r[2]: r[0], r[2] = r[2], r[0]
        if r[1] > r[3]: r[1], r[3] = r[3], r[1]
    ar = m.alloc(16)
    m.put(ar, struct.pack('<4i', *r))
    near = rf(rng, 1.0, 0.05) if rng.random() < 0.1 else fbits(rng.uniform(-50, 300))
    res = run(0x834bcd60, [(UC_ARM64_REG_X0, ao), (UC_ARM64_REG_X1, ar)], [(UC_ARM64_REG_S0, near)])
    return [ao, ar, near, nd], res, b''

def case_box(rng, m):
    ao, nd = occluder(rng, m)
    c = [rf(rng, 30.0) for _ in range(2)] + [fbits(-rng.uniform(0.1, 300)) if rng.random() < 0.9 else rf(rng, 300)]
    e = [rf(rng, 1.0, 0.03) if rng.random() < 0.1 else fbits(rng.uniform(0, 20)) for _ in range(3)]
    ac, ae = m.alloc(12), m.alloc(12)
    m.put(ac, struct.pack('<3I', *c)); m.put(ae, struct.pack('<3I', *e))
    near = rf(rng, 1.0, 0.05) if rng.random() < 0.1 else fbits(rng.uniform(-50, 300))
    res = run(0x834bcf00, [(UC_ARM64_REG_X0, ao), (UC_ARM64_REG_X1, ac), (UC_ARM64_REG_X2, ae)],
              [(UC_ARM64_REG_S0, near)])
    return [ao, ac, ae, near, nd], res, b''

def cascade_system(rng, m):
    x = bytearray(0x1a00)
    x[0x4e0] = 1 if rng.random() < 0.9 else rng.choice([0, 2])
    x[0xa40] = 1 if rng.random() < 0.9 else rng.choice([0, 3])
    x[0x19f8] = rng.choice([0, 2]) if rng.random() < 0.9 else rng.choice([1, 3])
    ax = m.alloc(len(x)); m.put(ax, x)
    vc = rng.randint(1, 3)
    av = m.alloc(0x15d0 * vc)
    for v in range(vc):
        cc = rng.randint(1, 4)
        acs = m.alloc(0x628 * cc)
        for c in range(cc):
            cs = bytearray(0x628)
            n = rng.choice([0, 1, 4, 5, 6, 12, 13, 16, 24, 30, -1, rng.randint(0, 40)])
            struct.pack_into('<i', cs, 0x490, n)
            for k in range(24):
                pl = [rf(rng, 1.0, 0.03) for _ in range(3)] + [rf(rng, 200.0, 0.03)]
                struct.pack_into('<4I', cs, 0x494 + 16 * k, *pl)
            m.put(acs + 0x628 * c, cs)
        hdr = bytearray(0x398)
        struct.pack_into('<IIQ', hdr, 0x388, rng.choice([cc, cc, rng.randint(0, cc)]), 0, acs)
        m.put(av + 0x15d0 * v, hdr)
    g = bytearray(0xe48)
    struct.pack_into('<Q', g, 0xae8, ax)
    struct.pack_into('<IIQ', g, 0xd58, rng.choice([vc, vc, rng.randint(0, vc)]), 0, av)
    struct.pack_into('<I', g, 0xe40, rng.getrandbits(32) if rng.random() < 0.5 else 0xffffffff)
    ag = m.alloc(len(g)); m.put(ag, g)
    a1, a2 = m.alloc(0x70), m.alloc(0x140)
    m.put(a1, b'\0' * 0x68 + struct.pack('<Q', a2))
    m.put(a2, b'\0' * 0x138 + struct.pack('<Q', ag))
    uc.mem_write(G_CASCADE, struct.pack('<Q', a1))
    return ag

def case_build(rng, m):
    mask = bytearray(rng.getrandbits(8) for _ in range(0x200))
    am = m.alloc(0x200); m.put(am, mask)
    # the deformable list (S + 0x2d58)
    al = m.alloc(0x20)
    nobj = rng.choice([0, 0, 1, 2, 5, rng.randint(0, 18)])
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
    m.put(al, struct.pack('<QQIi', ring[-1], ring[1 % len(ring)], cnt, off))
    # the records
    n = rng.choice([0, 1, 2, rng.randint(0, 64)])
    rec_ptrs, used = [], [0]
    recs = []
    for i in range(n):
        r = bytearray(0x40)
        idx = rng.randint(0, 0x7ff) if rng.random() < 0.95 else rng.randint(0x800, 0xffff)
        recs.append((idx, r))
    for i in range(n - 1, -1, -1):            # the walk goes from the last record down: parents are seen first
        idx, r = recs[i]
        par = rng.choice(used) if rng.random() < 0.8 else rng.randint(0, 0x7ff)
        struct.pack_into('<HH', r, 0, idx, par)
        if idx <= 0x7ff: used.append(idx)
        sc = rng.choice([1.0, 30.0, 300.0])
        struct.pack_into('<5I', r, 8, rf(rng, sc), rf(rng, sc), rf(rng, sc, 0.03) if rng.random() < 0.1 else
                         fbits(rng.choice([1, 2, 4, 8, 16, 64]) * rng.uniform(0.5, 2)), rf(rng, 30), rf(rng, 30))
    for idx, r in recs:
        a = m.alloc(0x40); m.put(a, r); rec_ptrs.append(a)
    ap = m.alloc(8 * max(n, 1)); m.put(ap, b''.join(struct.pack('<Q', p) for p in rec_ptrs) or b'\0' * 8)
    ax6 = m.alloc(16); m.put(ax6, struct.pack('<iIQ', n, 0, ap))
    ac = camera(rng, m)
    ao, nd = occluder(rng, m) if rng.random() < 0.5 else (0, 0)
    ag = cascade_system(rng, m)
    tera_view = rng.choice([0, 1, 2, rng.randint(0, 40), 0xffffffff])
    cam = rng.choice([5, 6, 7, 8]) if rng.random() < 0.5 else rng.choice([0, 1, 4, 9, rng.randint(0, 12), 0x105,
                                                                           0xffffffff])
    far = far_value(rng)
    w7 = rng.choice([0, 1, 31, 32, 100, 2048, rng.randint(0, 2048)])
    st0 = rng.choice([1, 1, 1, 0, 0x101, 0xfe, rng.getrandbits(64)])
    st1 = rng.choice([0, 0, 1, 0xff, 0x100, rng.getrandbits(64)])
    stack = struct.pack('<QQ', st0, st1)
    run(0x8043d720, [(UC_ARM64_REG_X0, am), (UC_ARM64_REG_X1, al - 0x2d58), (UC_ARM64_REG_X2, tera_view),
                     (UC_ARM64_REG_X3, cam), (UC_ARM64_REG_X4, ac), (UC_ARM64_REG_X5, ao), (UC_ARM64_REG_X6, ax6),
                     (UC_ARM64_REG_X7, w7)], [(UC_ARM64_REG_S0, far)], stack)
    return [am, al, tera_view, cam, ac, ao, ax6, w7, far, st0, st1, ag, nd], 0, bytes(uc.mem_read(am, 0x200))

def main():
    out = open(sys.argv[1], 'wb')
    ns = [int(sys.argv[i]) if len(sys.argv) > i else d for i, d in ((2, 20000), (3, 20000), (4, 20000), (5, 20000))]
    rng = random.Random(int(sys.argv[6]) if len(sys.argv) > 6 else 1)
    hooks()
    cover()
    zero = bytes(DSIZE)
    out.write(struct.pack('<4I', *ns))
    for kind, (n, fn) in enumerate(zip(ns, (case_planes, case_rect, case_box, case_build))):
        for i in range(n):
            uc.mem_write(DATA, zero)
            m = Mem()
            params, res, outb = fn(rng, m)
            out.write(struct.pack('<II', kind, len(m.chunks)))
            for a, b in m.chunks: out.write(struct.pack('<QI', a, len(b))); out.write(b)
            out.write(struct.pack('<16Q', *(params + [0] * (16 - len(params)))))
            out.write(struct.pack('<II', res, len(outb))); out.write(outb)
    out.close()
    for a, name in COVER.items(): print('%-22s %8d' % (name, hits[a]), file=sys.stderr)

main()
