# Runs the engine's water-pass effect entries under unicorn on random / edge inputs and writes the cases with the
# engine's call logs for host.cpp:
#   0 vfx_draw_view_kind_method 0x8027b740        3 vfx_draw_methods_11_12 0x80279730 (f_80279730)
#   1 pass_water 0x80279400                       4 vfx_colour_writes_set 0x83539270 (f_83539270)
#   2 vfx_draw_methods_14_15 0x802795c0 (f_802795c0)
# The image's code runs with pacibsp / retab / autibsp patched to nop / ret / nop; vfx_system_last_group 0x8007f690
# and the per-core setters 0x8027c310 / 0x8027c320 run from the image too. Logging stubs (each returns the next value
# of the case's return script): vfx_group_has_emitters 0x8027be40 (bit 0 the result), draw_method_dispatch 0x8027c9e0
# (its arguments and the camera block, +0xac masked), vfx_draw_scene_method 0x8027c330, f_80105fa0 (the colour write
# mask), the drawer's pre-draw function, os_get_tls_value / GetCurrentCoreNumber. The dispatch, scene_method,
# colour-mask and pre-draw stubs swap [view+0x18] between the case's two camera records when bit 0 of their return
# value is set, so every re-read of the camera record is observable. host.cpp's stubs do the same.
# Usage (repository root):
#   work/venv/bin/python -I hr/port/tests/vfx_pass_water/emu.py <cases.bin> [n per kind] [seed]
# Case: u32 kind, u32 chunk count, chunks (u64 address, u32 length, bytes) of the data region DATA (zero elsewhere),
# u64 params[12], u32 return count, u64 returns, u32 log length, log, u32 out length, out (the data region
# DATA..top after the call). Log entry: u32 id, u32 value count, u64 values, u32 block length, block.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
img = bytearray(open(IMG, 'rb').read())
for lo, hi in ((0x80279400, 0x802798a0), (0x8027b740, 0x8027baa8)):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)   # pacibsp / autibsp
        if w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)                  # retab -> ret
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
DATA, DSIZE = 0x10000000, 0x100000          # host.cpp maps the same addresses
STUBS = 0x30000000                          # the pre-draw function: a ret at STUBS
STK, STOP = 0x20000000, 0x20100000
uc.mem_map(DATA, DSIZE)
uc.mem_map(STUBS, 0x1000)
uc.mem_write(STUBS, struct.pack('<I', 0xd65f03c0) * 0x400)
uc.mem_map(STK, 0x100000)
uc.mem_map(STOP, 0x1000)
SP = STK + 0x80000
G_MGR = 0x84ea2ea8                          # [g_84ca2bc8] = 0x84ea2ea8: the manager pointer
G_PRIMS = 0x84ea1ba8                        # [g_84ca2d50] = 0x84ea1ba8: the agl primitive textures
assert struct.unpack_from('<Q', img, 0x84ca2bc8 - B)[0] == G_MGR
assert struct.unpack_from('<Q', img, 0x84ca2d50 - B)[0] == G_PRIMS

ID_TLS, ID_CORE, ID_HAS, ID_DISPATCH, ID_SCENE, ID_MASK, ID_PRE = 0x500, 0x501, 0x600, 0x601, 0x602, 0x603, 0x604
IMAGE_STUBS = {0x83c61cf0: ID_TLS, 0x83c61f60: ID_CORE, 0x8027be40: ID_HAS, 0x8027c9e0: ID_DISPATCH,
               0x8027c330: ID_SCENE, 0x80105fa0: ID_MASK, STUBS: ID_PRE}

SPECIAL = [0x7fc00000, 0xffc00000, 0x7f800001, 0x7f800000, 0xff800000, 0, 0x80000000, 1, 0x80000001, 0x007fffff,
           0x00800000, 0x7f7fffff, 0xff7fffff, 0x3f800000, 0xbf800000]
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
    def new(self, b, align=16):
        a = self.alloc(len(b), align)
        self.put(a, b)
        return a
    def rand(self, rng, n, align=16):
        return self.new(bytes(rng.getrandbits(8) for _ in range(n)), align)

class Case:
    rng = None
    rets, log = [], []
    view, cams = 0, (0, 0)

def ret_value(k):
    rng = Case.rng
    if k == ID_TLS: return rng.choice([0, 1, 2, 3])
    if k == ID_CORE: return rng.randint(0, 2)
    if k == ID_HAS: return rng.choice([0, 1, 1, 2, 3, rng.getrandbits(64)])
    return rng.getrandbits(64)

def x(r): return uc.reg_read(r)
XR = [getattr(sys.modules['unicorn.arm64_const'], 'UC_ARM64_REG_X%d' % i) for i in range(8)]

def swap_camera():
    if not Case.view: return
    cur = struct.unpack('<Q', uc.mem_read(Case.view + 0x18, 8))[0]
    uc.mem_write(Case.view + 0x18, struct.pack('<Q', Case.cams[1] if cur == Case.cams[0] else Case.cams[0]))

def on_stub(k):
    xs = [x(r) for r in XR]
    w = [v & 0xffffffff for v in xs]
    vals, blk = [], b''
    if k == ID_HAS: vals = [xs[0], w[1], xs[2]]
    elif k == ID_DISPATCH:
        vals = [xs[0], xs[1], xs[2], w[3], w[4], w[6]]
        b = bytearray(uc.mem_read(xs[5], 0xf8))
        b[0xac:0xb0] = b'\0\0\0\0'                     # CB+0xac: not written by vfx_draw_view_kind_method
        blk = bytes(b)
    elif k == ID_SCENE: vals = [xs[0], xs[1], xs[2], w[3], w[4], xs[6], w[7]]
    elif k == ID_MASK: vals = [xs[0], w[1]]
    elif k == ID_PRE: vals = [xs[0], xs[1], xs[2], w[3], xs[4]]
    Case.log.append((k, vals, blk))
    v = ret_value(k)
    Case.rets.append(v)
    if k in (ID_DISPATCH, ID_SCENE, ID_MASK, ID_PRE) and v & 1: swap_camera()
    uc.reg_write(UC_ARM64_REG_X0, v)

def hooks():
    def on_image(uc, a, sz, ud):
        on_stub(IMAGE_STUBS[a])
        uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
    for a in IMAGE_STUBS: uc.hook_add(UC_HOOK_CODE, on_image, begin=a, end=a)

COVER = {0x8027b810: 'kind: first gate passed', 0x8027b8bc: 'kind: second gate passed', 0x8027b924: 'kind 1..4',
         0x8027b9ec: 'kind: camera record', 0x8027b7f0: 'kind: last group (1)', 0x8027ba80: 'kind: last group (2)',
         0x80279484: 'water: pairs', 0x802794a8: 'water: pairs (call)', 0x802795a8: 'water: mask, no pairs',
         0x802794ec: 'water: mask off', 0x8027957c: 'water: no mask off', 0x80279578: 'water: mask on',
         0x80279448: 'water: pre-draw', 0x8027963c: '14_15 colour off', 0x80279614: '14_15 no manager',
         0x802796c4: '14_15 scene path', 0x802795f4: '14_15 manager flag return', 0x802797ac: '11_12 colour off',
         0x80279834: '11_12 scene path', 0x80279784: '11_12 no manager', 0x83539284: 'colour writes set'}
hits = dict.fromkeys(COVER, 0)
def cover():
    def on(uc, a, sz, ud): hits[a] += 1
    for a in COVER: uc.hook_add(UC_HOOK_CODE, on, begin=a, end=a)

def run(pc, regs, fregs=()):
    for i, v in enumerate(regs): uc.reg_write(XR[i], v & (2**64 - 1))
    for i, v in enumerate(fregs): uc.reg_write(getattr(sys.modules['unicorn.arm64_const'], 'UC_ARM64_REG_Q%d' % i), v)
    uc.reg_write(UC_ARM64_REG_SP, SP)
    uc.mem_write(SP - 0x4000, bytes([0xa5]) * 0x4000)
    uc.reg_write(UC_ARM64_REG_X30, STOP)
    uc.ctl_flush_tb()
    uc.emu_start(pc, STOP, count=200000)
    assert uc.reg_read(UC_ARM64_REG_PC) == STOP, hex(uc.reg_read(UC_ARM64_REG_PC))

# ---- the objects ----

def vfx_system(m, rng):
    s = bytearray(rng.getrandbits(8) for _ in range(0x930))
    struct.pack_into('<i', s, 0x28, rng.choice([0, 1, 2, 8, 0x100, -5, 0x7fffffff, -0x80000000]))
    for off in (0x900, 0x918): struct.pack_into('<Q', s, off, m.rand(rng, 0x18))
    return m.new(s)

def manager(m, rng, method):
    g = bytearray(rng.getrandbits(8) for _ in range(0x1410))
    struct.pack_into('<Q', g, 0x1030, vfx_system(m, rng))
    fl = rng.getrandbits(32)
    for b, p in ((20, 0.5), (24, 0.3)):
        fl = fl | (1 << b) if rng.random() < p else fl & ~(1 << b)
    struct.pack_into('<I', g, 0x1378, fl)
    en = rng.getrandbits(32)
    for meth in method if isinstance(method, list) else [method]:
        if rng.random() < 0.85: en |= 1 << (meth & 31)
    struct.pack_into('<I', g, 0x13ec, en)
    for off in (0x1404, 0x1408): struct.pack_into('<I', g, off, rng.choice([1, 1, 0, 2, rng.getrandbits(32)]))
    return m.new(g)

def set_manager(m, rng, method, null_p=0.08):
    a = 0 if rng.random() < null_p else manager(m, rng, method)
    uc.mem_write(G_MGR, struct.pack('<Q', a))
    return a

def texture(m, rng):
    t = bytearray(rng.getrandbits(8) for _ in range(0x70))
    for off in (0x40, 0x42): struct.pack_into('<H', t, off, rng.choice([0, 1, 2, 3, 720, 1280, 0xffff,
                                                                     rng.getrandbits(16)]))
    struct.pack_into('<H', t, 0x4a, rng.choice([3, 3, 0, 1, 2, 4, 0x103, rng.getrandbits(16)]))
    struct.pack_into('<i', t, 0x68, rng.choice([0, 1, -1, 0x7fffffff, -0x80000000, rng.randint(-5, 2000)]))
    return m.new(t)

def primitives(m, rng):
    p = bytearray(rng.getrandbits(8) for _ in range(0xd8))
    struct.pack_into('<Q', p, 0x40, texture(m, rng))
    struct.pack_into('<Q', p, 0xd0, texture(m, rng))
    a = m.new(p)
    uc.mem_write(G_PRIMS, struct.pack('<Q', a))
    return a

def camera_record(m, rng):
    r = bytearray(0x260)
    for off in range(0, 0x260, 4): struct.pack_into('<I', r, off, rf(rng, rng.choice([1.0, 100.0, 5000.0])))
    return m.new(r)

def draw_view(m, rng):
    v = bytearray(rng.getrandbits(8) for _ in range(0x54e0))
    v[8] = rng.getrandbits(8)
    cams = (camera_record(m, rng), camera_record(m, rng))
    assert cams[1] == cams[0] + 0x260             # host.cpp finds the second record there
    struct.pack_into('<Q', v, 0x18, cams[0])
    gs = bytearray(rng.getrandbits(8) for _ in range(0x100))
    struct.pack_into('<i', gs, 0xf8, rng.choice([0, 1, 1, 2, 3, 5, 32, -1, -0x80000000]))
    struct.pack_into('<Q', v, 0x5f8, m.new(gs))
    v[0x54de] = rng.choice([3, 3, 3, 7, 0xb, 0xf, 1, 2, 0, rng.getrandbits(8)])
    a = m.new(v)
    Case.view, Case.cams = a, cams
    return a

def view_set(m, rng):
    n = rng.randint(1, 3)
    recs = bytearray(0x53d8 * n)
    for r in range(n):
        w = bytearray(rng.getrandbits(8) for _ in range(0xab0))
        for off in (0x510, 0xaa8):
            struct.pack_into('<I', w, off, rng.choice([0, 0, 0, 0x20, 0x40000000, 1 << rng.randint(0, 4),
                                                       rng.getrandbits(32)]))
        struct.pack_into('<Q', recs, 0x53d8 * r + 0x5338, m.new(w))
    return m.new(struct.pack('<QIIQ', rng.getrandbits(64), n, rng.getrandbits(32), m.new(recs))), n

def holder(m, rng):
    h = bytearray(rng.getrandbits(8) for _ in range(0x20))
    struct.pack_into('<Q', h, 0x18, view_set(m, rng)[0])
    return m.new(h)

def gfx(m, rng):
    return 0 if rng.random() < 0.1 else m.rand(rng, 0x40)

def fq(rng): return rng.getrandbits(32)

# ---- the kinds ----

def case_view_kind(rng, m):
    method = rng.choice([0xc, 0xd, 0x11, 0x12, 0x14, 0x15, rng.randint(0, 31), rng.randint(32, 300),
                         rng.getrandbits(32)])
    kind = rng.choice([1, 2, 3, 4, 0, 5, -1, 0x80000001, rng.getrandbits(32)]) & 0xffffffff
    mg = set_manager(m, rng, method)
    pr = primitives(m, rng)
    view = draw_view(m, rng)
    g = gfx(m, rng)
    rows, proj = camera_record(m, rng), camera_record(m, rng)
    cam = 0 if rng.random() < 0.3 else camera_record(m, rng)
    a8 = rng.choice([-1, 0, 1, rng.getrandbits(32)]) & 0xffffffff
    run(0x8027b740, [view, g, method, kind, rows, proj, cam, a8], [fq(rng), fq(rng)])
    return [view, g, method, kind, rows, proj, cam, a8, mg, pr]

def case_pass_water(rng, m):
    views, n = view_set(m, rng)
    index = rng.choice([0, 1, 2, rng.randint(0, n - 1), n, n + 1, 0x7fffffff, 0x80000000, 0xffffffff])
    rec = (index if index < n else 0)
    w = struct.unpack('<Q', uc.mem_read(struct.unpack('<Q', uc.mem_read(views + 0x10, 8))[0] + 0x53d8 * rec + 0x5338,
                                         8))[0]
    mask = (struct.unpack('<I', uc.mem_read(w + 0x510, 4))[0] | struct.unpack('<I', uc.mem_read(w + 0xaa8, 4))[0]) & 0x1f
    mg = set_manager(m, rng, [0xc, 0xd, 0x11, 0x12, 0x14, 0x15], 0.0 if mask else 0.15)   # null + mask: the engine faults
    pr = primitives(m, rng)
    view = draw_view(m, rng)
    scene = m.rand(rng, 0x1b78)
    uc.mem_write(scene + 0x1b58 + 0x18, struct.pack('<Q', view_set(m, rng)[0]))
    m.chunks.append((scene + 0x1b70, bytes(uc.mem_read(scene + 0x1b70, 8))))
    d = bytearray(rng.getrandbits(8) for _ in range(0x158))
    struct.pack_into('<Q', d, 0x128, scene)
    struct.pack_into('<Q', d, 0x150, STUBS if rng.random() < 0.5 else 0)
    drawer = m.new(d)
    g = gfx(m, rng)
    ctx = rng.choice([0, m.rand(rng, 0x10)])
    run(0x80279400, [drawer, g, views, view, index | (rng.getrandbits(32) << 32), ctx])
    return [drawer, g, views, view, index, ctx, mg, pr]

def case_pair(rng, m, pc, methods):
    mg = set_manager(m, rng, methods, 0.2)
    pr = primitives(m, rng)
    h = holder(m, rng)
    view = draw_view(m, rng)
    g = gfx(m, rng)
    flag = rng.choice([0, 1, 1, 2, 3, rng.getrandbits(32)])
    other = rng.getrandbits(32)
    if pc == 0x802795c0: regs = [h, g, view, rng.getrandbits(64), flag, other, rng.getrandbits(32)]
    else: regs = [h, g, view, rng.getrandbits(64), rng.getrandbits(64), flag, other, rng.getrandbits(32)]
    run(pc, regs, [fq(rng), fq(rng)])
    return [h, g, view, flag, mg, pr]

def case_14_15(rng, m): return case_pair(rng, m, 0x802795c0, [0x14, 0x15])
def case_11_12(rng, m): return case_pair(rng, m, 0x80279730, [0x11, 0x12])

def case_colour(rng, m):
    Case.view = 0
    g = gfx(m, rng) if rng.random() < 0.7 else 0
    on = rng.choice([0, 1, 2, 3, 0xffffffff, rng.getrandbits(32)])
    run(0x83539270, [rng.getrandbits(64), on, g])
    return [on, g]

KINDS = [case_view_kind, case_pass_water, case_14_15, case_11_12, case_colour]

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 5000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    Case.rng = rng
    hooks()
    cover()
    zero = bytes(DSIZE)
    out.write(struct.pack('<II', len(KINDS), n))
    for kind, fn in enumerate(KINDS):
        for i in range(n):
            uc.mem_write(DATA, zero)
            uc.mem_write(G_MGR, bytes(8))
            uc.mem_write(G_PRIMS, bytes(8))
            m = Mem()
            Case.rets, Case.log, Case.view = [], [], 0
            params = fn(rng, m)
            out.write(struct.pack('<II', kind, len(m.chunks)))
            for a, b in m.chunks: out.write(struct.pack('<QI', a, len(b))); out.write(b)
            out.write(struct.pack('<12Q', *(params + [0] * (12 - len(params)))))
            out.write(struct.pack('<I', len(Case.rets)) + b''.join(struct.pack('<Q', v) for v in Case.rets))
            lg = b''
            for k, vals, blk in Case.log:
                lg += struct.pack('<II', k, len(vals)) + b''.join(struct.pack('<Q', v) for v in vals)
                lg += struct.pack('<I', len(blk)) + blk
            out.write(struct.pack('<I', len(lg)) + lg)
            mem = bytes(uc.mem_read(DATA, m.top - DATA))
            out.write(struct.pack('<I', len(mem)) + mem)
    out.close()
    for a, name in COVER.items(): print('%-28s %8d' % (name, hits[a]), file=sys.stderr)

main()
