# Runs f_80291fc0 0x80291fc0 (the active camera alpha renderer, W4) and its draws f_80292ef0 / f_8043f6a0 directly (a3 /
# a4 random) under unicorn on random / edge inputs and writes the cases with the engine's call log for host.cpp. Run as
# the image's code: the three functions, f_8043f950, ubo_object_bind 0x80296c30, ubo_object_bind_uniform 0x8029f590,
# uniform_block_bind 0x8353e5d0, the storage bind 0x834bc160, the alignment getters 0x8002a580 / 0x80365940,
# f_809f0900, f_809f0a20 (pacibsp / autibsp / retab patched). Logging stubs: dta_alloc (returns a block: random, +0x68 =
# -1 so no descriptor registration), the views' vfuncs +0x10 (0x8026fc30, 0x80264bb0), draw_viewport_scissor,
# pass_rt_setup, f_802a2bf0 (a fixed pattern), draw_state_blend, shader_program_bind, shader_program_texture_bind,
# dta_free, the target's end 0x802801f0, f_802aa8f0, draw_set_render_targets, a virtual bind (+0x50), the NVN procs
# through their slots (BindUniformBuffer, BindStorageBuffer, BindVertexAttribState / StreamState, BufferGetAddress
# (returns gaddr(x0)), BindVertexBuffer, DrawElements, DrawElementsInstanced, DispatchCompute, Barrier).
# [[g_84ca2dd8]] is 0 (the inline command-word paths not taken). A coverage count of the four functions to stderr.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/camera_alpha/emu.py <cases.bin> [n] [seed]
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
    struct.pack_into('<I', o, 0x40, rng.choice([0x40, 0x100, 0x90, 0x2000, 0x3c0, rng.getrandbits(32), rng.getrandbits(12)]))
    struct.pack_into('<H', o, 0x48, rng.choice([1, 1, 2, 3, rng.getrandbits(16)]))
    o[0x4a] = rng.choice([0x12, 0x02, 0x23, 0x01, rng.getrandbits(8)])
    struct.pack_into('<Q', o, 0x80, rng.choice([rng.getrandbits(40), rng.getrandbits(64)]))
    struct.pack_into('<I', o, 0x88, rng.choice([0x100, 0x40, 0x10, rng.getrandbits(8) + 1]))
    return o

def program(m, rng):
    """An agl program object's fields (0x170 bytes): +0x14 the lock word 0, +0x48 / +0x50 the uniform entries,
    +0x58 / +0x60 the storage entries (16 bytes apart, the location word first)"""
    p = rbytes(rng, 0x170)
    def words():
        w = bytearray()
        for i in range(6): w += struct.pack('<IIII', location(rng), *[rng.getrandbits(32) for _ in range(3)])
        return m.new(w)
    struct.pack_into('<IIQ', p, 0x48, rng.choice([0, 1, 2, 3, 4, 5, rng.getrandbits(32)]), 0, words())
    struct.pack_into('<IIQ', p, 0x58, rng.choice([0, 1, 2, 3, rng.getrandbits(32)]), 0, words())
    struct.pack_into('<I', p, 0x14, 0)
    return p

def program_set(m, rng):
    """[X+0x80] / [X+0x88]: an object whose +8 is the variation holder {+0x10 variation 0, +0x18 count, +0x20 the
    variations 1.. (0x170 apart)}; returns the holder's address"""
    base = m.new(program(m, rng))
    var = m.alloc(0x170 * 2)
    m.put(var, program(m, rng)); m.put(var + 0x170, program(m, rng))
    s = bytearray(0x28)
    struct.pack_into('<QIIQ', s, 0x10, base, rng.choice([0, 1, 2, 3, rng.getrandbits(32)]), 0, var)
    sa = m.new(s)
    o = bytearray(0x10); struct.pack_into('<Q', o, 8, sa)
    return m.new(o)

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

E0, E1, E2, E3 = 0x80291fc0, 0x80292ef0, 0x8043f6a0, 0x8043f950
RANGES = [(E0, 0x80292ef0), (E1, 0x80293184), (E2, 0x8043f950), (E3, 0x80440eb4)]
patch(RANGES + [(0x80296c30, 0x80297a60), (0x8029f590, 0x8029fff0), (0x8353e5d0, 0x8353e6d0), (0x834bc160, 0x834bc1a0),
                (0x8002a580, 0x8002a590), (0x80365940, 0x80365950), (0x809f0900, 0x809f0b20)])
uc = make_uc()
# log ids (host.cpp's): 1 BindUniformBuffer (cmd, stage, slot, address, size), 2 BindStorageBuffer, 3 BindVertexAttribState
# (cmd, n, state), 4 BindVertexStreamState, 5 BufferGetAddress (buffer), 6 BindVertexBuffer (cmd, i, address, size),
# 7 DrawElements (cmd, primitive, index type, count, address), 8 DrawElementsInstanced (.., base vertex, base instance, n),
# 9 the virtual bind (object, cmd, stage, slot, address, size), 10 dta_alloc (dta, holder, name bytes x2, desc words +8..
# +0x30, w3; +0x34 never written), 11 the colour view's vfunc +0x10 (view - sp), 12 the depth view's, 13
# draw_viewport_scissor (vp - sp, holder, target - sp, target +8 +0xc +0x18 +0x1c words, [target+0x20] - sp,
# [target+0x60] - sp, vp +8..+0x20 words), 14 pass_rt_setup (target - sp, holder, vp - sp, w3, w4, 34 clear words, the
# target and viewport words as 13), 15 f_802a2bf0 (), 16 draw_state_blend (holder, state bytes 0..0x70 as 14
# u64), 17 shader_program_bind (program, holder), 18 DispatchCompute (cmd, w1, w2, w3), 19 dta_free (dta, block),
# 20 Barrier (cmd, w1), 21 the target's end (target - sp, holder), 22 f_802aa8f0 (holder, target - sp, name),
# 23 draw_set_render_targets (target - sp, holder, x2, x3), 24 shader_program_texture_bind (program, holder, w2, the
# texture (- sp when on the stack), [texture])
PROCS = {1: 0x84cadb38, 2: 0x84cadb40, 3: 0x84cad9b0, 4: 0x84cad9b8, 5: 0x84ca9c40, 6: 0x84cad9d8, 7: 0x84ca9c50, 8: 0x84ca9c48,
         18: 0x84cad910, 20: 0x84cadaa8}
for k, slot in PROCS.items(): uc.mem_write(img64(slot), struct.pack('<Q', stub(k)))
uc.mem_write(0x84d67c78, struct.pack('<Q', stub(1)))
uc.mem_write(0x84d67ca0, struct.pack('<Q', stub(2)))
G_INLINE = img64(0x84ca2dd8)
G_DTA = img64(0x84ca9c68)
G_MODE = img64(0x84cb4c38)
G_VA = img64(0x84ca9c38)
G_PS = img64(0x84ca9c30)
G_2D60 = img64(0x84ca2d60)
FUNCS = {0x8005ed00: 10, 0x8026fc30: 11, 0x80264bb0: 12, 0x802a46e0: 13, 0x8028f500: 14, 0x802a2bf0: 15, 0x802a2fc0: 16,
         0x802a1760: 17, 0x802737a0: 19, 0x802801f0: 21, 0x802aa8f0: 22, 0x80265760: 23, 0x802a67c0: 24,
         0x80654d70: 99, 0x80e5a5c0: 99, 0x8006d8a0: 99, 0x8025dae0: 99}

class Case:
    log, entry_sp, blocks, kind = [], 0, [], 0

def rd(a, n): return bytes(uc.mem_read(a, n))
def q(a): return struct.unpack('<Q', rd(a, 8))[0]
def w(a): return struct.unpack('<I', rd(a, 4))[0]
def X(i): return uc.reg_read(XR[i])
def rel(a): return (a - Case.entry_sp) & M64
def tvp(t, v):
    return [w(t + 8), w(t + 0xc), w(t + 0x18), w(t + 0x1c), rel(q(t + 0x20)), rel(q(t + 0x60))] + \
           [w(v + o) for o in range(8, 0x24, 4)]
def on_stack(a): return STK <= a < STK + 0x100000

def on_code(uc, a, sz, ud):
    k = FUNCS.get(a)
    if k is None: k = (a - STUBS) // 16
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
        name = bytearray(rd(q(d), 16).split(b'\0')[0]) + bytes(16)
        vals = [X(0), X(1)] + list(struct.unpack('<2Q', bytes(name[:16]))) + list(struct.unpack('<11I', rd(d + 8, 44))) + \
               [X(3) & 0xffffffff]
        ret = Case.blocks.pop(0)
    elif k in (11, 12): vals = [rel(X(0))]
    elif k == 13: vals = [rel(X(0)), X(1), rel(X(2))] + tvp(X(2), X(0))
    elif k == 14:
        vals = [rel(X(0)), X(1), rel(X(2)), X(3) & 0xffffffff, X(4) & 0xffffffff] + \
               list(struct.unpack('<34I', rd(X(5), 0x88))) + tvp(X(0), X(2))
    elif k == 15: vals = []; uc.mem_write(X(0), STATE_PATTERN)
    elif k == 16: vals = [X(1)] + list(struct.unpack('<14Q', rd(X(0), 0x70)))
    elif k == 17: vals = [X(0), X(1)]
    elif k == 18: vals = [X(0), X(1) & 0xffffffff, X(2) & 0xffffffff, X(3) & 0xffffffff]
    elif k == 19: vals = [X(0), X(1)]
    elif k == 20: vals = [X(0), X(1) & 0xffffffff]
    elif k == 21: vals = [rel(X(0)), X(1)]
    elif k == 22: vals = [X(0), rel(X(1)), X(2)]
    elif k == 23: vals = [rel(X(0)), X(1), X(2), X(3)]
    elif k == 24: vals = [X(0), X(1), X(2) & 0xffffffff, rel(X(3)) if on_stack(X(3)) else X(3), q(X(3))]
    else: raise Exception('unexpected call %x' % a)
    Case.log.append((k, vals))
    if ret is not None: uc.reg_write(XR[0], ret)
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
uc.hook_add(UC_HOOK_CODE, on_code, begin=STUBS, end=STUBS + 0xffff)
for a in FUNCS: uc.hook_add(UC_HOOK_CODE, on_code, begin=a, end=a)
cov = Cov(uc, RANGES)

ARRAYS = (0x1e8, 0x5a8, 0x968, 0x3c8)
MESHES = (0x760, 0x7c8, 0x2490, 0x25c8, 0x1850, 0x18b8, 0x2f40, 0x3078)

def make(rng, m, kind):
    vt = vtables(m, stub(9))
    x = rbytes(rng, 0x128)
    xa = m.alloc(0x128)
    struct.pack_into('<I', x, 0x28, rng.choice([2, 2, 2, 0, 3, rng.getrandbits(32)]))
    views = rng.choice([1, 1, 2, 3, 0, rng.getrandbits(32)])
    view = rng.choice([0, 0, 1, 2, 3, rng.getrandbits(32)])
    if view < views and view > 7: view = rng.randint(0, 7)      # the element read: view < views ? view : 0
    nv = (view + 1) if view < views else 1
    struct.pack_into('<I', x, 0x30, views)
    va = m.alloc(0xa0 * nv)
    for i in range(nv):
        e = rbytes(rng, 0xa0)
        e[0x10:0xa0] = uobj(rng, vt)
        def dim(): return rng.choice([4, 80, 45, 0, 1, rng.getrandbits(16), rng.getrandbits(32)])
        struct.pack_into('<II', e, 0x98, dim(), dim())
        m.put(va + 0xa0 * i, e)
    struct.pack_into('<Q', x, 0x38, va)
    struct.pack_into('<Q', x, 0x80, program_set(m, rng))
    struct.pack_into('<Q', x, 0x88, program_set(m, rng))
    def items(off):
        n = rng.choice([0, 1, 1, 2, 3, 4])
        if rng.random() < 0.05: n = 0
        arr = m.alloc(8 * max(n, 1))
        ptrs = []
        for i in range(n):
            it = rbytes(rng, 0xb0)
            struct.pack_into('<I', it, 8, rng.choice([0, 0, 1, rng.getrandbits(32)]))
            struct.pack_into('<I', it, 0xc, rng.choice([0, 1, 2, 3, 3, 0, 4, rng.getrandbits(32)]))
            it[0x10:0xa0] = uobj(rng, vt)
            ptrs.append(m.new(it))
        m.put(arr, b''.join(struct.pack('<Q', p) for p in ptrs) or bytes(8))
        struct.pack_into('<IIQ', x, off, n, rng.getrandbits(32), arr)
    items(0x58)
    items(0x68)
    x[0x90:0x120] = uobj(rng, vt)
    m.put(xa, x)
    # VA: the four vertex arrays' buffers; PS: the meshes
    vab = bytearray(0xb00)
    for a in ARRAYS:
        nb = rng.choice([0, 1, 1, 2, 3])
        arr = m.alloc(8 * max(nb, 1))
        bufs = []
        for i in range(nb):
            if rng.random() < 0.2: bufs.append(0); continue
            b = bytearray(0x128); struct.pack_into('<I', b, 0x120, rng.getrandbits(32)); bufs.append(m.new(b))
        m.put(arr, b''.join(struct.pack('<Q', b) for b in bufs) or bytes(8))
        struct.pack_into('<iiQ', vab, a + 0x108, nb, 0, arr)
    vaa = m.new(vab)
    uc.mem_write(G_VA, struct.pack('<Q', vaa))
    ps = bytearray(0x3100)
    for o in MESHES:
        struct.pack_into('<II', ps, o + 8, rng.choice([0, 1, 2, rng.getrandbits(32)]), rng.choice([4, 1, rng.getrandbits(32)]))
        struct.pack_into('<I', ps, o + 0x30, rng.choice([0, 36, 48, 6, rng.getrandbits(32)]))
    psa = m.new(ps)
    uc.mem_write(G_PS, struct.pack('<Q', psa))
    # the globals, the holder
    mode = rng.choice([0, 0, 1, 2, 3, 4, 5, 6, 7, rng.getrandbits(32), 0xffffffff])
    uc.mem_write(G_MODE, struct.pack('<I', mode))
    dta = rng.getrandbits(64)
    uc.mem_write(G_DTA, struct.pack('<Q', dta))
    uc.mem_write(G_INLINE, bytes(4))
    gfx = bytearray(0xa00)
    flags = rng.getrandbits(32)
    struct.pack_into('<I', gfx, 0x9cc, flags)
    uc.mem_write(G_2D60, struct.pack('<Q', m.new(gfx)))
    cmd = m.new(rbytes(rng, 0x20))
    hold = rbytes(rng, 0x170)
    struct.pack_into('<Q', hold, 0xd8, cmd)
    ha = m.new(hold)
    # the target blocks dta_alloc returns: +0x40 width, +0x42 height, +0x4a target, +0x68 -1
    blocks = []
    for i in range(2):
        b = rbytes(rng, 0xc0)
        def u16(): return rng.choice([80, 45, 4, 0, 1, 2, rng.getrandbits(16)])
        struct.pack_into('<HH', b, 0x40, u16(), u16())
        struct.pack_into('<H', b, 0x4a, rng.choice([3, 3, 1, 5, 0, rng.getrandbits(16)]))
        struct.pack_into('<i', b, 0x68, -1)
        blocks.append(m.new(b))
    a = rng.getrandbits(32)
    tex = 0
    if kind == 2 and rng.random() < 0.7: tex = m.new(rbytes(rng, 0x20))
    return [kind, xa, ha, view, a, tex, vaa, psa, mode, dta, flags, blocks[0], blocks[1]], blocks

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 20000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    zero = bytes(DSIZE)
    out.write(struct.pack('<I', n))
    for i in range(n):
        uc.mem_write(DATA, zero)
        m = Mem(uc)
        Case.log = []
        kind = rng.choice([0, 0, 0, 0, 1, 2])
        params, blocks = make(rng, m, kind)
        Case.blocks = list(blocks)
        Case.kind = kind
        for r in range(8): uc.reg_write(XR[r], rng.getrandbits(64))
        _, xa, ha, view, a, tex = params[:6]
        uc.reg_write(XR[0], xa); uc.reg_write(XR[1], ha); uc.reg_write(XR[2], view)
        if kind == 1: uc.reg_write(XR[3], a)
        if kind == 2: uc.reg_write(XR[3], tex); uc.reg_write(XR[4], a)
        Case.entry_sp = SP
        uc.reg_write(UC_ARM64_REG_SP, SP)
        uc.reg_write(UC_ARM64_REG_X30, STOP)
        try:
            uc.emu_start((E0, E1, E2)[kind], STOP, count=5000000)
        except UcError as e:
            raise Exception('case %d kind %d: %s at %x' % (i, kind, e, uc.reg_read(UC_ARM64_REG_PC)))
        assert uc.reg_read(UC_ARM64_REG_PC) == STOP, hex(uc.reg_read(UC_ARM64_REG_PC))
        write_case(out, m, params, Case.log)
    out.close()
    cov.report()

main()
