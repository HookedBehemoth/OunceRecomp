# Runs pass_occlusion_depth 0x802ad740 under unicorn on random / edge inputs and writes the cases with the engine's call
# log for host.cpp. Run as the image's code: the function, depth_grid_pass_bind 0x8067e350, ubo_object_bind 0x80296c30,
# uniform_block_bind 0x8353e5d0, the storage bind 0x834bc160, the alignment getters 0x8002a580 / 0x80365940 (pacibsp /
# autibsp / retab patched). Logging stubs: dta_alloc, f_80264e70 (fills the depth view's fields the pass reads and +0x70
# = -1: no view release), f_809ec680, draw_viewport_scissor, pass_rt_setup, f_802a2bf0 (a fixed pattern), draw_state_blend,
# shader_program_bind, dta_free, the callback (vtable slot 0), a virtual bind (+0x50) of two object classes, the NVN
# procs through their slots (BindUniformBuffer, BindStorageBuffer, BindVertexAttribState / StreamState, BufferGetAddress
# (returns gaddr(x0)), BindVertexBuffer, DrawElements, DrawElementsInstanced). [[g_84ca2dd8]] is 0 (the inline
# command-word paths, the hooks' business, not taken); the holder's target stack (+0x118) is empty (pass_set_rt_b not
# reached). A coverage count of 0x802ad740..0x802adf18 to stderr.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/occlusion_depth/emu.py <cases.bin> [n] [seed]
# File: u32 n, then per case: u32 chunk count, chunks (u64 address, u32 length, bytes) of the data region (applied in
# order; zero elsewhere), u32 k, u64 params[k], u32 log length, log (u32 id, u32 value count, u64 values).
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
img = bytearray(open(IMG, 'rb').read())
def patch(ranges):
    for lo, hi in ranges:
        for a in range(lo, hi, 4):
            w = struct.unpack_from('<I', img, a - B)[0]
            if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)   # pacibsp / autibsp
            if w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)                  # retab -> ret
def img64(a): return struct.unpack_from('<Q', img, a - B)[0]
DATA, DSIZE = 0x10000000, 0x80000           # host.cpp maps the same region
STUBS = 0x30000000
STK, STOP = 0x20000000, 0x20100000
SP = STK + 0x80000
XR = [getattr(sys.modules['unicorn.arm64_const'], 'UC_ARM64_REG_X%d' % i) for i in range(31)]
def stub(k): return STUBS + 16 * k
M64 = (1 << 64) - 1
def gaddr(x): return ((x * 0x9E3779B97F4A7C15) ^ (x >> 7) ^ 0x5bd1e995) & M64   # the stub nvnBufferGetAddress
STATE_PATTERN = bytes((i * 37 + 11) & 0xff for i in range(0x70))                   # the stub f_802a2bf0's state

def make_uc():
    uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
    uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
    uc.mem_write(B, bytes(img))
    uc.mem_map(DATA, DSIZE)
    uc.mem_map(STUBS, 0x10000)
    uc.mem_write(STUBS, struct.pack('<I', 0xd65f03c0) * 0x4000)
    uc.mem_map(STK, 0x100000)
    uc.mem_map(STOP, 0x1000)
    return uc

class Mem:
    def __init__(self, uc): self.uc, self.chunks, self.top = uc, [], DATA
    def alloc(self, n, align=16):
        self.top = (self.top + align - 1) & ~(align - 1)
        a = self.top
        self.top += n
        assert self.top <= DATA + DSIZE
        return a
    def put(self, a, b):
        b = bytes(b)
        self.uc.mem_write(a, b)
        self.chunks.append((a, b))
    def new(self, b, align=16):
        a = self.alloc(len(b), align)
        self.put(a, b)
        return a

def rbytes(rng, n): return bytearray(rng.getrandbits(8) for _ in range(n))

def location(rng):
    r = rng.random()
    if r < 0.1: return 0xffffffff
    mode = rng.choice([0xff, 0xfe, 0xfb, 0xfd, 0xfc, 0xff, 0xfe, rng.getrandbits(8)])
    def sl(): return rng.choice([0xff, rng.randint(0, 15), rng.randint(0, 15), rng.getrandbits(8)])
    return sl() | sl() << 8 | sl() << 16 | mode << 24

def vtables(m, vbind):
    """agl::UniformBlock's slots, ShaderStorageBlock's, and two with a virtual bind (+0x50 the stub vbind)"""
    out = []
    for align, bind in ((0x8002a580, 0x8353e5d0), (0x80365940, 0x834bc160), (0x8002a580, vbind), (0x80365940, vbind)):
        v = bytearray(0x60)
        struct.pack_into('<Q', v, 0x28, align)
        struct.pack_into('<Q', v, 0x50, bind)
        out.append(m.new(v))
    return out

def uobj(rng, vt):
    o = rbytes(rng, 0x90)
    struct.pack_into('<Q', o, 0, rng.choice(vt))
    struct.pack_into('<I', o, 0x40, rng.choice([0x40, 0x100, 0x3970, 0x5b40, 0x3c0, rng.getrandbits(32), rng.getrandbits(12)]))
    struct.pack_into('<H', o, 0x48, rng.choice([1, 1, 2, 3, rng.getrandbits(16)]))
    o[0x4a] = rng.choice([0x12, 0x02, 0x23, 0x01, rng.getrandbits(8)])
    struct.pack_into('<Q', o, 0x80, rng.choice([rng.getrandbits(40), rng.getrandbits(64)]))
    struct.pack_into('<I', o, 0x88, rng.choice([0x100, 0x40, 0x10, rng.getrandbits(8) + 1]))
    return o

def program(m, rng):
    """An agl program object's fields (0x170 bytes): +0x14 the lock word 0, +0x48 / +0x50 the uniform entries,
    +0x58 / +0x60 the storage entries (16 bytes apart, the location word first)"""
    p = rbytes(rng, 0x170)
    struct.pack_into('<I', p, 0x14, 0)
    def words():
        w = bytearray()
        for i in range(6): w += struct.pack('<IIII', location(rng), *[rng.getrandbits(32) for _ in range(3)])
        return m.new(w)
    struct.pack_into('<IIQ', p, 0x48, rng.choice([0, 1, 2, 3, 4, 5, rng.getrandbits(32)]), 0, words())
    struct.pack_into('<IIQ', p, 0x58, rng.choice([0, 1, 2, 3, rng.getrandbits(32)]), 0, words())
    struct.pack_into('<I', p, 0x14, 0)
    return p

class Cov:
    def __init__(self, uc, ranges):
        self.ranges, self.seen = ranges, set()
        for lo, hi in ranges: uc.hook_add(UC_HOOK_BLOCK, self.on_block, begin=lo, end=hi - 1)
    def on_block(self, uc, a, size, ud):
        for x in range(a, a + size, 4): self.seen.add(x)
    def report(self):
        allx = [a for lo, hi in self.ranges for a in range(lo, hi, 4)]
        miss = [a for a in allx if a not in self.seen]
        print('coverage: %d / %d' % (len(allx) - len(miss), len(allx)), file=sys.stderr)
        runs, start, prev = [], None, None
        for a in miss:
            if start is None: start = prev = a
            elif a == prev + 4: prev = a
            else: runs.append((start, prev)); start = prev = a
        if start is not None: runs.append((start, prev))
        print('unreached: ' + ' '.join('%x..%x' % r if r[0] != r[1] else '%x' % r[0] for r in runs), file=sys.stderr)

def write_case(out, m, params, log):
    out.write(struct.pack('<I', len(m.chunks)))
    for a, b in m.chunks: out.write(struct.pack('<QI', a, len(b))); out.write(b)
    out.write(struct.pack('<I', len(params)) + b''.join(struct.pack('<Q', p & M64) for p in params))
    lg = b''
    for k, vals in log: lg += struct.pack('<II', k, len(vals)) + b''.join(struct.pack('<Q', v & M64) for v in vals)
    out.write(struct.pack('<I', len(lg)) + lg)

LO, HI = 0x802ad740, 0x802adf18
patch(((LO, HI), (0x8067e350, 0x8067fe1c), (0x80296c30, 0x80297a60), (0x8353e5d0, 0x8353e6d0), (0x834bc160, 0x834bc1a0),
       (0x8002a580, 0x8002a590), (0x80365940, 0x80365950)))
uc = make_uc()
# log ids (host.cpp's): 1 BindUniformBuffer (cmd, stage, slot, address, size), 2 BindStorageBuffer, 3 BindVertexAttribState
# (cmd, n, state), 4 BindVertexStreamState, 5 BufferGetAddress (buffer), 6 BindVertexBuffer (cmd, i, address, size),
# 7 DrawElements (cmd, primitive, index type, count, address), 8 DrawElementsInstanced (.., base vertex, base instance, n),
# 9 the virtual bind (object, cmd, stage, slot, address, size), 10 dta_alloc (dta, holder, name bytes x6, desc words +8..
# +0x34, w3; the word +0x34 the engine never writes: 0x802ad798, 0x802ade40 store +0x30 only), 11 f_80264e70 (view - sp, block, w2, w3), 12 f_809ec680 (likewise), 13 draw_viewport_scissor (vp - sp,
# holder, target - sp, target +8 +0xc +0x18 +0x1c words, [target+0x20] != 0, [target+0x60] - sp, vp +8..+0x20 words),
# 14 pass_rt_setup (target - sp, holder, vp - sp, w3, w4, 34 clear words, the target and viewport words as 13),
# 15 f_802a2bf0 (), 16 draw_state_blend (holder, state bytes 0..0x70 as 14 u64), 17 shader_program_bind (program,
# holder), 18 the callback (object, holder, DBX, x3, colour byte), 19 dta_free (dta, block)
PROCS = {1: 0x84cadb38, 2: 0x84cadb40, 3: 0x84cad9b0, 4: 0x84cad9b8, 5: 0x84ca9c40, 6: 0x84cad9d8, 7: 0x84ca9c50, 8: 0x84ca9c48}
for k, slot in PROCS.items(): uc.mem_write(img64(slot), struct.pack('<Q', stub(k)))
uc.mem_write(0x84d67c78, struct.pack('<Q', stub(1)))
uc.mem_write(0x84d67ca0, struct.pack('<Q', stub(2)))
G_INLINE = img64(0x84ca2dd8)
G_SYS = img64(0x84caa4a8)        # 0x84ea1dc0
G_DTA = img64(0x84ca9c68)
G_MODE = img64(0x84cb4c38)
G_QUAD = img64(0x84ca9c38)
G_MESH = img64(0x84ca9c30)
FUNCS = {0x8005ed00: 10, 0x80264e70: 11, 0x809ec680: 12, 0x802a46e0: 13, 0x8028f500: 14, 0x802a2bf0: 15, 0x802a2fc0: 16,
         0x802a1760: 17, 0x802737a0: 19, 0x8025dae0: 20, 0x80654d70: 20, 0x80e5a5c0: 20, 0x8006d8a0: 20}

class Case:
    log, entry_sp, fields, blocks = [], 0, None, []

def rd(a, n): return bytes(uc.mem_read(a, n))
def q(a): return struct.unpack('<Q', rd(a, 8))[0]
def w(a): return struct.unpack('<I', rd(a, 4))[0]
def X(i): return uc.reg_read(XR[i])
def tvp(t, v):
    return [w(t + 8), w(t + 0xc), w(t + 0x18), w(t + 0x1c), int(q(t + 0x20) != 0), (q(t + 0x60) - Case.entry_sp) & M64] + \
           [w(v + o) for o in range(8, 0x24, 4)]

def on_code(uc, a, sz, ud):
    k = FUNCS.get(a)
    if k is None: k = (a - STUBS) // 16
    sp = Case.entry_sp
    ret = None
    if k in (1, 2): vals = [X(0), X(1) & 0xffffffff, X(2) & 0xffffffff, X(3), X(4)]
    elif k in (3, 4): vals = [X(0), X(1) & 0xffffffff, X(2)]
    elif k == 5: vals = [X(0)]; ret = gaddr(X(0))
    elif k == 6: vals = [X(0), X(1) & 0xffffffff, X(2), X(3)]
    elif k == 7: vals = [X(0)] + [X(i) & 0xffffffff for i in (1, 2, 3)] + [X(4)]
    elif k == 8: vals = [X(0)] + [X(i) & 0xffffffff for i in (1, 2, 3)] + [X(4)] + [X(i) & 0xffffffff for i in (5, 6, 7)]
    elif k == 9: vals = [X(0), X(1), X(2) & 0xffffffff, X(3) & 0xffffffff, X(4), X(5)]
    elif k == 10:
        d = X(2)
        name = bytearray(rd(q(d), 48).split(b'\0')[0]) + bytes(48)
        vals = [X(0), X(1)] + list(struct.unpack('<6Q', bytes(name[:48]))) + list(struct.unpack('<6I', rd(d + 8, 24))) + \
               list(struct.unpack('<5I', rd(d + 0x20, 20))) + [X(3) & 0xffffffff]   # +0x34 never written (0x802ad798 / 0x802ade40: the word at +0x30 only)
        ret = Case.blocks.pop(0)
    elif k == 11:
        vals = [(X(0) - sp) & M64, X(1), X(2) & 0xffffffff, X(3) & 0xffffffff]
        wd, ht, tg, lv = Case.fields
        v = X(0)
        uc.mem_write(v + 0x48, struct.pack('<HH', wd, ht))
        uc.mem_write(v + 0x52, struct.pack('<H', tg))
        uc.mem_write(v + 0xde, bytes([lv]))
        uc.mem_write(v + 0x70, struct.pack('<I', 0xffffffff))
    elif k == 12: vals = [(X(0) - sp) & M64, X(1), X(2) & 0xffffffff, X(3) & 0xffffffff]
    elif k == 13: vals = [(X(0) - sp) & M64, X(1), (X(2) - sp) & M64] + tvp(X(2), X(0))
    elif k == 14:
        vals = [(X(0) - sp) & M64, X(1), (X(2) - sp) & M64, X(3) & 0xffffffff, X(4) & 0xffffffff] + \
               list(struct.unpack('<34I', rd(X(5), 0x88))) + tvp(X(0), X(2))
    elif k == 15: vals = []; uc.mem_write(X(0), STATE_PATTERN)
    elif k == 16: vals = [X(1)] + list(struct.unpack('<14Q', rd(X(0), 0x70)))
    elif k == 17: vals = [X(0), X(1)]
    elif k == 18:
        r = X(1)
        vals = [X(0), q(r), q(r + 8), q(r + 0x10), rd(r + 0x18, 1)[0]]
    elif k == 19: vals = [X(0), X(1)]
    else: raise Exception('unexpected call %x' % a)
    Case.log.append((k, vals))
    if ret is not None: uc.reg_write(XR[0], ret)
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
uc.hook_add(UC_HOOK_CODE, on_code, begin=STUBS, end=STUBS + 0xffff)
for a in FUNCS: uc.hook_add(UC_HOOK_CODE, on_code, begin=a, end=a)
cov = Cov(uc, [(LO, HI)])

def make(rng, m):
    vt = vtables(m, stub(9))
    # the program 242 and its chain [[[[[g_84caa4a8]+0x10]+0x790]+8]+0x10]
    pa = m.new(program(m, rng))
    s = bytearray(0x28); struct.pack_into('<Q', s, 0x10, pa); sa = m.new(s)
    x = bytearray(0x10); struct.pack_into('<Q', x, 8, sa); xa = m.new(x)
    t = bytearray(0x798); struct.pack_into('<Q', t, 0x790, xa); ta = m.new(t)
    g = bytearray(0x18); struct.pack_into('<Q', g, 0x10, ta); ga = m.new(g)
    uc.mem_write(G_SYS, struct.pack('<Q', ga))
    # DBX
    slot = rng.choice([0, 1, 0, 1, 2, rng.randint(0, 40), rng.getrandbits(8)])
    dbx = m.alloc(max(0x37d0, 0x2bb0 + 0x90 * (slot + 1)))
    head = rbytes(rng, 0x20)
    head[0xd] = (head[0xd] & ~0x40) | (0x40 if rng.random() < 0.5 else 0)
    f10 = rng.getrandbits(16)
    f10 = (f10 & ~2) | (2 if rng.random() < 0.75 else 0)
    struct.pack_into('<H', head, 0x10, f10)
    head[0x14] = slot
    m.put(dbx, head)
    for off in (0x2a98, 0x2b20, 0x2bb0 + 0x90 * slot): m.put(dbx + off, uobj(rng, vt))
    def grid(): return rng.choice([32, 18, 1, 0, 2, rng.getrandbits(8), rng.getrandbits(32)])
    gx, gy = grid(), grid()
    if rng.random() < 0.3: gx, gy = 32, 18
    m.put(dbx + 0x37bc, struct.pack('<II', gx, gy))
    # the quad geometry and mesh
    gq = bytearray(0x200)
    nb = rng.choice([0, 1, 2, 3])
    arr = m.alloc(8 * max(nb, 1))
    bufs = []
    for i in range(nb):
        if rng.random() < 0.2: bufs.append(0); continue
        b = bytearray(0x128); struct.pack_into('<I', b, 0x120, rng.getrandbits(32)); bufs.append(m.new(b))
    m.put(arr, b''.join(struct.pack('<Q', b) for b in bufs) or bytes(8))
    struct.pack_into('<iiQ', gq, 0x110, nb, 0, arr)
    uc.mem_write(G_QUAD, struct.pack('<Q', m.new(gq)))
    mesh = rbytes(rng, 0x7a0)
    struct.pack_into('<I', mesh, 0x790, rng.choice([0, 6, 6, 4, rng.getrandbits(32)]))
    ma = m.new(mesh)
    uc.mem_write(G_MESH, struct.pack('<Q', ma))
    # the globals, the holder, the callback
    mode = rng.choice([0, 0, 1, 2, 3, 4, 5, 6, 7, rng.getrandbits(32), 0xffffffff])
    uc.mem_write(G_MODE, struct.pack('<I', mode))
    dta = rng.getrandbits(64)
    uc.mem_write(G_DTA, struct.pack('<Q', dta))
    uc.mem_write(G_INLINE, bytes(4))
    cmd = m.new(rbytes(rng, 0x20))
    hold = rbytes(rng, 0x170)
    struct.pack_into('<Q', hold, 0xd8, cmd)
    struct.pack_into('<I', hold, 0x118, 0)
    ha = m.new(hold)
    cvt = m.new(struct.pack('<Q', stub(18)))
    cb = m.new(struct.pack('<QQ', cvt, 0))
    x3 = rng.getrandbits(64)
    def u16(): return rng.choice([256, 2048, 144, 0, 1, 2, rng.getrandbits(16), rng.getrandbits(16)])
    fields = (u16(), u16(), rng.choice([3, 3, 1, 2, 0, rng.getrandbits(16)]), rng.choice([0, 0, 1, 2, 3, 15, 16, 31, 32, 33, rng.getrandbits(8)]))
    blocks = [rng.getrandbits(64) | 1, rng.getrandbits(64) | 1 if rng.random() < 0.85 else 0]
    return [dbx, ha, cb, x3, pa, ma, 0, mode, dta, blocks[0], blocks[1], fields[0] | fields[1] << 16 | fields[2] << 32 | fields[3] << 48], fields, blocks

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 20000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    zero = bytes(DSIZE)
    out.write(struct.pack('<I', n))
    colour = 0
    for i in range(n):
        uc.mem_write(DATA, zero)
        m = Mem(uc)
        Case.log = []
        params, Case.fields, blocks = make(rng, m)
        Case.blocks = list(blocks)
        params[6] = struct.unpack('<Q', bytes(uc.mem_read(G_QUAD, 8)))[0]
        for r in range(8): uc.reg_write(XR[r], rng.getrandbits(64))
        uc.reg_write(XR[0], params[0]); uc.reg_write(XR[1], params[1]); uc.reg_write(XR[2], params[2]); uc.reg_write(XR[3], params[3])
        Case.entry_sp = SP
        uc.reg_write(UC_ARM64_REG_SP, SP)
        uc.reg_write(UC_ARM64_REG_X30, STOP)
        uc.emu_start(LO, STOP, count=2000000)
        assert uc.reg_read(UC_ARM64_REG_PC) == STOP, hex(uc.reg_read(UC_ARM64_REG_PC))
        uc.ctl_remove_cache(LO, HI)
        write_case(out, m, params, Case.log)
    out.close()
    cov.report()

main()
