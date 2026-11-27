# Runs the engine's vfx_draw 0x81270d60 (one emitter set's draw) under unicorn with everything below it from the image:
# f_81272400, vfx_emitter_draw 0x81261320, f_8126a0b0, f_81270d40, the presence getters f_812ac7b0..f_812ae1d0, the
# renderer vtables' slots (+0x2b8 of the ten renderer types, +0x2d0 / +0x2e0 / +0x300 / +0x3b0, the fan-outs
# +0x500..+0x538 0x81252ac0..0x81252f00), vfx_renderer_after_draw 0x812573a0, vfx_particle_renderer_inst_draw
# 0x81291e00 with its kind getters, vfx_renderer_draw_setup 0x805e5a30 (and f_805e5a20, f_812ac560) and
# vfx_mesh_draw_instanced 0x812aaad0. Stubbed (logged, scripted returns): the system callback walkers
# (hr/port/vfx/system_callbacks.cpp's scope), vfx_pass_draw_callbacks, vfx_particle_sort_runs, the two draws, the
# unported renderers' +0x2b8, and the sub-module / resource / primitive vtable slots. pacibsp / autibsp / retab in the
# executed ranges are patched to nop / nop / ret.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/vfx_emitter/emu.py <cases.bin> [n] [seed]
# Case: u32 chunk count, chunks (u64 address, u32 length, bytes) of the data region DATA (zero elsewhere),
# u64 params[8] (eset, cmd, pass, mask, mi, core, primA, primB), u32 script length, u32 script[], u32 log length,
# log bytes (events: u32 id, u32 nargs, u64 args[], u32 blob length, blob).
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
img = bytearray(open(IMG, 'rb').read())
RANGES = ((0x81270d40, 0x81270fd0), (0x81272400, 0x81272418), (0x81261320, 0x812615b4), (0x8126a0b0, 0x8126a0c4),
          (0x81252340, 0x81252f00), (0x812573a0, 0x8125741c), (0x81291e00, 0x812920e0), (0x805e5a20, 0x805e5bc8),
          (0x812aaad0, 0x812aab04), (0x812ac560, 0x812ac8e0), (0x812ae1d0, 0x812ae1e0))
for lo, hi in RANGES:
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)   # pacibsp / autibsp -> nop
        if w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)                 # retab -> ret
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
DATA, DSIZE = 0x10000000, 0x100000          # host.cpp maps the same addresses
STK, STOP, STUB = 0x20000000, 0x20100000, 0x30000000
uc.mem_map(DATA, DSIZE)
uc.mem_map(STK, 0x100000)
uc.mem_map(STOP, 0x1000)
uc.mem_map(STUB, 0x1000)
SP = STK + 0x80000

VT_BASE, VT_PARTICLE, VT_STRIPE_A, VT_STRIPE_B, VT_STRIPE_C = 0x84880738, 0x84895c20, 0x84896548, 0x84896e70, 0x84897798
VT_GSYS_A, VT_LIGHT, VT_GSYS_MESH, VT_GSYS_B, VT_VOLUME = 0x84b3c820, 0x84b3d148, 0x84b3de50, 0x84b3e778, 0x84b3f0a0
VT_MESH = 0x848989f8

# event ids (host.cpp uses the same)
(E_ESET_CHECK, E_ESET_BEGIN, E_ESET_END, E_EM_CHECK, E_EM_BEGIN, E_EM_END, E_R_PREPARE, E_R_CHECK, E_R_CHECK_CMD,
 E_R_BIND, E_R_POST, E_PASS_BIND, E_PASS_DRAW, E_SORT, E_ARRAYS, E_ELEMENTS, E_R_DRAW, E_M340, E_M348, E_M350, E_M360,
 E_M368, E_M370, E_M378, E_RES_READY, E_RES_BIND, E_PRIM_DRAW, E_FINAL) = range(1, 29)

X = [getattr(sys.modules['unicorn.arm64_const'], 'UC_ARM64_REG_X%d' % i) for i in range(9)]

class Ctx:
    script, pos, log = [], 0, bytearray()
ctx = Ctx()

def nxt():
    v = ctx.script[ctx.pos % len(ctx.script)]
    ctx.pos += 1
    return v
def rbool(v): return 1 if v % 5 else 0

def blob(addr, n, zero=()):
    b = bytearray(uc.mem_read(addr, n))
    for o, k in zero: b[o:o + k] = bytes(k)
    return bytes(b)
RI = (0xd0, ((0xc4, 4),))
EI = (0x80, ((0x64, 4), (0x7c, 4)))
EMI = (0xb0, ((0x8c, 4), (0xa4, 4)))
MESHI = (0x2c, ((0x14, 4),))

def ev(eid, args, b=b''):
    ctx.log += struct.pack('<II', eid, len(args)) + b''.join(struct.pack('<Q', a & 0xffffffffffffffff) for a in args)
    ctx.log += struct.pack('<I', len(b)) + b

def reg(i): return uc.reg_read(X[i])
def w(i): return reg(i) & 0xffffffff
def ret(v=None):
    if v is not None: uc.reg_write(X[0], v & 0xffffffffffffffff)
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))

def s_check(eid, info):   # (sys, a, info) -> bool
    def f():
        ev(eid, [reg(0), reg(1)], blob(reg(2), info[0], info[1])); ret(rbool(nxt()))
    return f
def s_notify(eid, info):  # (sys, cmd, a, info)
    def f():
        ev(eid, [reg(0), reg(1), reg(2)], blob(reg(3), info[0], info[1])); ret()
    return f
def s_prepare():          # (sys, r, ri): may rewrite ri+0xa8 (as gsys's f_8003bf90 does)
    v = nxt()
    ev(E_R_PREPARE, [reg(0), reg(1)], blob(reg(2), *RI))
    if v % 4 == 0: uc.mem_write(reg(2) + 0xa8, struct.pack('<i', (v >> 8) % 70 - 3))
    ret()
def s_rcheck_cmd():
    ev(E_R_CHECK_CMD, [reg(0), reg(1), reg(2)], blob(reg(3), *RI)); ret(rbool(nxt()))
def s_pass_draw():
    ev(E_PASS_DRAW, [reg(0), reg(1)], blob(reg(2), 0x30)); ret()
def s_sort():             # (r, runs, &count, ri): writes the count and the entries' particle indices
    runs, pc = reg(1), reg(2)
    ev(E_SORT, [reg(0)], blob(runs, 0x12) + blob(reg(3), *RI))
    n = nxt() % 6
    buf = struct.unpack('<Q', uc.mem_read(runs, 8))[0]
    for i in range(n):
        uc.mem_write(buf + 8 * i, struct.pack('<II', 0x11111111, nxt() % 50))
    uc.mem_write(pc, struct.pack('<i', n))
    ret()
def s_arrays():
    ev(E_ARRAYS, [reg(0), w(1), w(2), w(3), w(4), w(5)]); ret()
def s_elements():
    ev(E_ELEMENTS, [reg(0), w(1), w(2), reg(3), w(4), w(5), w(6), w(7)]); ret()
def s_rdraw():
    ev(E_R_DRAW, [reg(0), reg(1)], blob(reg(2), *RI)); ret()
def s_mod(eid):
    def f():
        if eid in (E_M340, E_M348):
            ev(eid, [reg(0), reg(1)], blob(reg(2), *RI))
        elif eid == E_M370:
            ev(eid, [reg(0)], blob(reg(1), *RI))
        elif eid == E_M378:
            ev(eid, [reg(0), w(1)], blob(reg(2), *RI))
        else:
            ev(eid, [reg(0), reg(1), reg(2)], blob(reg(3), *RI))
        if eid in (E_M348, E_M350): ret(rbool(nxt()))
        elif eid == E_M370:
            v = nxt() % 4
            ret(ctx.prims[v] if v in (1, 2) else 0)
        elif eid == E_M378: ret(nxt() % 9 - 1)
        else: ret()
    return f
def s_res_ready():
    ev(E_RES_READY, [reg(0)]); ret(rbool(nxt()))
def s_res_bind():         # (res, cmd, r, ri): the binds write the caches (ri+0x70, +0x78)
    ev(E_RES_BIND, [reg(0), reg(1), reg(2)], blob(reg(3), *RI))
    a, b = nxt(), nxt()
    uc.mem_write(reg(3) + 0x70, struct.pack('<Q', a | (b << 32)))
    uc.mem_write(reg(3) + 0x78, struct.pack('<I', nxt()))
    ret()
def s_prim():
    ev(E_PRIM_DRAW, [reg(0), reg(1), w(2), w(3)], blob(reg(4), *MESHI)); ret()
def s_abort():
    raise RuntimeError('UnexpectedDefaultImpl')

STUBS = {
    0x812ad700: s_check(E_ESET_CHECK, EI), 0x812ad7a0: s_check(E_EM_CHECK, EMI),
    0x812adf60: s_notify(E_ESET_BEGIN, EI), 0x812adfe0: s_notify(E_ESET_END, EI),
    0x812ae060: s_notify(E_EM_BEGIN, EMI), 0x812ae0e0: s_notify(E_EM_END, EMI),
    0x812ad840: s_prepare, 0x812ad8a0: s_check(E_R_CHECK, RI), 0x812ad940: s_rcheck_cmd,
    0x812adae0: s_notify(E_R_BIND, RI), 0x812adbe0: s_notify(E_R_POST, RI), 0x812ae1e0: s_notify(E_PASS_BIND, RI),
    0x812ac580: s_pass_draw, 0x81291800: s_sort, 0x812bd870: s_arrays, 0x8008f840: s_elements,
    0x8129a130: s_rdraw, 0x812a4420: s_rdraw, 0x812a8dc0: s_rdraw, 0x805e5bd0: s_rdraw,
    STUB + 0x340: s_mod(E_M340), STUB + 0x348: s_mod(E_M348), STUB + 0x350: s_mod(E_M350),
    STUB + 0x360: s_mod(E_M360), STUB + 0x368: s_mod(E_M368), STUB + 0x370: s_mod(E_M370),
    STUB + 0x378: s_mod(E_M378), STUB + 0x320: s_res_ready, STUB + 0x358: s_res_bind, STUB + 0x80: s_prim,
}
def install():
    for a, f in STUBS.items():
        uc.hook_add(UC_HOOK_CODE, lambda uc, addr, sz, ud, f=f: f(), begin=a, end=a)
    # nn::detail::UnexpectedDefaultImpl at 0x812920dc's target
    tgt = 0x812920dc + ((struct.unpack_from('<I', img, 0x812920dc - B)[0] & 0x3ffffff) << 2)
    uc.hook_add(UC_HOOK_CODE, lambda uc, a, sz, ud: s_abort(), begin=tgt, end=tgt)

# coverage of a few paths (stderr)
COVER = {0x81270f04: 'emitter drawn', 0x81261444: 'renderer +0x2b8', 0x8126148c: 'variation fallback',
         0x81291ec4: 'sorted', 0x81292048: 'unsorted primitive', 0x81292094: 'unsorted quads', 0x81291f40:
         'sorted quads (no prim)', 0x81291fbc: 'sorted primitive', 0x81291f80: 'sorted quads (not ready)',
         0x805e5b74: 'pass draw callbacks', 0x805e5bb0: 'resource not ready', 0x812aaadc: 'mesh draw',
         0x805e5b48: 'pass bit off'}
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

def fbits(x): return struct.unpack('<I', struct.pack('<f', x))[0]
def rbytes(rng, n): return bytearray(rng.getrandbits(8) for _ in range(n))
def q(b, o, v): struct.pack_into('<Q', b, o, v & 0xffffffffffffffff)
def wd(b, o, v): struct.pack_into('<I', b, o, v & 0xffffffff)

VTABLES = [VT_PARTICLE] * 8 + [VT_BASE, VT_STRIPE_A, VT_STRIPE_B, VT_STRIPE_C, VT_GSYS_A, VT_LIGHT, VT_GSYS_MESH,
                               VT_GSYS_B, VT_VOLUME, VT_VOLUME]

def renderer(rng, m, mod_vt, res_vt, prims, passes, gated):
    r = rbytes(rng, 0x240)
    q(r, 0, rng.choice(VTABLES))
    wd(r, 0x10, rng.choice(passes) if rng.random() < 0.85 else rng.randint(-3, 66))
    wd(r, 0x24, rng.choice([0, 1, 3, 2, 0xffffffff, rng.getrandbits(32)]))
    mods = [m.obj(struct.pack('<Q', mod_vt) + rbytes(rng, 8)) for _ in range(8)]
    q(r, 0x30, m.obj(b''.join(struct.pack('<Q', a) for a in mods)))
    for k in range(13):
        n = rng.choice([0, 0, 1, 1, 2, 3]) if k in range(5, 13) else 0
        q(r, 0x50 + 0x18 * k, m.obj(bytes(rng.randrange(8) for _ in range(max(n, 1)))))
        wd(r, 0x58 + 0x18 * k, n)
    q(r, 0x190, m.obj(struct.pack('<Q', res_vt) + rbytes(rng, 8)) if not gated or rng.random() < 0.9 else 0)
    q(r, 0x1f0, m.obj(struct.pack('<I', rng.choice([0, 1, 1, 0x100]))))
    q(r, 0x1f8, rng.choice([0, prims[1], prims[1], prims[2]]))
    q(r, 0x218, rng.choice([0, 0, m.obj(struct.pack('<I', 0)), m.obj(struct.pack('<I', rng.choice([1, 0x80000000])))]))
    return m.obj(r)

def owner(rng, m, ptr_off, ready_off):
    if rng.random() < 0.05: return 0
    st = 0
    if rng.random() < 0.95:
        s = bytearray(ready_off + 8); s[ready_off] = rng.choice([0, 1, 1, 1, 1, 1, 2, 3, 0xff]); st = m.obj(s)
    o = bytearray(ptr_off + 8); q(o, ptr_off, st)
    return m.obj(o)

def case(rng, m):
    mod_vt = m.obj(bytes(0x340) + b''.join(struct.pack('<Q', STUB + s) for s in range(0x340, 0x380, 8)))
    res_vt = m.obj(bytes(0x320) + b''.join(struct.pack('<Q', STUB + s) for s in range(0x320, 0x360, 8)))
    pvt = m.obj(bytes(0x80) + struct.pack('<Q', STUB + 0x80))
    pa = bytearray(0x20); q(pa, 0, VT_MESH); wd(pa, 8, rng.choice([-1, 0, 1, 1, 2, 3])); wd(pa, 0xc, rng.getrandbits(32))
    pb = bytearray(0x20); q(pb, 0, pvt)
    prims = [0, m.obj(pa), m.obj(pb)]
    ctx.prims = prims
    # the system
    sysb = rbytes(rng, 0x2300)
    for off in (0xc60, 0xc78, 0xc90, 0xca8, 0xcc0, 0xcf0, 0xd08, 0xde0, 0xdf8, 0xe10, 0xe28, 0x9a8):
        wd(sysb, off, rng.choice([0, 0, 1, 2, 0x80000000]))
    for p in range(-8, 0x48): sysb[0x480 + p] = rng.choice([0, 0, 1, 1, 2, 3, 0xff])
    sysa = m.obj(sysb)
    method = rng.randint(0, 63)
    passes = [method, method, method, rng.randint(0, 63)]
    mask = (1 << method) | (rng.getrandbits(64) if rng.random() < 0.2 else 0)
    # the method info
    mi = rbytes(rng, 0x98)
    q(mi, 0x30, sysa)
    wd(mi, 0x40, rng.choice([0, 0, 1, 1, 2, 3, 31, 32, 33, -1, -33, rng.randint(-40, 70)]))
    run = bytearray(16); q(run, 0, m.alloc(0x100)); q(run, 8, rng.choice([0x100, 0x80, rng.getrandbits(40)]))
    q(mi, 0x90, m.obj(run))
    mia = m.obj(mi)
    # the emitters (a renderer's resource may be null only when the set is owner-gated: else the engine faults)
    gate = rng.choice([0, 0, 1, 1, 3, 2])
    ems = []
    for _ in range(rng.choice([0, 1, 1, 2, 3, 4])):
        e = rbytes(rng, 0x1000)
        wd(e, 0x20, rng.choice([1, 2, 3]))
        q(e, 0x28, mask if rng.random() < 0.85 else rng.choice([0, rng.getrandbits(64), 1 << rng.randint(0, 63)]))
        rs = [renderer(rng, m, mod_vt, res_vt, prims, passes, gate & 1) for _ in range(rng.choice([0, 1, 1, 2, 3]))]
        q(e, 0x50, m.obj(b''.join(struct.pack('<Q', a) for a in rs) or bytes(8)))
        wd(e, 0x58, len(rs))
        q(e, 0x88, owner(rng, m, 0x30, 0x88))
        wd(e, 0xd0, rng.choice([0, 1, 1, 2, 5, 0x10000, -1]))
        ems.append(m.obj(e))
    if ems and rng.random() < 0.15: ems[rng.randrange(len(ems))] = 0
    es = rbytes(rng, 0x380)
    es[0x19] = rng.choice([0] * 8 + [2, 1, 3]); es[0x1a] = rng.choice([0] * 8 + [2, 1])
    es[0xb5] = gate
    wd(es, 0x20, len(ems) + rng.choice([0, 0, 0, 1, -len(ems) - 1]) if ems or rng.random() < 0.5 else 0)
    q(es, 0xf0, m.obj(b''.join(struct.pack('<Q', a) for a in ems) + bytes(8)))
    wd(es, 0x32c, rng.choice([fbits(1.0)] * 6 + [fbits(-0.5), 0, 0x80000000, 0x34000000, 0xb4000000, 0x34000001, 0x7fc00000,
                              0xffc00000, 0x7f800000, fbits(rng.uniform(-2, 2))]))
    q(es, 0x378, owner(rng, m, 0x48, 0x60))
    esa = m.obj(es)
    cmd = rng.getrandbits(64)
    pas = rng.getrandbits(32)
    core = rng.getrandbits(32)
    return [esa, cmd, pas, mask, mia, core, prims[1], prims[2]]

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
        for r, v in zip(X[:6], p[:6]): uc.reg_write(r, v)
        uc.reg_write(UC_ARM64_REG_SP, SP)
        uc.reg_write(UC_ARM64_REG_X30, STOP)
        uc.ctl_flush_tb()
        uc.emu_start(0x81270d60, STOP, count=5000000)
        assert uc.reg_read(UC_ARM64_REG_PC) == STOP, hex(uc.reg_read(UC_ARM64_REG_PC))
        ev(E_FINAL, [], blob(p[4], 0x98))
        used = m.top - DATA
        out.write(struct.pack('<I', len(m.chunks)))
        for a, b in m.chunks: out.write(struct.pack('<QI', a, len(b))); out.write(b)
        out.write(struct.pack('<8Q', *[v & 0xffffffffffffffff for v in p]))
        out.write(struct.pack('<I', len(ctx.script))); out.write(struct.pack('<%dI' % len(ctx.script), *ctx.script))
        out.write(struct.pack('<I', len(ctx.log))); out.write(ctx.log)
    out.close()
    for a, name in COVER.items(): print('%-26s %8d' % (name, hits[a]), file=sys.stderr)

main()
