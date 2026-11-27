# Runs the engine's CPU occluder build and the depth grid staging under unicorn on random / edge inputs and writes the
# cases with the engine's results for host.cpp:
#   kind 1 cull_occluder_proj_setup 0x80823e00 (math_logf 0x85750910 from the image)
#   kind 2 cull_cpu_objects 0x808226e0 (calls cull_occluder_proj_setup from the image)
#   kind 3 cull_grid_occluder 0x80822260 (mtx34_inverse 0x8035d5a0 and frustum_from_projection 0x80360a60 stubbed,
#          the same stubs as host.cpp's hooks; cull_cpu_objects from the image)
#   kind 4 job_calc_runner 0x80099e58..0x8009a0f0 (the staging fill; the frame slots it reads set up here)
#   kind 5 depth_grid_camera_write 0x80365b70 (the block's +0x28 / +0x40 slots, nvnMemoryPoolGetFlags and
#          nvnMemoryPoolFlushMappedRange logging stubs returning the case's script values)
#   kind 6 ubo_view_camera_write's member 23 segment 0x806dd35c..0x806dd3a8 with 0x806ddae4..0x806ddb10 (the alignment
#          slot: a logging stub, or ubo_alignment_get 0x8002a580 itself replaced by one; memcpy / memset logged)
# libc_memcpy / libc_memset are done here; nn::os::GetSystemTick returns the case's ticks; f_83335b80 is a stub
# returning [x0] * 3 + 5. pacibsp / autibsp / retab in the ranges run are patched to nop / nop / ret.
# Usage (repository root):
#   work/venv/bin/python -I hr/port/tests/occluder_build/emu.py <cases.bin> [n per kind] [seed]
# Case: u32 kind, u32 chunk count, chunks (u64 address, u32 length, bytes) of the data region (zero elsewhere),
# u64 params[8], u32 log length, log words (u64), then the chunks' final bytes in the same order.
import math, random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
img = bytearray(open(IMG, 'rb').read())
for lo, hi in ((0x80822260, 0x80824580), (0x80365b70, 0x80365ce4), (0x85750910, 0x85750c00)):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd503233f, 0xd50323ff, 0xd50323bf): struct.pack_into('<I', img, a - B, 0xd503201f)
        if w in (0xd65f0fff, 0xd65f0bff): struct.pack_into('<I', img, a - B, 0xd65f03c0)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
DATA, DSIZE = 0x10000000, 0x200000          # host.cpp maps the same addresses
STK, STOP, STUB = 0x20000000, 0x20100000, 0x20200000
uc.mem_map(DATA, DSIZE)
uc.mem_map(STK, 0x100000)
uc.mem_map(STOP, 0x1000)
uc.mem_map(STUB, 0x1000)
SP = STK + 0x80000
MEMSET, MEMCPY, TICK, TOUS = 0x83c62360, 0x83c62370, 0x83c61fd0, 0x83335b80
MTXINV, FFP = 0x8035d5a0, 0x80360a60
ALIGN_GET = 0x8002a580   # ubo_alignment_get, the alignment slot's default (a logging stub here too)
ALIGN_FN, RESERVE_FN, FLAGS_FN, FLUSH_FN = STUB, STUB + 0x10, STUB + 0x20, STUB + 0x30
PFN_FLAGS, PFN_FLUSH = 0x84d673b8, 0x84d67390
uc.mem_write(PFN_FLAGS, struct.pack('<Q', FLAGS_FN))
uc.mem_write(PFN_FLUSH, struct.pack('<Q', FLUSH_FN))
MASK64 = (1 << 64) - 1

SPECIAL = [0x7fc00000, 0xffc00000, 0x7f800001, 0x7fa00000, 0x7f800000, 0xff800000, 0, 0x80000000, 1, 0x80000001,
           0x007fffff, 0x00800000, 0x7f7fffff, 0xff7fffff, 0x3f800000, 0xbf800000]
def fbits(x): return struct.unpack('<I', struct.pack('<f', x))[0]
def rf(rng, scale=100.0, special=0.05):
    r = rng.random()
    if r < special: return rng.choice(SPECIAL)
    if r < special + 0.02: return rng.getrandbits(32)
    if r < special + 0.05: return fbits(rng.choice([-1, 1]) * 2.0 ** rng.uniform(-40, 40))
    return fbits(rng.uniform(-scale, scale))
def noisy(rng, v, p=0.03):
    return rf(rng, 10.0, 0.5) if rng.random() < p else fbits(v)

class Mem:
    """The data region: a bump allocator; every chunk goes to unicorn and into the case."""
    ZERO = bytes(DSIZE)
    def __init__(self):
        uc.mem_write(DATA, Mem.ZERO)   # cleared per case: reads past a chunk see zeros, as in host.cpp
        self.chunks, self.top = [], DATA
    def alloc(self, n, align=16):
        self.top = (self.top + align - 1) & ~(align - 1)
        a = self.top
        self.top += max(n, 1)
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

state = {'ticks': [], 'log': None, 'script': []}
def hooks():
    def ret(uc, v=None):
        if v is not None: uc.reg_write(UC_ARM64_REG_X0, v & MASK64)
        uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
    def x(uc, n): return uc.reg_read(UC_ARM64_REG_X0 + n)
    def on_memset(uc, a, sz, ud):
        if state['log'] is not None: state['log'] += [0x73, x(uc, 0), x(uc, 1) & 0xffffffff, x(uc, 2)]
        uc.mem_write(x(uc, 0), bytes([x(uc, 1) & 0xff]) * x(uc, 2)); ret(uc)
    def on_memcpy(uc, a, sz, ud):
        d, s, n = x(uc, 0), x(uc, 1), x(uc, 2)
        if state['log'] is not None: state['log'] += [0x6d, d, n]
        uc.mem_write(d, bytes(uc.mem_read(s, n))); ret(uc, d)
    def on_tick(uc, a, sz, ud): ret(uc, state['ticks'].pop(0))
    def on_tous(uc, a, sz, ud):
        v = struct.unpack('<q', uc.mem_read(x(uc, 0), 8))[0]
        ret(uc, v * 3 + 5)
    def on_mtxinv(uc, a, sz, ud):
        uc.mem_write(x(uc, 0), bytes(uc.mem_read(x(uc, 1), 0x30))); ret(uc, 1)
    def on_ffp(uc, a, sz, ud):
        f, p, o = x(uc, 0), x(uc, 1), x(uc, 2)
        uc.mem_write(f + 0x148, bytes(uc.mem_read(p, 0x80)))
        uc.mem_write(f + 0x48, bytes(uc.mem_read(p + 0x80, 0x60)))
        for k, r in enumerate((UC_ARM64_REG_S0, UC_ARM64_REG_S1, UC_ARM64_REG_S2, UC_ARM64_REG_S3)):
            uc.mem_write(f + 0x1c8 + 4 * k, struct.pack('<I', uc.reg_read(r) & 0xffffffff))
        uc.mem_write(f + 0x1dc, bytes(uc.mem_read(o, 4)))
        ret(uc)
    def on_align(uc, a, sz, ud):
        state['log'] += [0x61, x(uc, 0)]; ret(uc, state['script'].pop(0))
    def on_align_get(uc, a, sz, ud):
        state['log'] += [0x62, x(uc, 0)]; ret(uc, state['script'].pop(0))
    def on_reserve(uc, a, sz, ud):
        state['log'] += [0x72, x(uc, 0), x(uc, 1) & 0xffffffff]; ret(uc)
    def on_flags(uc, a, sz, ud):
        state['log'] += [0x66, x(uc, 0)]; ret(uc, state['script'].pop(0))
    def on_flush(uc, a, sz, ud):
        state['log'] += [0x46, x(uc, 0), x(uc, 1), x(uc, 2)]; ret(uc)
    for a, f in ((MEMSET, on_memset), (MEMCPY, on_memcpy), (TICK, on_tick), (TOUS, on_tous), (MTXINV, on_mtxinv),
                 (FFP, on_ffp), (ALIGN_FN, on_align), (ALIGN_GET, on_align_get), (RESERVE_FN, on_reserve), (FLAGS_FN, on_flags),
                 (FLUSH_FN, on_flush)):
        uc.hook_add(UC_HOOK_CODE, f, begin=a, end=a)

# Every block start of the functions run (the lifter's blocks: re fn), counted; the ones never reached are printed
BLOCKS_GRID = [0x80822260, 0x808222a0, 0x80822568, 0x80822578, 0x80822584, 0x8082263c, 0x80822640, 0x80822678,
    0x80822680, 0x808226b0, 0x808226b4, 0x808226c0]
BLOCKS_CPU = [0x808226e0, 0x80822724, 0x80822734, 0x80822800, 0x80822818, 0x80822828, 0x80822830, 0x80822844,
    0x80822850, 0x80822864, 0x808228f0, 0x808228f4, 0x808228f8, 0x80822908, 0x808229f0, 0x808229fc,
    0x80822b6c, 0x80822b74, 0x80822b80, 0x80822be4, 0x80822c18, 0x80822c88, 0x80822e18, 0x80822e3c,
    0x80822e48, 0x80822e64, 0x80822e68, 0x80822e84, 0x80822e88, 0x80822eb8, 0x80822ebc, 0x80822ee4,
    0x80822ee8, 0x80822f00, 0x80822f04, 0x80822f40, 0x80822f70, 0x80822f78, 0x80822f8c, 0x80822f9c,
    0x80822fc0, 0x80822fc4, 0x80822fd0, 0x80822fe0, 0x80822fe8, 0x80822fec, 0x80822ff4, 0x8082301c,
    0x8082305c, 0x80823068, 0x8082306c, 0x80823080, 0x80823084, 0x80823090, 0x808230a4, 0x808230dc,
    0x808230e4, 0x808230e8, 0x808230f4, 0x808230fc, 0x8082310c, 0x80823110, 0x8082311c, 0x80823124,
    0x8082312c, 0x80823134, 0x80823218, 0x80823224, 0x80823294, 0x808232e8, 0x808232f4, 0x80823384,
    0x808233d8, 0x808233e4, 0x80823440, 0x808234a0, 0x808234a4, 0x808234b0, 0x808234b8, 0x808234e0,
    0x808234e8, 0x80823520, 0x80823528, 0x80823540, 0x80823550, 0x8082355c, 0x80823568, 0x80823580,
    0x8082358c, 0x80823598, 0x808235b4, 0x80823624, 0x80823638, 0x8082363c, 0x80823650, 0x80823680,
    0x80823684, 0x80823690, 0x80823694, 0x8082369c, 0x808236a4, 0x808236ac, 0x808236b8, 0x808236f8,
    0x8082370c, 0x80823738, 0x80823744, 0x80823748, 0x80823768, 0x80823778, 0x808237a4, 0x808237b4,
    0x808237c0, 0x8082380c, 0x80823820, 0x80823824, 0x80823830, 0x80823834, 0x80823844, 0x80823864,
    0x80823894, 0x8082389c, 0x808238a8, 0x808238b4, 0x808238dc, 0x808238e0, 0x808238e8, 0x80823908,
    0x8082390c, 0x80823920, 0x8082392c, 0x80823934, 0x8082394c, 0x80823960, 0x80823968, 0x80823974,
    0x808239c4, 0x808239cc, 0x808239d0, 0x80823b4c, 0x80823b6c, 0x80823b8c, 0x80823bb0, 0x80823bbc,
    0x80823bc4, 0x80823be0, 0x80823c20, 0x80823c24, 0x80823c30, 0x80823c34, 0x80823c60, 0x80823c64,
    0x80823c6c, 0x80823c74, 0x80823c7c, 0x80823c84, 0x80823c8c, 0x80823c94, 0x80823c9c, 0x80823ca4,
    0x80823cac, 0x80823cb4, 0x80823cbc, 0x80823cc4, 0x80823ccc, 0x80823d28, 0x80823d38, 0x80823d4c,
    0x80823d60, 0x80823d78, 0x80823db4, 0x80823db8, 0x80823de4, 0x80823dec, 0x80823df4]
BLOCKS_PROJ = [0x80823e00, 0x80823e2c, 0x80823e60, 0x80823eec, 0x80823ef8, 0x80823f08, 0x80823f64, 0x80823f70,
    0x80823f74, 0x80823f80, 0x80823f90, 0x80823fbc, 0x80823fc8, 0x80823fd8, 0x80823fdc, 0x80824008,
    0x80824014, 0x80824024, 0x80824028, 0x80824050, 0x80824054, 0x80824060, 0x8082408c, 0x8082412c,
    0x80824138, 0x80824148, 0x8082419c, 0x808241a8, 0x808241b8, 0x808241c8, 0x808241f4, 0x80824200,
    0x80824210, 0x80824214, 0x80824240, 0x8082424c, 0x8082425c, 0x80824260, 0x80824280, 0x80824284,
    0x8082434c, 0x8082435c, 0x80824364, 0x80824370, 0x8082437c, 0x808243b8, 0x808243e8, 0x80824424,
    0x80824460, 0x8082449c, 0x808244d8, 0x808244e0, 0x808244ec, 0x80824528, 0x80824534, 0x80824570]
BLOCKS_STAGE = [0x80099e58, 0x80099e70, 0x80099ea8, 0x80099eb4, 0x80099f04, 0x80099f24, 0x80099f2c, 0x80099f70,
    0x8009a0a4, 0x8009a0ac, 0x8009a0bc, 0x8009a0ec, 0x8009b1cc, 0x8009b1d4]
BLOCKS_CAMERA = [0x80365b70, 0x80365be0, 0x80365c3c, 0x80365c60, 0x80365cbc, 0x80365cd4]
BLOCKS_M23 = [0x806dd35c, 0x806dd364, 0x806dd37c, 0x806dd42c, 0x806dd434, 0x806ddae4, 0x806ddb08]
ALL_BLOCKS = BLOCKS_GRID + BLOCKS_CPU + BLOCKS_PROJ + BLOCKS_STAGE + BLOCKS_CAMERA + BLOCKS_M23
# Edges that share a block with another path: (taken count) = hits[a] - hits[b]
EDGES = {'proj col n1 zero (b.ls 0x80823ee8)': (0x80823e60, 0x80823eec),
         'proj row n1 zero (b.ls 0x80824128)': (0x8082408c, 0x8082412c),
         'proj row n2 zero (b.ls 0x80824198)': (0x80824148, 0x8082419c)}
hits = dict.fromkeys(ALL_BLOCKS, 0)
def cover():
    def on(uc, a, sz, ud): hits[a] += 1
    for a in ALL_BLOCKS: uc.hook_add(UC_HOOK_CODE, on, begin=a, end=a)

def run(pc, regs, sregs=(), until=STOP, setup=None):
    uc.reg_write(UC_ARM64_REG_SP, SP)
    for r, v in regs: uc.reg_write(r, v)
    for r, v in sregs: uc.reg_write(r, v)
    uc.reg_write(UC_ARM64_REG_X30, STOP)
    if setup: setup()
    uc.ctl_flush_tb()
    uc.emu_start(pc, until, count=1000000000)
    assert uc.reg_read(UC_ARM64_REG_PC) == until, hex(uc.reg_read(UC_ARM64_REG_PC))

# ---- the objects ----------------------------------------------------------------------------------------------------

def rotation(rng, amount):
    a, b, c = (rng.uniform(-amount, amount) for _ in range(3))
    ca, sa, cb, sb, cc, sc = math.cos(a), math.sin(a), math.cos(b), math.sin(b), math.cos(c), math.sin(c)
    rx = [[1, 0, 0], [0, ca, -sa], [0, sa, ca]]
    ry = [[cb, 0, sb], [0, 1, 0], [-sb, 0, cb]]
    rz = [[cc, -sc, 0], [sc, cc, 0], [0, 0, 1]]
    def mul(p, q): return [[sum(p[i][k] * q[k][j] for k in range(3)) for j in range(3)] for i in range(3)]
    return mul(rz, mul(ry, rx))

def camera_params(rng):
    n = rng.choice([0.1, 0.5, 1.0, rng.uniform(0.05, 10)])
    f = n + rng.choice([100.0, 1000.0, rng.uniform(1, 5000)])
    fovy = rng.uniform(0.3, 1.6)
    aspect = rng.choice([16 / 9, 4 / 3, rng.uniform(0.5, 3)])
    return n, f, fovy, aspect

def frustum(rng, cam=None, view=None, garbage=0.05):
    """A frustum class object (0x270 bytes): a perspective camera, a little noise, sometimes random bytes"""
    if rng.random() < garbage:
        return bytearray(rng.getrandbits(8) for _ in range(0x270))
    n, f, fovy, aspect = cam or camera_params(rng)
    t = math.tan(fovy * 0.5)
    c = bytearray(0x270)
    struct.pack_into('<Q', c, 0, 0x84b4a8f8)
    if view is None:
        R = rotation(rng, rng.choice([0.0, 0.05, 0.5]))
        T = [rng.uniform(-50, 50) for _ in range(3)]
        view = [[R[i][0], R[i][1], R[i][2], T[i]] for i in range(3)]
    R = [row[:3] for row in view]
    T = [row[3] for row in view]
    inv = [[R[0][i], R[1][i], R[2][i], -(R[0][i] * T[0] + R[1][i] * T[1] + R[2][i] * T[2])] for i in range(3)]
    for r in range(3):
        for k in range(4):
            struct.pack_into('<I', c, 0xa8 + 16 * r + 4 * k, noisy(rng, view[r][k], 0.005))
            struct.pack_into('<I', c, 0xd8 + 16 * r + 4 * k, noisy(rng, inv[r][k], 0.005))
    for d, base in ((n, 0x48), (f, 0x78)):
        w, h = d * t * aspect, d * t
        for k, (sx, sy) in enumerate(((-1, 1), (-1, -1), (1, -1), (1, 1))):
            for j, v in enumerate((sx * w, sy * h, -d)):
                struct.pack_into('<I', c, base + 12 * k + 4 * j, noisy(rng, v, 0.01))
    ox, oy = (rng.uniform(-0.1, 0.1), rng.uniform(-0.1, 0.1)) if rng.random() < 0.3 else (0.0, 0.0)
    P = [[1 / (t * aspect), 0, ox, 0], [0, 1 / t, oy, 0], [0, 0, -(f + n) / (f - n), -2 * f * n / (f - n)],
         [0, 0, -1, 0]]
    for r in range(4):
        for k in range(4):
            struct.pack_into('<I', c, 0x148 + 16 * r + 4 * k, noisy(rng, P[r][k], 0.005))
            struct.pack_into('<I', c, 0x188 + 16 * r + 4 * k, rf(rng, 2.0))
    struct.pack_into('<4I', c, 0x1c8, noisy(rng, n, 0.02), noisy(rng, f, 0.02), fbits(fovy), fbits(aspect))
    struct.pack_into('<4I', c, 0x1d8, fbits(1.0), noisy(rng, t, 0.02), fbits(1 / t), fbits(1 / (f - n)))
    for off in range(0x1e8, 0x268, 4): struct.pack_into('<I', c, off, rf(rng, 10.0))
    return c

def proj_setup(rng, m, nx, ny, counts=None):
    """A ProjSetup (0xb0) with its arrays; returns its bytes (to be placed by the caller)"""
    p = bytearray(rng.getrandbits(8) for _ in range(0xb0))
    cc, rc = counts or (rng.choice([nx, nx, nx, nx - 3, 0, nx + 2]), rng.choice([ny, ny, ny, ny - 2, 0]))
    cc, rc = max(cc, 0), max(rc, 0)
    ac = m.new(bytes(rng.getrandbits(8) for _ in range(0x30 * max(cc, 1))))
    ar = m.new(bytes(rng.getrandbits(8) for _ in range(0x30 * max(rc, 1))))
    struct.pack_into('<IIQIIQ', p, 0, cc, 0, ac, rc, 0, ar)
    struct.pack_into('<ii', p, 0x20, nx, ny)
    return p

def occluder(rng, m, producer=None, current=None):
    """O (0x738 bytes) with its arrays; returns its bytes (placed by the caller)"""
    o = bytearray(rng.getrandbits(8) for _ in range(0x738))
    fl = rng.getrandbits(32)
    if rng.random() < 0.9: fl = (fl | 1) & ~0x20
    if rng.random() < 0.5: fl &= ~0x80
    if rng.random() < 0.6: fl &= ~0x100
    struct.pack_into('<I', o, 0, fl)
    cam = camera_params(rng)
    R = rotation(rng, 0.02)
    view = [[R[i][0], R[i][1], R[i][2], rng.uniform(-5, 5)] for i in range(3)]
    o[0x10:0x280] = producer or frustum(rng, cam, view)
    o[0x280:0x4f0] = current or frustum(rng, cam, view if rng.random() < 0.5 else None)
    if rng.random() < 0.15:
        W, H = rng.choice([(1, 1), (0, 5), (5, 0), (-1, 3), (3, -2), (48, 48)])
    else:
        W, H = rng.randint(1, 48), rng.randint(1, 48)
    while W * H > 0x900: H -= 1
    GW, GH = (rng.randint(1, 40), rng.randint(1, 30)) if rng.random() < 0.9 else rng.choice([(0, 4), (3, 0), (1, 1)])
    o[0x4f0:0x5a0] = proj_setup(rng, m, GW, GH)
    o[0x5a0:0x650] = proj_setup(rng, m, W, H)
    ng = max(GW * GH, 1)
    ga = bytearray(4 * ng)
    for i in range(ng):
        r = rng.random()
        v = rf(rng, 1.0, 0.3) if r < 0.05 else fbits(rng.uniform(1.0, 1.3)) if r < 0.2 else fbits(rng.uniform(0, 1))
        struct.pack_into('<I', ga, 4 * i, v)
    struct.pack_into('<Q', o, 0x650, m.new(ga))
    struct.pack_into('<Q', o, 0x658, m.new(bytes(rng.choice([0, 0, 1]) for _ in range(ng))))
    nc = max(W * H, 1)
    struct.pack_into('<Q', o, 0x668, m.new(bytes(rng.getrandbits(8) for _ in range(8 * nc))))
    def opt(lo, hi): return rf(rng, 1.0, 0.3) if rng.random() < 0.15 else rng.choice([fbits(-1.0), fbits(rng.uniform(lo, hi))])
    struct.pack_into('<5I', o, 0x670, opt(0, cam[1]), opt(0, cam[1]), opt(0, cam[1] * 0.1), opt(-3, 3),
                     opt(0, 0.2))
    npc = rng.randint(1, 700)
    struct.pack_into('<I', o, 0x6b0, npc)
    pc = bytearray(12 * npc)
    for i in range(npc):
        struct.pack_into('<II', pc, 12 * i, rf(rng, 50.0, 0.1), rf(rng, 50.0, 0.1))
        pc[12 * i + 8] = rng.getrandbits(8)
    struct.pack_into('<Q', o, 0x6b8, m.new(pc))
    cap = rng.randint(1, 10)
    struct.pack_into('<I', o, 0x6c0, cap)
    lv = bytearray(6 * cap)
    for i in range(cap):
        struct.pack_into('<HHH', lv, 6 * i, rng.randint(0, 30), rng.randint(0, 30), rng.randint(0, 600))
    struct.pack_into('<Q', o, 0x6c8, m.new(lv))
    o[0x6d8] = rng.randint(0, cap + 1)
    o[0x6d9] = rng.choice([0, 1, 4, 8, 255])
    o[0x6dd] = rng.choice([1, 1, 2, 2, 3, 4, 0, 5])
    nr = rng.choice([GW * GH, GW * GH, rng.randint(0, GW * GH + 3)])
    struct.pack_into('<I', o, 0x6e8, nr)
    struct.pack_into('<Q', o, 0x6f0, m.new(bytes(rng.getrandbits(8) for _ in range(0x20 * max(nr, 1)))))
    return o, (W, H, GW, GH)

# ---- the kinds ------------------------------------------------------------------------------------------------------

def case_proj(rng, m):
    nx, ny = rng.choice([(rng.randint(1, 48), rng.randint(1, 48)), (0, 3), (3, 0), (-1, -1), (1, 1)])
    p = proj_setup(rng, m, nx, ny)
    ap = m.new(p)
    fr = frustum(rng, garbage=0.1)
    r = rng.random()
    if r < 0.05: fr[0x48:0xa8] = bytes(0x60)                                   # every corner 0: zero normals
    elif r < 0.1: fr[0x48:0xa8] = fr[0x48:0x54] * 8                           # one point: zero normals
    elif r < 0.13:                                                             # tiny / huge corners
        e = rng.choice([1e-12, 1e-20, 1e19, 3e38])
        for off in range(0x48, 0xa8, 4): struct.pack_into('<f', fr, off, rng.uniform(-1, 1) * e)
    af = m.new(fr)
    a = 0 if rng.random() < 0.7 else rf(rng, 1.0)
    run(0x80823e00, [(UC_ARM64_REG_X0, ap), (UC_ARM64_REG_X1, af)], [(UC_ARM64_REG_S0, a)])
    return [ap, af, a]

def case_cpu(rng, m):
    o, _ = occluder(rng, m)
    ao = m.new(o)
    af = m.new(frustum(rng))
    state['ticks'] = [rng.getrandbits(40), rng.getrandbits(40)]
    t = list(state['ticks'])
    run(0x808226e0, [(UC_ARM64_REG_X0, ao), (UC_ARM64_REG_X1, af)])
    return [ao, af, t[0], t[1]]

def case_grid(rng, m):
    cam = camera_params(rng)
    R = rotation(rng, 0.02)
    view = [[R[i][0], R[i][1], R[i][2], rng.uniform(-5, 5)] for i in range(3)]
    o, (W, H, GW, GH) = occluder(rng, m)
    GW, GH = (rng.randint(1, 40), rng.randint(1, 30)) if rng.random() < 0.9 else rng.choice([(0, 4), (3, 0), (1, 1)])
    o[0x4f0:0x5a0] = proj_setup(rng, m, GW, GH)
    ng = max(GW * GH, 1)
    struct.pack_into('<Q', o, 0x650, m.new(bytes(4 * ng)))
    struct.pack_into('<Q', o, 0x658, m.new(bytes(ng)))
    nr = rng.choice([GW * GH, rng.randint(0, GW * GH + 3)])
    struct.pack_into('<I', o, 0x6e8, nr)
    struct.pack_into('<Q', o, 0x6f0, m.new(bytes(0x20 * max(nr, 1))))
    ao = m.new(o)
    d = bytearray(0x37c8)
    struct.pack_into('<H', d, 0x10, rng.getrandbits(16) | (2 if rng.random() < 0.85 else 0))
    gs = bytearray(8 * ng)
    for i in range(ng):
        r = rng.random()
        v = rf(rng, 1.0, 0.3) if r < 0.05 else fbits(rng.uniform(1.0, 1.3)) if r < 0.2 else fbits(rng.uniform(0, 1))
        if rng.random() < 0.2: v ^= 0x80000000
        struct.pack_into('<II', gs, 8 * i, rng.getrandbits(32), v)
    struct.pack_into('<Q', d, 0x2cd8, m.new(gs))
    n, f, fovy, aspect = cam
    struct.pack_into('<3I', d, 0x2ce0, noisy(rng, n), noisy(rng, f), fbits(aspect))
    struct.pack_into('<I', d, 0x2cf0, fbits(math.tan(fovy * 0.5)))
    struct.pack_into('<I', d, 0x2d18, fbits(fovy))
    for r in range(3):
        for k in range(4): struct.pack_into('<I', d, 0x2d20 + 16 * r + 4 * k, noisy(rng, view[r][k], 0.005))
    fr = frustum(rng, cam, view, 0.0)
    d[0x2d80:0x2e00] = fr[0x148:0x1c8]          # the stub's projection and inverse
    d[0x2e00:0x2e60] = fr[0x48:0xa8]            # the stub's corners
    d[0x2f50:0x31c0] = frustum(rng, cam, view if rng.random() < 0.5 else None)
    struct.pack_into('<ii', d, 0x37bc, GW, GH)
    ad = m.new(d)
    state['ticks'] = [rng.getrandbits(40), rng.getrandbits(40)]
    t = list(state['ticks'])
    run(0x80822260, [(UC_ARM64_REG_X0, ad), (UC_ARM64_REG_X1, ao)])
    return [ad, ao, t[0], t[1]]

def case_stage(rng, m):
    vd = bytearray(rng.getrandbits(8) for _ in range(0xd40 + 0x2420))
    fl = rng.getrandbits(32)
    if rng.random() < 0.85: fl = (fl | 1) & ~0x20
    struct.pack_into('<I', vd, 0x608, fl)
    W, H = rng.choice([(rng.randint(1, 48), rng.randint(1, 48)), (0, 3), (3, 0), (1, 1), (-2, 2), (48, 48)])
    while W * H > 0x900: H -= 1
    struct.pack_into('<ii', vd, 0xbc8, W, H)
    nc = max(W * H, 1)
    cells = bytearray(8 * nc)
    for i in range(nc):
        struct.pack_into('<I', cells, 8 * i, rf(rng, 100.0))
        cells[8 * i + 7] = rng.choice([0, 0, 0, 1, 2, 3, 4, rng.getrandbits(8)])
    struct.pack_into('<Q', vd, 0xc70, m.new(cells))
    avd = m.new(vd)
    def setup():
        x29 = SP + 0x200
        uc.reg_write(UC_ARM64_REG_X29, x29)
        uc.mem_write(SP + 0x68, struct.pack('<Q', avd + 0x608))
        uc.mem_write(x29 - 0x58, struct.pack('<Q', avd))
        uc.reg_write(UC_ARM64_REG_S8, fbits(1.0))
    run(0x80099e58, [], until=0x8009a0f0, setup=setup)
    return [avd]

def case_camera(rng, m):
    nb = rng.randint(1, 3)
    cur = rng.randrange(nb)
    vt = bytearray(0x48)
    struct.pack_into('<Q', vt, 0x28, ALIGN_FN)
    struct.pack_into('<Q', vt, 0x40, RESERVE_FN if rng.random() < 0.5 else 0x834bc140)
    avt = m.new(vt)
    off0 = rng.choice([0, 0x10, 0x100, rng.randrange(0, 0x400, 4)])
    ent = m.new(struct.pack('<III', rng.randint(1, 9), off0, rng.getrandbits(16)))
    lay = m.new(struct.pack('<Q', ent))
    dst = m.new(bytes(off0 + 0x1550 + 0x2420))
    d = bytearray(0x2bb0 + 0x90 * nb)
    d[0x13] = cur
    for k in range(nb):
        kb = bytearray(rng.getrandbits(8) for _ in range(0x90))
        struct.pack_into('<QQQQ', kb, 0, avt, rng.getrandbits(64), lay, dst)
        struct.pack_into('<Q', kb, 0x20, rng.getrandbits(rng.choice([16, 32, 64])))
        struct.pack_into('<Q', kb, 0x30, rng.choice([0, rng.getrandbits(48) | 1]))
        struct.pack_into('<I', kb, 0x40, rng.choice([0, 0x2420, 0x4000, rng.getrandbits(32)]))
        struct.pack_into('<H', kb, 0x48, rng.getrandbits(16))
        kb[0x4a] = rng.getrandbits(8)
        d[0x2bb0 + 0x90 * k:0x2bb0 + 0x90 * (k + 1)] = kb
    ad = m.new(d)
    st = m.new(bytes(rng.getrandbits(8) for _ in range(0x2420)))
    al = [rng.choice([0x100, 0x40, 1, 0, 0x1000, rng.getrandbits(32)]) for _ in range(4)]
    fl = rng.getrandbits(32)
    state['script'] = [al[0], al[1], al[2], al[3], fl]
    state['log'] = []
    run(0x80365b70, [(UC_ARM64_REG_X0, ad), (UC_ARM64_REG_X1, st)])
    log = state['log']
    state['log'] = None
    return [ad, st, nb] + al + [fl], log

def case_m23(rng, m):
    """ubo_view_camera_write's member 23 segment: VR (x28) with its block B = VR + 0x3e0 ([sp+0x70]), x11 the
    alignment slot's default (ubo_alignment_get); run to 0x806dd3a8, the next member"""
    vr = bytearray(rng.getrandbits(8) for _ in range(0x480))
    vt = bytearray(0x48)
    struct.pack_into('<Q', vt, 0x28, ALIGN_GET if rng.random() < 0.5 else ALIGN_FN)
    avt = m.new(vt)
    off23 = rng.choice([0, 0x10, 0x200, rng.randrange(0, 0x1000, 4)])
    ents = bytearray(rng.getrandbits(8) for _ in range(12 * 24))
    struct.pack_into('<I', ents, 12 * 23 + 4, off23)
    lay = m.new(struct.pack('<Q', m.new(ents)))
    dst = m.new(bytes(rng.getrandbits(8) for _ in range(off23 + 0x2420 + 0x10)))
    struct.pack_into('<Q', vr, 0x3e0, avt)
    struct.pack_into('<QQ', vr, 0x3f0, lay, dst)
    occ, grid = rng.choice([(0, 0), (1, 0), (0, 1), (1, 1), (1, 1)])
    struct.pack_into('<Q', vr, 0x2d0, rng.getrandbits(48) | 1 if occ else 0)
    struct.pack_into('<Q', vr, 0x2e0, m.new(bytes(rng.getrandbits(8) for _ in range(0x2420))) if grid else 0)
    avr = m.new(vr)
    al = [rng.getrandbits(32) for _ in range(2)]
    state['script'] = list(al)
    state['log'] = []
    def setup(): uc.mem_write(SP + 0x70, struct.pack('<Q', avr + 0x3e0))
    run(0x806dd35c, [(UC_ARM64_REG_X28, avr), (UC_ARM64_REG_X11, ALIGN_GET)], until=0x806dd3a8, setup=setup)
    log = state['log']
    state['log'] = None
    return [avr] + al, log

KINDS = {1: case_proj, 2: case_cpu, 3: case_grid, 4: case_stage, 5: case_camera, 6: case_m23}
KIND_BLOCKS = {1: BLOCKS_PROJ, 2: BLOCKS_CPU, 3: BLOCKS_GRID, 4: BLOCKS_STAGE, 5: BLOCKS_CAMERA, 6: BLOCKS_M23}

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 2000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    hooks()
    cover()
    order = [k for k in KINDS for _ in range(n)]
    rng.shuffle(order)
    out.write(struct.pack('<I', len(order)))
    for kind in order:
        m = Mem()
        r = KINDS[kind](rng, m)
        params, log = (r, []) if kind not in (5, 6) else r
        out.write(struct.pack('<II', kind, len(m.chunks)))
        for a, b in m.chunks: out.write(struct.pack('<QI', a, len(b))); out.write(b)
        out.write(struct.pack('<8Q', *(list(params) + [0] * (8 - len(params)))))
        out.write(struct.pack('<I', len(log))); out.write(struct.pack('<%dQ' % len(log), *log))
        for a, b in m.chunks: out.write(bytes(uc.mem_read(a, len(b))))
    out.close()
    for name, (a, b) in EDGES.items(): print('%-40s %d' % (name, hits[a] - hits[b]), file=sys.stderr)
    for k in KINDS:
        never = [a for a in KIND_BLOCKS[k] if hits[a] == 0]
        print('kind %d: %d blocks, never reached: %s' % (k, len(KIND_BLOCKS[k]), ' '.join('%x' % a for a in never) or '-'),
              file=sys.stderr)

main()
