# Runs the engine's Vfx3 draw-list and gate code under unicorn on random / edge inputs and writes the cases with the
# engine's results and call logs for host.cpp:
#   0 vfx_group_has_emitters 0x8027be40          4 vfx_pass_draw_callbacks 0x812ac580 (f_812ac560's table walk)
#   1 vfx_draw_list_build 0x8027ce80              5 the callback-list walkers 0x812ad700..0x812ae2d4 (12 of them)
#     (f_81271130, the emplace f_812b9c10)        6 vfx_draw_by_method 0x8027bfe0 (+ the dispatch 0x8027c9e0, the
#   2 vfx_draw_list_sort 0x8027ce10                 list build / sort / draw_method / reset with empty lists)
#   3 vfx_gsys_renderer_draw_check 0x8002e240     7 vfx_draw_scene_method 0x8027c330 (same tail)
# The gsys pass bind (vfx_gsys_blend_override 0x80038110, gfx_bind_blend_state 0x800381e0) runs from the image; its
# four NVN calls are logging stubs in their proc slots.
# The image's code runs with pacibsp / retab / autibsp patched to nop / ret / nop and libc_memset done here. Every
# call the port leaves to its hooks is a stub that logs its arguments (pointers, words, and the stack blocks they
# point to: the camera block, the view parameters, the callbacks' 0x8c block) and returns the next value of the
# case's return script; host.cpp's hooks replay the script and write the same log. The lists stay empty in kinds 6
# and 7 (the esets fail the build), so vfx_draw is never reached (it is a stub here: a call fails the case).
# Usage (repository root):
#   work/venv/bin/python -I hr/port/tests/vfx_draw_list/emu.py <cases.bin> [n per kind] [seed]
# Case: u32 kind, u32 chunk count, chunks (u64 address, u32 length, bytes) of the data region DATA (zero elsewhere),
# u64 params[10], u32 return count, u64 returns, u64 result, u32 log length, log, u32 out length, out (the data
# region DATA..top after the call). Log entry: u32 id, u32 value count, u64 values, u32 block length, block.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
img = bytearray(open(IMG, 'rb').read())
for lo, hi in ((0x8027be40, 0x8027d040), (0x812ac560, 0x812ae2e0), (0x8002e240, 0x8002e400), (0x812b9c10, 0x812b9da0),
               (0x83539260, 0x83539264), (0x81271130, 0x81271138), (0x81252430, 0x81252460), (0x80038110, 0x80038298)):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)   # pacibsp / autibsp
        if w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)                  # retab -> ret
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
DATA, DSIZE = 0x10000000, 0x200000          # host.cpp maps the same addresses
STUBS = 0x30000000                          # stub k at STUBS + 16k (a ret); its log id is k
STK, STOP = 0x20000000, 0x20100000
uc.mem_map(DATA, DSIZE)
uc.mem_map(STUBS, 0x10000)
uc.mem_write(STUBS, struct.pack('<I', 0xd65f03c0) * 0x4000)
uc.mem_map(STK, 0x100000)
uc.mem_map(STOP, 0x1000)
SP = STK + 0x80000
MEMSET = 0x83c62360
G_MGR = 0x84ea2ea8                          # [g_84ca2bc8] = 0x84ea2ea8: the manager pointer
PFN_GEOMETRY = 0x84d67d90                   # [0x84cae798] = 0x84d67d90: pfn_nvnCommandBufferSetGeometryProcessingMode
GSYS_VTABLE = 0x84b3ffb8
SYSBIND = 0x80664580

def stub(k): return STUBS + 16 * k
IMAGE_STUBS = {0x83c61cf0: 0x500, 0x83c61f60: 0x501, 0x83c61fd0: 0x502, 0x80101ec0: 0x503, 0x8027d040: 0x506,
               0x8027cde0: 0x507, 0x812afcc0: 0x300, 0x82bf1020: 0x101f, 0x8003bf90: 0x1021, 0x80105170: 0x1026,
               0x81270d60: 0x600}
ID_BIND_OTHER, ID_GEOMETRY, ID_KEY, ID_TYPE = 0x504, 0x505, 0x200, 0x66
# The gsys pass bind vfx_gsys_blend_override 0x80038110 runs from the image (kind 5, walker 11); its NVN calls go through
# their proc slots to logging stubs: BindBlendState, BindChannelMaskState, BindColorState, SetBlendColor (cmd, pointer)
G_GSYS = 0x84e41668                         # [g_84e41668]: the gsys object (its blend states +0xef18 / +0xef40 / +0xef68)
NVN_BLEND = {0x84d67c20: 0x710, 0x84d67c28: 0x711, 0x84d67c30: 0x712, 0x84d67ea0: 0x713}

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
def finite(rng, scale=100.0):
    return fbits(rng.choice([rng.uniform(-scale, scale), rng.uniform(-scale, scale), rng.uniform(-1, 1),
                             float(rng.randint(-3, 3)), rng.choice([-1, 1]) * 2.0 ** rng.uniform(-30, 30)]))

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

class Case:
    rng = None
    rets, log = [], []

def ret_value(k):
    rng = Case.rng
    if k == 0x500: return rng.choice([0, 1, 2, 3])
    if k == 0x501: return rng.randint(0, 2)
    if k == ID_TYPE: return rng.choice(list(range(0x20)) + [0x40, 0x7fffffff, 0xffffffff])
    if k in (0x1f, 0x20, 0x22, 0x23, 0x101f):
        return rng.choice([0, 1, 1, 1, 1, 2, 3, 0xffffffff00000000, 0x100, rng.getrandbits(64)])
    if k == ID_KEY: return rf(rng, 1000.0) | (rng.getrandbits(32) << 32)
    return rng.getrandbits(64)

def x(r): return uc.reg_read(r)
XR = [UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2, UC_ARM64_REG_X3, UC_ARM64_REG_X4, UC_ARM64_REG_X5]
VR = [getattr(sys.modules['unicorn.arm64_const'], 'UC_ARM64_REG_Q%d' % i) for i in range(8)]
def cb_block(a):
    b = bytearray(uc.mem_read(a, 0xf8))
    b[0xac:0xb0] = b'\0\0\0\0'                         # CB+0xac: never stored (by_method 0x8027bfe0 sp+0xbc, scene_method 0x8027c330 sp+0xcc): undefined
    return bytes(b)

def on_stub(k):
    vals, blk = [], b''
    xs = [x(r) for r in XR]
    if k in (0x1f, 0x20, 0x21, 0x22, 0x101f, 0x1021): vals = xs[:3]
    elif k in (0x23, 0x26, 0x29, 0x1026, 0x32, 0x33, 0x34, 0x35): vals = xs[:4]
    elif k in (0x710, 0x711, 0x712, 0x713): vals = xs[:2]
    elif k in (0x27, 0x28):
        vals = xs[:3] + [xs[3] & 0xffffffff, xs[4]]
        blk = bytearray(uc.mem_read(xs[5], 0x8c))
        blk[0x74:0x78] = b'\0\0\0\0'                   # +0x74: never stored (0x812adae0 / 0x812ae1e0: sp+0x6c..0x73 then +0x78): undefined
        blk = bytes(blk)
    elif k == ID_TYPE: vals = xs[:1]
    elif k == ID_KEY: vals, blk = xs[:1], bytes(uc.mem_read(xs[1], 24))
    elif k == 0x300: vals = [xs[0], xs[1], xs[3], xs[4] & 0xffffffff]
    elif 0x400 <= k < 0x440: vals = xs[:2]
    elif k in (0x500, 0x501, 0x502): vals = []
    elif k == 0x503: blk = cb_block(xs[0])
    elif k == ID_BIND_OTHER: vals, blk = xs[:1], cb_block(xs[1])
    elif k == ID_GEOMETRY: vals = [xs[0], xs[1] & 0xffffffff]
    elif k == 0x506:
        vals = [xs[1] & 0xffffffff, xs[2] & 0xffffffff]
        sp = x(UC_ARM64_REG_SP)
        blk = b''.join(struct.pack('<QQ', x(v) & (2**64 - 1), x(v) >> 64) for v in VR)
        blk += bytes(uc.mem_read(sp, 4)) + bytes(uc.mem_read(sp + 8, 4)) + bytes(uc.mem_read(xs[0], 0x208))
    elif k == 0x507:
        vals = [x(VR[0]) & 0xffffffff, x(VR[1]) & 0xffffffff]
        blk = bytes(uc.mem_read(xs[0], 0x208))
    else: vals = xs
    Case.log.append((k, vals, blk))
    v = ret_value(k)
    Case.rets.append(v)
    uc.reg_write(UC_ARM64_REG_X0, v)
    uc.reg_write(UC_ARM64_REG_Q0, v & 0xffffffff)

def hooks():
    def on_memset(uc, a, sz, ud):
        x0, w1, x2 = (uc.reg_read(r) for r in (UC_ARM64_REG_X0, UC_ARM64_REG_W1, UC_ARM64_REG_X2))
        uc.mem_write(x0, bytes([w1 & 0xff]) * x2)
        uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
    def on_stubs(uc, a, sz, ud):
        on_stub((a - STUBS) // 16)
        uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
    def on_image(uc, a, sz, ud):
        on_stub(IMAGE_STUBS[a])
        uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
    uc.hook_add(UC_HOOK_CODE, on_memset, begin=MEMSET, end=MEMSET)
    uc.hook_add(UC_HOOK_CODE, on_stubs, begin=STUBS, end=STUBS + 0xffff)
    for a in IMAGE_STUBS: uc.hook_add(UC_HOOK_CODE, on_image, begin=a, end=a)

# Coverage counters (printed to stderr): the paths the cases reach
COVER = {0x8027cfe0: 'list entry', 0x8027cef4: 'list key computed', 0x8027cff8: 'list key callback',
         0x8027ce58: 'list sort', 0x8027c094: 'by_method passes gates', 0x8027c2a0: 'by_method 0x16',
         0x8027c3f4: 'scene passes gates', 0x8027c458: 'scene ctx targets', 0x8027c78c: 'scene ctx alt targets',
         0x8027c700: 'scene plain target', 0x8027c830: 'scene alt target', 0x8027c764: 'scene alt viewport',
         0x8027c68c: 'scene ctx texture', 0x8027c79c: 'scene ctx alt texture', 0x8027ca14: 'dispatch draws',
         0x8027ca58: 'profile start', 0x8027cd04: 'profile end', 0x8027ca98: 'sysbind', 0x8027cab8: 'geometry (no L)',
         0x8027cd80: 'geometry (L dirty)', 0x8027cda8: 'L bit 14', 0x8027cd68: 'bind other', 0x8027cb00: 'f_83539260',
         0x8027cc74: 'dispatch group build', 0x8027cca8: 'dispatch last group', 0x8002e3b0: 'gsys type 4/16/25',
         0x8002e388: 'gsys type 21/26/28', 0x8002e338: 'gsys DrawPass 1/7/22', 0x8002e35c: 'gsys DrawPass 5',
         0x8002e380: 'gsys refuses', 0x812ac5ec: 'pass draw call', 0x812ae2b4: 'pass bind call',
         0x8003815c: 'gsys blend bind', 0x800381c4: 'gsys blend flag 6'}
hits = dict.fromkeys(COVER, 0)
def cover():
    def on(uc, a, sz, ud): hits[a] += 1
    for a in COVER: uc.hook_add(UC_HOOK_CODE, on, begin=a, end=a)

def run(pc, regs, stack_words=()):
    for i, v in enumerate(regs): uc.reg_write(XR[i] if i < 6 else (UC_ARM64_REG_X6, UC_ARM64_REG_X7)[i - 6], v)
    uc.reg_write(UC_ARM64_REG_SP, SP)
    uc.mem_write(SP - 0x4000, bytes([0xa5]) * 0x4000)
    uc.reg_write(UC_ARM64_REG_X30, STOP)
    uc.ctl_flush_tb()
    uc.emu_start(pc, STOP, count=5000000)
    assert uc.reg_read(UC_ARM64_REG_PC) == STOP, hex(uc.reg_read(UC_ARM64_REG_PC))
    return uc.reg_read(UC_ARM64_REG_X0)

# ---- the objects ----

def foreign_vtable(m):
    return m.new(b''.join(struct.pack('<Q', stub(s // 8)) for s in range(0, 0x400, 8)))

def renderer(m, rng):
    """A renderer with the shared slots (+0x2d0 / +0x2e0 / +0x3b0 the image's functions) and its resource"""
    vt = bytearray(0x540)
    struct.pack_into('<Q', vt, 0x2d0, 0x808387d0)
    struct.pack_into('<Q', vt, 0x2e0, 0x81252430)
    struct.pack_into('<Q', vt, 0x3b0, 0x80559f60)
    avt = m.new(vt)
    rvt = bytearray(0x340)
    struct.pack_into('<Q', rvt, 0x330, stub(ID_TYPE))
    res = m.new(struct.pack('<Q', m.new(rvt)) + bytes(0x18))
    r = bytearray(rng.getrandbits(8) for _ in range(0x220))
    struct.pack_into('<Q', r, 0, avt)
    struct.pack_into('<i', r, 0x10, rng.choice(list(range(0x18)) + [5, 5, 7, 1, 0x16, 0x17, 0x20, -1, 0x7fffffff]))
    struct.pack_into('<Q', r, 0x28, rng.getrandbits(8) if rng.random() < 0.8 else rng.getrandbits(64))
    struct.pack_into('<Q', r, 0x190, res)
    return m.new(r)

def render_info(m, rng):
    e = bytearray(rng.getrandbits(8) for _ in range(0x380))
    struct.pack_into('<Q', e, 0x360, rng.choice([0, 0, 1, rng.getrandbits(64)]))
    cb = bytearray(rng.getrandbits(8) for _ in range(0xf8))
    struct.pack_into('<I', cb, 0xc0, rng.choice([0, 1, 1, 2, rng.getrandbits(32)]))
    struct.pack_into('<Q', cb, 0xb0, m.new(bytes(rng.getrandbits(8) for _ in range(0xe0))))   # the context (+8: cmd)
    struct.pack_into('<Q', cb, 0xe0, m.new(struct.pack('<Q', rng.choice([0, 0, 1, rng.getrandbits(64)]))))
    ri = bytearray(rng.getrandbits(8) for _ in range(0xd0))
    struct.pack_into('<Q', ri, 0x40, m.new(e))
    struct.pack_into('<Q', ri, 0x68, m.new(cb))
    struct.pack_into('<i', ri, 0xa8, rng.choice([0, 1, 5, 7, 63, 64, 65, -1, -63, -64, -65, 0x7fffffff, -0x80000000,
                                                 rng.randint(-200, 200), 3, 8, 22, 23, 31, 5, 0x45]))
    return m.new(ri)

def sys_base(rng):
    return bytearray(0x2300)

# ---- the kinds ----

def case_has_emitters(rng, m):
    s = sys_base(rng)
    n = rng.choice([0, 1, 2, 3, 5])
    ent = bytearray(0x80 * max(n, 1))
    for i in range(n):
        arr = b''.join(struct.pack('<Q', rng.getrandbits(64) if rng.random() < 0.15 else
                                   (1 << rng.randint(0, 63)) if rng.random() < 0.3 else 0) for _ in range(0x90))
        struct.pack_into('<Q', ent, 0x80 * i + 0x38, m.new(arr) + 0x80)       # groups -16..0x7f
    struct.pack_into('<Q', s, 0x68, m.new(ent))
    struct.pack_into('<i', s, 0x70, n)
    a = m.new(s)
    group = rng.randint(-16, 0x7f) if rng.random() < 0.2 else rng.randint(0, 7)
    mask = rng.getrandbits(64) if rng.random() < 0.3 else 1 << rng.randint(0, 31)
    res = run(0x8027be40, [a, group & 0xffffffff, mask])
    return [a, group & 0xffffffff, mask], res & 1

def eset(m, rng, method_mask, group_mask, alive_p=0.85):
    e = bytearray(rng.getrandbits(8) for _ in range(0x380))
    e[0x18] = 1 if rng.random() < alive_p else rng.choice([0, 2, 0xff])
    e[0x1a] = rng.getrandbits(8) if rng.random() < 0.2 else 0
    struct.pack_into('<Q', e, 0x30, group_mask if rng.random() < 0.8 else rng.getrandbits(64) & rng.getrandbits(64))
    struct.pack_into('<Q', e, 0x38, method_mask if rng.random() < 0.8 else rng.getrandbits(64) & rng.getrandbits(64))
    struct.pack_into('<q', e, 0x40, -1 if rng.random() < 0.85 else rng.choice([0, 1, -2, rng.getrandbits(63)]))
    struct.pack_into('<Q', e, 0x50, 0 if rng.random() < 0.4 else m.new(struct.pack('<I', rf(rng, 50.0))))
    struct.pack_into('<I', e, 0x28, rf(rng, 50.0))
    for k in range(4): struct.pack_into('<I', e, 0xa0 + 4 * k, rf(rng, 100.0))
    return m.new(e)

def groups_and_lists(m, rng, s, ngroups, method_mask, group_mask, alive_p, cores=3, cap=64):
    ranges = bytearray(0xc * ngroups)
    garr = bytearray(0x18 * ngroups)
    for g in range(ngroups):
        n = rng.randint(0, 6)
        es = [0 if rng.random() < 0.15 else eset(m, rng, method_mask, group_mask, alive_p) for _ in range(n + 2)]
        arr = m.new(b''.join(struct.pack('<Q', p) for p in es))
        struct.pack_into('<Q', garr, 0x18 * g, arr)
        b0 = rng.randint(0, n // 2) if rng.random() < 0.8 else rng.randint(0, n + 2)
        e0 = rng.randint(min(b0, n), n) if rng.random() < 0.8 else rng.randint(-3, n)
        struct.pack_into('<iiI', ranges, 0xc * g, b0, e0, rng.getrandbits(32))
    struct.pack_into('<Q', s, 0x20, m.new(garr))
    struct.pack_into('<Q', s, 0x38, m.new(ranges))
    lists = bytearray(0x18 * cores)
    vecs = []
    for c in range(cores):
        buf = m.alloc(16 * cap)
        m.put(buf, bytes(rng.getrandbits(8) for _ in range(16 * cap)))
        k = rng.randint(0, 4)
        vec = m.new(struct.pack('<QQQQQ', buf, buf + 16 * k, buf + 16 * cap, 0, 0))
        struct.pack_into('<Q', lists, 0x18 * c, vec)
        vecs.append(vec)
    struct.pack_into('<Q', s, 0x50, m.new(lists))
    return vecs

def view_param(m, rng):
    p = bytearray(rng.getrandbits(8) for _ in range(0x208))
    for off in range(0x60, 0x70, 4): struct.pack_into('<I', p, off, rf(rng, 100.0))
    return m.new(p)

def case_list_build(rng, m):
    s = sys_base(rng)
    mm, gm = 1 << rng.randint(0, 31), rng.getrandbits(64) if rng.random() < 0.3 else 1 << rng.randint(0, 7)
    groups_and_lists(m, rng, s, 8, mm, gm, 0.85)
    struct.pack_into('<Q', s, 0x930, 0 if rng.random() < 0.7 else stub(ID_KEY))
    a = m.new(s)
    ctx = m.new(struct.pack('<QQI', view_param(m, rng), m.new(bytes(0xf8)), rng.getrandbits(32)) + bytes(4))
    group, core = rng.randint(0, 7), rng.randint(0, 2)
    mask = mm if rng.random() < 0.9 else rng.getrandbits(64)
    run(0x8027ce80, [a, group, mask, gm, ctx, core])
    return [a, group, mask, gm, ctx, core], 0

def case_list_sort(rng, m):
    s = sys_base(rng)
    lists = bytearray(0x18 * 3)
    for c in range(3):
        n = rng.choice([0, 0, 1, 2, 3, 15, 16, 17, rng.randint(0, 3000)])
        buf = m.alloc(16 * max(n, 1))
        struct.pack_into('<Q', lists, 0x18 * c, m.new(struct.pack('<QQQ', buf, buf + 16 * n, buf + 16 * n)))
    struct.pack_into('<Q', s, 0x50, m.new(lists))
    a = m.new(s)
    core = rng.randint(0, 2)
    run(0x8027ce10, [a, core])
    return [a, core], 0

def case_gsys_check(rng, m):
    r, ri = renderer(m, rng), render_info(m, rng)
    obj = m.new(struct.pack('<Q', GSYS_VTABLE))
    res = run(0x8002e240, [obj, r, ri])
    return [obj, r, ri], res & 1

def case_pass_draw(rng, m):
    pad = m.alloc(0x100)
    s = sys_base(rng)
    for e in range(0x40):
        fn = stub(0x400 + e) if rng.random() < 0.4 else 0
        struct.pack_into('<QQ', s, 0x80 + 16 * e, fn, rng.getrandbits(64) if rng.random() < 0.5 else
                         1 << rng.randint(0, 63))
    for off in range(0x480, 0x600, 8): struct.pack_into('<Q', s, off, rng.getrandbits(64))
    a = m.new(s)
    args = bytearray(rng.getrandbits(8) for _ in range(0x30))
    struct.pack_into('<i', args, 0x28, rng.choice([0, 1, 5, 7, 22, 63, 64, 65, 127, -1, -64, -65, rng.randint(-120, 900)]))
    aa = m.new(args)
    cmd = rng.getrandbits(64)
    run(0x812ac580, [a, cmd, aa])
    return [a, cmd, aa, pad], 0

WALKERS = [(0x812ad700, 0xc58, 'eset'), (0x812ad7a0, 0xc70, 'em'), (0x812ad840, 0xc88, 'r'), (0x812ad8a0, 0xca0, 'r'),
           (0x812ad940, 0xcb8, 'cmd r'), (0x812adae0, 0xce8, 'cmd r'), (0x812adbe0, 0xd00, 'cmd r'),
           (0x812adf60, 0xdd8, 'cmd eset'), (0x812adfe0, 0xdf0, 'cmd eset'), (0x812ae060, 0xe08, 'cmd em'),
           (0x812ae0e0, 0xe20, 'cmd em'), (0x812ae1e0, 0x9a0, 'cmd r')]

def case_walker(rng, m):
    s = sys_base(rng)
    w = rng.randrange(len(WALKERS))
    pc, off, form = WALKERS[w]
    fvt = foreign_vtable(m)
    n = rng.choice([0, 1, 1, 2, 3, 4])
    objs = [m.new(struct.pack('<Q', GSYS_VTABLE if rng.random() < 0.5 else fvt) + bytes(8)) for _ in range(n)]
    items = m.new(b''.join(struct.pack('<Q', o) for o in objs) or bytes(8))
    struct.pack_into('<QI', s, off, items, n)
    a = m.new(s)
    r, ri = renderer(m, rng), render_info(m, rng)
    g = m.alloc(0xef90)
    for off in (0xef18, 0xef40, 0xef68):
        o = bytearray(rng.getrandbits(8) for _ in range(0x28))
        o[0x25] = rng.choice([0, 1, 2, 8, rng.getrandbits(8)])
        struct.pack_into('<Q', o, 0, m.new(bytes(8)))
        m.put(g + off, o)
    uc.mem_write(G_GSYS, struct.pack('<Q', g))
    cmd = rng.getrandbits(64)
    obj2 = m.new(bytes(rng.getrandbits(8) for _ in range(0x100)))       # the eset / emitter
    info = m.new(bytes(rng.getrandbits(8) for _ in range(0xb0)))
    if form in ('eset', 'em'): regs = [a, obj2, info]
    elif form == 'r': regs = [a, r, ri]
    elif form == 'cmd r': regs = [a, cmd, r, ri]
    else: regs = [a, cmd, obj2, info]
    res = run(pc, regs)
    return [w, a, r, ri, cmd, obj2, info, g], res & 1 if w in (0, 1, 3, 4) else 0

# ---- the entries (kinds 6 and 7) ----

def manager(m, rng, sys_a, method):
    g = bytearray(rng.getrandbits(8) for _ in range(0x1a00))
    struct.pack_into('<Q', g, 0x1030, sys_a)
    struct.pack_into('<Q', g, 0x1370, rng.getrandbits(64))
    fl = 0
    for b, p in ((0, 0.5), (1, 0.1), (17, 0.5), (18, 0.5), (3, 0.5), (24, 0.3)):
        if rng.random() < p: fl |= 1 << b
    struct.pack_into('<I', g, 0x1378, fl)
    struct.pack_into('<Q', g, 0x1380, rng.choice([0, SYSBIND, SYSBIND, stub(ID_BIND_OTHER)]))
    struct.pack_into('<I', g, 0x13ec, (1 << (method & 31)) | rng.getrandbits(32) if rng.random() < 0.9 else
                     rng.getrandbits(32))
    for c in range(6): struct.pack_into('<i', g, 0x19e0 + 4 * c, rng.randint(0, 9))
    for c in range(6): g[0x19f8 + c] = rng.getrandbits(8)
    a = m.new(g)
    uc.mem_write(G_MGR, struct.pack('<Q', a))
    return a

def vfx_system(m, rng, method):
    """A system whose groups have emitter sets (the gate) that never enter the list (alive != 1)"""
    s = bytearray(rng.getrandbits(8) for _ in range(0x2300))
    ng = rng.randint(1, 8)
    struct.pack_into('<i', s, 0x28, ng)
    # the has-emitters table (groups 0..0x10f by word)
    n = rng.choice([0, 1, 2, 3])
    ent = bytearray(0x80 * max(n, 1))
    for i in range(n):
        arr = b''.join(struct.pack('<Q', (1 << (method & 31)) if rng.random() < 0.15 else rng.getrandbits(64) &
                                   rng.getrandbits(64) & rng.getrandbits(64)) for _ in range(0x110))
        struct.pack_into('<Q', ent, 0x80 * i + 0x38, m.new(arr))
    struct.pack_into('<Q', s, 0x68, m.new(ent))
    struct.pack_into('<i', s, 0x70, n)
    # groups 0..0xff: ranges over a shared pool of emitter sets that fail the build (alive != 1 or null)
    pool = [0] + [eset(m, rng, 1 << (method & 31), rng.getrandbits(64), 0.0) for _ in range(3)]
    arr = m.new(b''.join(struct.pack('<Q', rng.choice(pool)) for _ in range(8)))
    ranges, garr = bytearray(0xc * 0x100), bytearray(0x18 * 0x100)
    for g in range(0x100):
        struct.pack_into('<Q', garr, 0x18 * g, arr)
        struct.pack_into('<iiI', ranges, 0xc * g, rng.randint(0, 4), rng.randint(0, 8), 0)
    struct.pack_into('<Q', s, 0x20, m.new(garr))
    struct.pack_into('<Q', s, 0x38, m.new(ranges))
    lists = bytearray(0x18 * 3)
    for c in range(3):
        buf = m.alloc(16 * 4)
        struct.pack_into('<Q', lists, 0x18 * c, m.new(struct.pack('<QQQQQ', buf, buf, buf + 64, 0, 0)))
    struct.pack_into('<Q', s, 0x50, m.new(lists))
    for off in (0x900, 0x918):
        struct.pack_into('<Q', s, off, m.new(bytes(rng.getrandbits(8) for _ in range(0x18))))
    struct.pack_into('<Q', s, 0x718, m.new(bytes(0x10)))
    struct.pack_into('<Q', s, 0x748, m.new(b''.join(struct.pack('<Q', rng.getrandbits(32) << 3) + bytes(16)
                                                    for _ in range(3))))
    struct.pack_into('<Q', s, 0x760, m.new(bytes(0x10)))
    struct.pack_into('<i', s, 0x708, rng.randint(-5, 50))
    struct.pack_into('<Q', s, 0x930, 0)
    struct.pack_into('<I', s, 0x22d0, finite(rng))
    return m.new(s)

def gfx_context(m, rng):
    g = bytearray(rng.getrandbits(8) for _ in range(0x190))
    struct.pack_into('<Q', g, 0xd8, rng.getrandbits(64))
    g[0x182] = rng.choice([0, 1, 1, 2])
    return m.new(g)

def draw_view(m, rng, cam_bytes):
    v = bytearray(rng.getrandbits(8) for _ in range(0x54e0))
    v[8] = rng.choice([0, 1, 2, 3, 0xff])
    cam = bytearray(cam_bytes)
    for off in range(0, len(cam), 4): struct.pack_into('<I', cam, off, finite(rng, rng.choice([1.0, 100.0, 5000.0])))
    struct.pack_into('<Q', v, 0x18, m.new(cam))
    nt = rng.randint(0, 0x20)
    tabs = bytearray(0x18 * 0x20)
    for t in range(0x20):
        struct.pack_into('<IIQ', tabs, 0x18 * t, rng.randint(0, 12), 0,
                         m.new(bytes(rng.getrandbits(8) for _ in range(8 * 12))))
        tabs[0x18 * t + 0x10] = rng.randint(0, 13)
    struct.pack_into('<I', v, 0x448, nt)
    struct.pack_into('<Q', v, 0x450, m.new(tabs))
    gs = bytearray(rng.getrandbits(8) for _ in range(0x100))
    gc = rng.choice([0, 1, 2, 3, 5])
    for i in range(32): struct.pack_into('<I', gs, 0x78 + 4 * i, rng.randint(0, 7) if rng.random() < 0.9 else
                                         0x100 + rng.randint(0, 0xf))
    struct.pack_into('<i', gs, 0xf8, gc)
    struct.pack_into('<Q', v, 0x5f8, m.new(gs))
    v[0x54de] = rng.choice([3, 3, 3, 7, 0xb, 0xf, rng.getrandbits(8)])
    return m.new(v)

def view_set(m, rng):
    n = rng.randint(1, 2)
    recs = bytearray(rng.getrandbits(8) for _ in range(0x53d8 * n))
    for r in range(n):
        for u in range(3):
            b = 0x53d8 * r + 0x4a0 * u
            for off in (0x3a10, 0x3a14, 0x3a18, 0x3a1c): struct.pack_into('<I', recs, b + off, finite(rng, 2000.0))
    return m.new(struct.pack('<QIIQ', 0, n, 0, m.new(recs)))

def case_by_method(rng, m):
    method = rng.choice([5, 3, 0x16, 0x16, rng.randint(0, 40)])
    sa = vfx_system(m, rng, method)
    mg = manager(m, rng, sa, method)
    nf = rng.randint(1, 3)
    recs = bytearray(rng.getrandbits(8) for _ in range(0xb90 * nf))
    for r in range(nf): struct.pack_into('<Q', recs, 0xb90 * r + 0x18, m.new(bytes(rng.getrandbits(8) for _ in range(0x70))))
    fog = m.new(struct.pack('<QIIQ', 0, nf, 0, m.new(recs)) + bytes([0, 0, rng.choice([1, 1, 1, 0, 2])]) + bytes(5))
    view = draw_view(m, rng, bytes(0x6d0))
    views = view_set(m, rng)
    gfx = gfx_context(m, rng)
    index = rng.choice([0, 1, 2, 3, 0x80000001, 0xffffffff])
    w, h = rng.choice([0, 1, 2, 1280, 1920, 0xffffffff, rng.getrandbits(32)]), rng.choice([0, 1, 720, 1080, 0x80000000])
    run(0x8027bfe0, [fog, gfx, index, method, view, views, w, h])
    return [fog, gfx, index, method, view, views, w, h, mg], 0

def pass_context(m, rng):
    tg = bytearray(rng.getrandbits(8) for _ in range(0x300))
    for k in range(0x18): struct.pack_into('<Q', tg, 0x20 + 8 * k, m.new(bytes(rng.getrandbits(8) for _ in range(0x70))))
    c = bytearray(rng.getrandbits(8) for _ in range(0xc0))
    struct.pack_into('<Q', c, 0x18, m.new(tg))
    struct.pack_into('<Q', c, 0x28, gfx_context(m, rng))
    c[0x3b] = rng.choice([0, 1, 2])
    c[0x63] = rng.randint(0, 3)
    return m.new(c)

def case_scene_method(rng, m):
    method = rng.choice([7, 9, 1, 0x16, 0x1f, 6, 0x1d, 0xc, 0xd, 0x14, 0x15, 0x17, 8, rng.randint(0, 40)])
    sa = vfx_system(m, rng, method)
    mg = manager(m, rng, sa, method)
    if rng.random() < 0.05:
        uc.mem_write(G_MGR, bytes(8))
        mg = 0
    view = draw_view(m, rng, bytes(4 * 0x480 + 0x250))
    views = view_set(m, rng)
    gfx = gfx_context(m, rng)
    ctx = 0 if rng.random() < 0.3 else pass_context(m, rng)
    variation = rng.choice([0, 1, 2, rng.getrandbits(32)])
    kind = rng.choice([0, 0, 1, 2, 3, 4, 0xffffffff])
    run(0x8027c330, [view, gfx, views, method, variation, rng.getrandbits(64), ctx, kind])
    return [view, gfx, views, method, variation, ctx, kind, mg], 0

KINDS = [case_has_emitters, case_list_build, case_list_sort, case_gsys_check, case_pass_draw, case_walker,
         case_by_method, case_scene_method]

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
            uc.mem_write(G_GSYS, bytes(8))
            for a, k in NVN_BLEND.items(): uc.mem_write(a, struct.pack('<Q', stub(k)))
            uc.mem_write(PFN_GEOMETRY, struct.pack('<Q', stub(ID_GEOMETRY)))
            m = Mem()
            Case.rets, Case.log = [], []
            params, res = fn(rng, m)
            out.write(struct.pack('<II', kind, len(m.chunks)))
            for a, b in m.chunks: out.write(struct.pack('<QI', a, len(b))); out.write(b)
            out.write(struct.pack('<10Q', *(params + [0] * (10 - len(params)))))
            out.write(struct.pack('<I', len(Case.rets)) + b''.join(struct.pack('<Q', v) for v in Case.rets))
            out.write(struct.pack('<Q', res))
            lg = b''
            for k, vals, blk in Case.log:
                lg += struct.pack('<II', k, len(vals)) + b''.join(struct.pack('<Q', v) for v in vals)
                lg += struct.pack('<I', len(blk)) + blk
            out.write(struct.pack('<I', len(lg)) + lg)
            mem = bytes(uc.mem_read(DATA, m.top - DATA))
            out.write(struct.pack('<I', len(mem)) + mem)
    out.close()
    for a, name in COVER.items(): print('%-26s %8d' % (name, hits[a]), file=sys.stderr)

main()
