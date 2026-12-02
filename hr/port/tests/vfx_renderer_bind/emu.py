# Runs the engine's particle resource bind vfx_particle_renderer_draw 0x812902e0 (res, cmd, r, ri) under unicorn on
# random / edge inputs, with everything below it from the image down to the NVN procs: vfx_renderer_program_bind /
# vfx_render_state_bind and the getters 0x802fd360..0x802fd730, the renderer slots +0x518 / +0x530 (f_81252c80,
# f_81252e20), f_812ac800 and the program-bind walker f_812ad9e0 (foreign and gsys callback objects), the binds
# 0x81256a40..0x81257044 with vfx_view_block_upload 0x8124dcc0, the emitter buffer binds 0x8002ceb0..0x8002d4b0, the
# ring / emitter buffer binds 0x812bcce0..0x812bcfd0, gfx_bind_program / _polygon_state / _storage, gfx_bind_blend_state,
# gfx_bind_depth_state, vbuf_dynamic_map, draw_texture_handle, gfx_bind_vertex_state / _buffer, the mesh's +0x78
# f_812aaa90, the stage converters and gfx_buffer_map / gfx_buffer_flush_cached. pacibsp / autibsp / retab are patched
# (whole image) to nop / nop / ret; libc_memcpy is done in Python.
# Logging stubs (each result and each mutation from the case's script, in call order; host.cpp's stubs do the same):
# every NVN proc (the pfn variables point at the stubs), the sub-modules' +0x358 / +0x370, the foreign callback
# objects' +0x120 / +0x128, the system's texture callbacks [sys+0x950] / [+0x958] and a non-mesh primitive's +0x78.
# The module / callback / texture-handle stubs may rewrite a word of the render info's head, bind cache, pass words,
# the view hash or a texture list entry, or swap [ri+0x38] between the case's two systems, so every re-read is
# observable.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/vfx_renderer_bind/emu.py <cases.bin> [n] [seed] [libs]
# The fourth argument 'libs' writes the cases for host_libs.cpp: the same runs, but a non-mesh primitive's +0x78 is
# logged without the mesh info block its x3 points at (libs' nn::vfx::Primitive::BindVertexBuffer has no such
# argument).
# Case: u32 chunk count, chunks (u64 address, u32 length, bytes) of the data region DATA (zero elsewhere),
# u64 params[9] (res, cmd, r, ri, prim mesh, prim other, sysA, sysB, the map address), u32 mutable count, u64 mutable addresses,
# u32 script length, u32 script[], u32 log length, log (u32 id, u32 nargs, u64 args[], u32 blob length, blob).
import random, struct, sys
import numpy as np
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
raw = np.frombuffer(open(IMG, 'rb').read(), dtype='<u4').copy()
raw[(raw == 0xd503237f) | (raw == 0xd50323ff)] = 0xd503201f      # pacibsp / autibsp -> nop
raw[raw == 0xd65f0fff] = 0xd65f03c0                               # retab -> ret
img = raw.tobytes()
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, img)
DATA, DSIZE = 0x10000000, 0x100000          # host.cpp maps the same addresses
STK, STOP, STUB = 0x20000000, 0x20100000, 0x30000000
uc.mem_map(DATA, DSIZE)
uc.mem_map(STK, 0x100000)
uc.mem_map(STOP, 0x1000)
uc.mem_map(STUB, 0x4000)
SP = STK + 0x80000
def q_img(a): return struct.unpack_from('<Q', img, a - B)[0]

VT_PARTICLE, VT_MESH, VT_GSYS = 0x84895c20, 0x848989f8, 0x84b3ffb8
assert q_img(VT_PARTICLE + 0x518) == 0x81252c80 and q_img(VT_PARTICLE + 0x530) == 0x81252e20
assert q_img(0x84895858 + 0x358) == 0x812902e0 and q_img(VT_MESH + 0x78) == 0x812aaa90

# event ids (host.cpp uses the same)
(E_PROGRAM, E_UBO, E_SSBO, E_BLEND, E_CHANNEL, E_COLOR, E_BLEND_COLOR, E_DS, E_SVMASK, E_SMASK, E_SREF, E_DBOUNDS,
 E_POLY, E_OFFSET, E_MS, E_SAMPLE, E_DCLAMP, E_DISCARD, E_CONSERV, E_HANDLE, E_TEXTURE, E_ATTRIB, E_STREAM, E_VBUF,
 E_MAP, E_FLUSH, E_M358, E_CB120, E_CB128, E_TEXCB, E_PRIM78, E_M370, E_FINAL) = range(1, 34)

# the NVN procs: GOT slot 0x84cad000 + off -> its pfn variable; the direct ones by their variable
GOT = {0x9c8: E_PROGRAM, 0xb38: E_UBO, 0xb40: E_SSBO, 0x970: E_BLEND, 0x1c0: E_CHANNEL, 0x978: E_COLOR,
       0x980: E_BLEND_COLOR, 0x988: E_DS, 0x990: E_SVMASK, 0x998: E_SMASK, 0x9a0: E_SREF, 0x9a8: E_DBOUNDS,
       0x1e8: E_POLY, 0x1f0: E_OFFSET, 0x950: E_MS, 0x958: E_SAMPLE, 0xb50: E_TEXTURE, 0x9b0: E_ATTRIB,
       0x9b8: E_STREAM, 0x9d8: E_VBUF, 0x830: E_MAP, 0x838: E_FLUSH}
DIRECT = {0x84d67ed8: E_DCLAMP, 0x84d67ed0: E_DISCARD, 0x84d67ee0: E_CONSERV, 0x84d66f50: E_HANDLE}
NVN_STUB = STUB + 0x1000                    # + 8 * event id
OBJ_STUB = STUB                             # + vtable slot
TEXCB_A, TEXCB_B = STUB + 0x2000, STUB + 0x2008
for off, e in GOT.items(): uc.mem_write(q_img(0x84cad000 + off), struct.pack('<Q', NVN_STUB + 8 * e))
for var, e in DIRECT.items(): uc.mem_write(var, struct.pack('<Q', NVN_STUB + 8 * e))

X = [getattr(sys.modules['unicorn.arm64_const'], 'UC_ARM64_REG_X%d' % i) for i in range(9)]
S = [getattr(sys.modules['unicorn.arm64_const'], 'UC_ARM64_REG_S%d' % i) for i in range(3)]

class Ctx:
    script, pos, log, muts, sys2, ri = [], 0, bytearray(), [], (0, 0), 0
ctx = Ctx()

def nxt():
    v = ctx.script[ctx.pos % len(ctx.script)]
    ctx.pos += 1
    return v
def blob(addr, n, zero=()):
    b = bytearray(uc.mem_read(addr, n))
    for o, k in zero: b[o:o + k] = bytes(k)
    return bytes(b)
RI = (0xd0, ((0xc4, 4),))
ARGS = (0x8c, ((0x74, 4),))
MESHI = (0x2c, ((0x14, 4),))
def ev(eid, args, b=b''):
    ctx.log += struct.pack('<II', eid, len(args)) + b''.join(struct.pack('<Q', a & 0xffffffffffffffff) for a in args)
    ctx.log += struct.pack('<I', len(b)) + b
def reg(i): return uc.reg_read(X[i])
def w(i): return reg(i) & 0xffffffff
def sb(i): return uc.reg_read(S[i]) & 0xffffffff
def ret(v=None):
    if v is not None: uc.reg_write(X[0], v & 0xffffffffffffffff)
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))

# one scripted mutation: 1 in 3 rewrites a mutable qword (or swaps the render info's system); host.cpp: mutate()
VALS = [0xffffffffffffffff, 0, 1, 2, 0xffffffff, 0x1ffffffff, 0xffffffff00000000, 0x200000003]
def mutate():
    v = nxt()
    if v % 3: return
    k = (v >> 2) % (len(ctx.muts) + 1)
    if k == len(ctx.muts):
        cur = struct.unpack('<Q', uc.mem_read(ctx.ri + 0x38, 8))[0]
        uc.mem_write(ctx.ri + 0x38, struct.pack('<Q', ctx.sys2[1] if cur == ctx.sys2[0] else ctx.sys2[0]))
        return
    u = nxt()
    val = VALS[u % len(VALS)] if u & 0x100 else nxt() | (nxt() << 32)
    uc.mem_write(ctx.muts[k], struct.pack('<Q', val))

def nvn(eid):
    def f():
        if eid == E_PROGRAM: ev(eid, [reg(0), reg(1), w(2)])
        elif eid in (E_UBO, E_SSBO): ev(eid, [reg(0), w(1), w(2), reg(3), reg(4)])
        elif eid == E_BLEND_COLOR: ev(eid, [reg(0), reg(1)], blob(reg(1), 16))
        elif eid in (E_SVMASK, E_SMASK, E_SREF): ev(eid, [reg(0), w(1), w(2)])
        elif eid == E_DBOUNDS: ev(eid, [reg(0), w(1), sb(0), sb(1)])
        elif eid == E_OFFSET: ev(eid, [reg(0), sb(0), sb(1), sb(2)])
        elif eid in (E_SAMPLE, E_DCLAMP, E_DISCARD, E_CONSERV): ev(eid, [reg(0), w(1)])
        elif eid == E_HANDLE:
            ev(eid, [reg(0), w(1), w(2)])
            h = nxt() | (nxt() << 32)
            mutate()
            ret(h); return
        elif eid == E_TEXTURE: ev(eid, [reg(0), w(1), w(2), reg(3)])
        elif eid in (E_ATTRIB, E_STREAM): ev(eid, [reg(0), w(1), reg(2)])
        elif eid == E_VBUF: ev(eid, [reg(0), w(1), reg(2), reg(3)])
        elif eid == E_MAP:
            ev(eid, [reg(0)])
            ret(ctx.map); return
        elif eid == E_FLUSH: ev(eid, [reg(0), reg(1), reg(2)])
        else: ev(eid, [reg(0), reg(1)])
        ret()
    return f
def s_m358():
    ev(E_M358, [reg(0), reg(1), reg(2), reg(3)], blob(reg(4), *RI)); mutate(); ret()
def s_cb120():
    ev(E_CB120, [reg(0), reg(1), reg(2), reg(3)], blob(reg(4), *RI)); mutate(); ret()
def s_cb128():
    ev(E_CB128, [reg(0), reg(1), reg(2), reg(3)], blob(reg(4), *ARGS)); mutate(); ret()
def s_texcb(fn):
    def f():
        ev(E_TEXCB, [fn, reg(0), w(1), w(2), reg(3), reg(4)], blob(reg(5), 0x14)); mutate(); ret()
    return f
LIBS = len(sys.argv) > 4 and sys.argv[4] == 'libs'
def s_prim78():
    ev(E_PRIM78, [reg(0), reg(1), w(2)], b'' if LIBS else blob(reg(3), *MESHI)); mutate(); ret()
def s_m370():
    ev(E_M370, [reg(0)], blob(reg(1), *RI))
    v = nxt() % 4
    mutate()
    ret(ctx.prims[v] if v in (1, 2) else 0)
def s_memcpy():
    d, s, n = reg(0), reg(1), reg(2)
    uc.mem_write(d, bytes(uc.mem_read(s, n)))
    ret(d)

STUBS = {OBJ_STUB + 0x358: s_m358, OBJ_STUB + 0x370: s_m370, OBJ_STUB + 0x120: s_cb120, OBJ_STUB + 0x128: s_cb128,
         OBJ_STUB + 0x78: s_prim78, TEXCB_A: s_texcb(TEXCB_A), TEXCB_B: s_texcb(TEXCB_B), 0x83c62370: s_memcpy}
for e in set(GOT.values()) | set(DIRECT.values()): STUBS[NVN_STUB + 8 * e] = nvn(e)
def install():
    for a, f in STUBS.items():
        uc.hook_add(UC_HOOK_CODE, lambda uc, addr, sz, ud, f=f: f(), begin=a, end=a)

COVER = {0x81290514: 'return (any)', 0x81290340: 'program bound', 0x81256a98: 'c13 cached', 0x81256ac0: 'c13 uploaded',
         0x8124dd64: 'c13 upload fits?', 0x81256c14: 'texture A callback', 0x81256cfc: 'texture A cached path',
         0x81256ca4: 'texture B callback', 0x81256db8: 'texture B cached path', 0x81256e44: 'texture C',
         0x81256fdc: 'list texture', 0x8002d1cc: 'c14 ring storage', 0x8002d358: 'c14 ring uniform',
         0x8002d134: '4f0 uniform', 0x8002d2f8: '4f0 storage', 0x81290434: 'particles uniform',
         0x8129044c: 'particles storage', 0x81290460: 'vertex state', 0x812904f4: 'vertex buffer bind',
         0x812aaac8: 'mesh vertex buffer', 0x812ada40: 'program callback', 0x812bd9fc: 'null shader'}
hits = dict.fromkeys(COVER, 0)
def cover():
    def on(uc, a, sz, ud): hits[a] += 1
    for a in COVER: uc.hook_add(UC_HOOK_CODE, on, begin=a, end=a)

class Mem:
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
    def obj(self, b, align=16):
        a = self.alloc(len(b), align); self.put(a, b); return a

def rbytes(rng, n): return bytearray(rng.getrandbits(8) for _ in range(n))
def q(b, o, v): struct.pack_into('<Q', b, o, v & 0xffffffffffffffff)
def wd(b, o, v): struct.pack_into('<I', b, o, v & 0xffffffff)
def SLOT(rng): return rng.choice([-1, -1, 0, 1, 2, 5, 13, 14, -2, -128, 127])
def ID(rng): return rng.choice([0xffffffffffffffff, 0xffffffffffffffff, 0, 1, 7, 0xffffffff, rng.getrandbits(64)])
def KIND(rng): return rng.choice([3, 3, 4, 4, 0, 5, -1, 0x103])

def dhash(b):   # the data region's hash: sum of (word ^ i * K1) * K2 over its qwords, mod 2^64 (host.cpp: dhash)
    b = bytes(b) + bytes(-len(b) % 8)
    wv = np.frombuffer(b, dtype='<u8')
    i = np.arange(len(wv), dtype=np.uint64)
    with np.errstate(over='ignore'):
        return int(np.sum((wv ^ (i * np.uint64(0x9e3779b97f4a7c15))) * np.uint64(0xff51afd7ed558ccd), dtype=np.uint64))

def ring(rng, b, o):
    q(b, o + 0x08, rng.choice([0, 0x100, rng.getrandbits(64)]))
    q(b, o + 0x10, rng.getrandbits(64))
    q(b, o + 0x18, rng.getrandbits(64))
    q(b, o + 0x68, rng.choice([0x210, 0x1d0, rng.getrandbits(64)]))

def case(rng, m):
    ctx.muts = []
    mod_vt = m.obj(bytes(0x358) + struct.pack('<QQQQ', OBJ_STUB + 0x358, 0, 0, OBJ_STUB + 0x370))
    cb_vt = m.obj(bytes(0x120) + struct.pack('<QQ', OBJ_STUB + 0x120, OBJ_STUB + 0x128))
    pvt = m.obj(bytes(0x78) + struct.pack('<Q', OBJ_STUB + 0x78))
    # the primitives: the static mesh (vertex buffer records) and another type
    mesh = bytearray(0x30); q(mesh, 0, VT_MESH)
    wd(mesh, 8, rng.choice([-1, 0, 1, 1, 1, 2]))
    nrec = rng.choice([0, 1, 2, 3, 5, 5, -1])
    q(mesh, 0x20, m.obj(rbytes(rng, 0x20 * 6)))
    wd(mesh, 0x28, nrec)
    other = bytearray(0x20); q(other, 0, pvt)
    prims = [0, m.obj(mesh), m.obj(other)]
    ctx.prims = prims
    # two systems (texture callbacks, the program-bind list)
    gsys = m.obj(struct.pack('<Q', VT_GSYS) + bytes(8))
    def system():
        s = rbytes(rng, 0xd00)
        q(s, 0x950, rng.choice([0, 0, TEXCB_A]))
        q(s, 0x958, rng.choice([0, 0, TEXCB_B]))
        objs = [rng.choice([gsys, m.obj(struct.pack('<Q', cb_vt) + bytes(8))]) for _ in range(3)]
        q(s, 0xcd0, m.obj(b''.join(struct.pack('<Q', o) for o in objs)))
        wd(s, 0xcd8, rng.choice([0, 0, 1, 2, 3]))
        return m.obj(s)
    sysa, sysb = system(), system()
    ctx.sys2 = (sysa, sysb)
    # the renderer: the particle vtable (+0x518 / +0x530 are the fan-outs), modules, lists k358 (+0x110) / k370 (+0x158)
    r = rbytes(rng, 0x240)
    q(r, 0, VT_PARTICLE)
    mods = [m.obj(struct.pack('<Q', mod_vt) + rbytes(rng, 8)) for _ in range(4)]
    q(r, 0x30, m.obj(b''.join(struct.pack('<Q', a) for a in mods)))
    for off in (0x110, 0x158):
        n = rng.choice([0, 0, 1, 1, 2])
        q(r, off, m.obj(bytes(rng.randrange(4) for _ in range(max(n, 1)))))
        wd(r, off + 8, n)
    ra = m.obj(r)
    # the emitter set, its owner, the emitter and its owner (ring buffers / emitter buffers with random words)
    es = rbytes(rng, 0x380); ring(rng, es, 0x1d8)
    eo = rbytes(rng, 0x180); ring(rng, eo, 0xe8)
    q(es, 0x378, m.obj(eo))
    em = rbytes(rng, 0x700)
    wd(em, 0x20, rng.choice([1, 1, 2, 3, 0, -1]))
    for o in (0x1b8, 0x288, 0x2e0):
        q(em, o + 8, rng.choice([0, 0x40, rng.getrandbits(64)])); q(em, o + 0x30, rng.choice([0x40, rng.getrandbits(64)]))
    q(em, 0x4f0 + 0x30, rng.choice([0, 0x1d0, rng.getrandbits(64)]))
    emo = rbytes(rng, 0x160); ring(rng, emo, 0xc8)
    q(em, 0x88, m.obj(emo))
    esa, ema = m.obj(es), m.obj(em)
    # the view param (0x208 bytes handed over; the 8 after it zero) and the core ring buffer with its map
    view = rbytes(rng, 0x210); view[0x208:] = bytes(8)
    viewa = m.obj(view)
    ctx.muts.append(viewa + 0x200)
    mapr = m.alloc(0x8000)
    m.put(mapr, rbytes(rng, 0x8000))
    ctx.map = mapr + 0x4000
    core = bytearray(0x90)
    q(core, 0x08, rng.choice([0, 0x400, 0x800]))
    q(core, 0x10, rng.getrandbits(64)); q(core, 0x18, rng.getrandbits(64))
    core[0x21] = rng.choice([0, 2, 3, 1, 0xff]); q(core, 0x28, rng.getrandbits(64))
    cursor = rng.choice([0, 0x10, 0x123, rng.randrange(0x600)])
    q(core, 0x68, rng.choice([cursor + 0x210, cursor + 0x300, 0x1000, 0x200, rng.randrange(0x1000)]))
    q(core, 0x88, rng.getrandbits(64))
    corea = m.obj(core)
    cura = m.obj(struct.pack('<Q', cursor))
    # the resource: variation bytes, four records, particle blocks, the state objects
    res = rbytes(rng, 0x100)
    q(res, 0, 0x84895858)
    for i in range(0x38): res[8 + i] = rng.choice([0, 1, 2, 3, 0xff, 0x80])
    recs = bytearray()
    for k in range(4):
        rec = rbytes(rng, 0x108)
        sh = bytearray(0x10); sh[1] = rng.choice([0, 1, 2, 3]); wd(sh, 4, rng.getrandbits(32)); q(sh, 8, rng.getrandbits(64))
        q(rec, 0, rng.choice([0, m.obj(sh), m.obj(sh)]))
        rec[8] = rng.choice([0, 1, 2])
        nvb = rng.choice([0, 1, 2, 4])
        vbs = bytearray()
        for _ in range(max(nvb, 1)):
            vb = rbytes(rng, 0x28)
            struct.pack_into('<h', vb, 2, rng.choice([-1, 0, 1, 2, -32768]))
            struct.pack_into('<H', vb, 4, rng.choice([0, 1, 2, 3, 4, 0xffff, 0x8000]))
            vbs += vb
        q(rec, 0x38, m.obj(vbs)); wd(rec, 0x40, nvb)
        rec[0x48] = rng.choice([1, 1, 0, 2])
        for o in range(0x68, 0x70): struct.pack_into('<b', rec, o, SLOT(rng))
        for o in range(0x70, 0xa0, 8):
            struct.pack_into('<bb', rec, o, SLOT(rng), SLOT(rng)); wd(rec, o + 4, KIND(rng))
        ntex = rng.choice([0, 1, 2, 3])
        tl = bytearray()
        for _ in range(max(ntex, 1)):
            e = rbytes(rng, 0x40); q(e, 0, ID(rng)); q(e, 8, ID(rng)); tl += e
        tla = m.obj(tl)
        for i in range(ntex): ctx.muts += [tla + 0x40 * i, tla + 0x40 * i + 8]
        q(rec, 0xb8, tla); wd(rec, 0xc0, ntex)
        q(rec, 0xa0, m.obj(bytes(struct.pack('<b', SLOT(rng))[0] for _ in range(2 * max(ntex, 1)))))
        recs += rec
    q(res, 0x40, m.obj(recs))
    pb = bytearray()
    for _ in range(4): pb += struct.pack('<bbxxi', SLOT(rng), SLOT(rng), KIND(rng))
    q(res, 0x58, m.obj(pb))
    q(res, 0x70, rng.choice([0, prims[1], prims[2]]))
    bs = m.obj(rbytes(rng, 0x20))
    q(res, 0x80, bs); res[0xa5] = rng.choice([0, 1, 2, 3])
    struct.pack_into('<H', res, 0xa8 + 0x1a, rng.getrandbits(16))
    res[0xc4 + 0x2d] = rng.getrandbits(8)
    q(res, 0xf8, rng.choice([1, 0x10, 0x40, 0x100, 0, 3, 0x30]))
    resa = m.obj(res)
    # the render info
    ri = rbytes(rng, 0xd0)
    for i in range(5): q(ri, 8 * i, ID(rng))
    q(ri, 0x30, viewa); q(ri, 0x38, sysa); q(ri, 0x40, esa); q(ri, 0x48, ema)
    q(ri, 0x68, rng.getrandbits(64))
    if rng.random() < 0.4: q(ri, 0x70, struct.unpack_from('<Q', view, 0x200)[0])
    for o in (0x78, 0x88, 0x98):       # cache slot pairs: often the record's (when they are -1 / small)
        wd(ri, o, rng.choice([0xffffffff, 0, 1, 2, rng.getrandbits(32)])); wd(ri, o + 4, rng.choice([0xffffffff, 0, 1, 2]))
    for o in (0x80, 0x90): q(ri, o, rng.choice([struct.unpack_from('<Q', ri, 0)[0], struct.unpack_from('<Q', ri, 8)[0],
                                                rng.getrandbits(64)]))
    wd(ri, 0xa0, rng.choice([0, 1, 2, 3, -1, -5, 0x7fffffff, rng.getrandbits(32)]))
    wd(ri, 0xac, rng.choice([0, 0, 1, 2, 3, 0x37, -1]))
    c = struct.unpack_from('<b', res, 8 + struct.unpack_from('<i', ri, 0xac)[0])[0]
    if c >= 0:                          # the bind caches often hold the record's slots (the cached paths)
        for o, s in ((0x78, 0x68), (0x88, 0x6a), (0x98, 0x6c)):
            if rng.random() < 0.6:
                wd(ri, o, struct.unpack_from('<b', recs, 0x108 * c + s)[0])
                wd(ri, o + 4, struct.unpack_from('<b', recs, 0x108 * c + s + 1)[0])
    q(ri, 0xb0, corea); q(ri, 0xb8, cura)
    wd(ri, 0xc0, rng.choice([0, 1, 2, 3, -1, -2]))
    ria = m.obj(ri)
    ctx.ri = ria
    ctx.muts += [ria + 8 * i for i in range(5)] + [ria + o for o in (0x70, 0x78, 0x80, 0x88, 0x90, 0x98, 0xa0)]
    cmd = bytearray(0xe0)
    dev = m.obj(struct.pack('<Q', rng.getrandbits(64)))
    q(cmd, 8, dev); q(cmd, 0xd0, rng.getrandbits(64))
    cmda = m.obj(cmd)
    return [resa, cmda, ra, ria, prims[1], prims[2], sysa, sysb, ctx.map]

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 20000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    install()
    cover()
    out.write(struct.pack('<I', n))
    used = DSIZE
    for i in range(n):
        uc.mem_write(DATA, bytes(used))
        m = Mem()
        ctx.script = [rng.getrandbits(32) for _ in range(256)]
        ctx.pos, ctx.log = 0, bytearray()
        p = case(rng, m)
        for r, v in zip(X[:4], p[:4]): uc.reg_write(r, v)
        uc.reg_write(UC_ARM64_REG_SP, SP)
        uc.reg_write(UC_ARM64_REG_X30, STOP)
        uc.ctl_flush_tb()
        try: uc.emu_start(0x812902e0, STOP, count=2000000)
        except UcError: print("case", i, hex(uc.reg_read(UC_ARM64_REG_PC)), hex(uc.reg_read(UC_ARM64_REG_X30)), file=sys.stderr); raise
        assert uc.reg_read(UC_ARM64_REG_PC) == STOP, hex(uc.reg_read(UC_ARM64_REG_PC))
        used = m.top - DATA
        ev(E_FINAL, [dhash(uc.mem_read(DATA, used))], blob(p[3], *RI))
        out.write(struct.pack('<I', len(m.chunks)))
        for a, b in m.chunks: out.write(struct.pack('<QI', a, len(b))); out.write(b)
        out.write(struct.pack('<9Q', *[v & 0xffffffffffffffff for v in p]))
        out.write(struct.pack('<I', len(ctx.muts))); out.write(struct.pack('<%dQ' % len(ctx.muts), *ctx.muts))
        out.write(struct.pack('<I', len(ctx.script))); out.write(struct.pack('<%dI' % len(ctx.script), *ctx.script))
        out.write(struct.pack('<I', len(ctx.log))); out.write(ctx.log)
    out.close()
    for a, name in COVER.items(): print('%-26s %8d' % (name, hits[a]), file=sys.stderr)

main()
