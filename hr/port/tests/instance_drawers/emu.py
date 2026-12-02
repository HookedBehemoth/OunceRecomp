# Runs the instanced items' drawers under unicorn and writes the cases with the engine's results for host_libs.cpp:
#   kind 0: draw_occlusion_gated_b 0x800955a0 (SI, ctx, lod, draw flags) whole, with the three visible-list loops it
#           inlines; another table entry's function is a logging stub
#   kind 1: the entries of the drawer table 0x84c304a0 (X, ctx, SI, lod, mask), each with its real callees: the
#           first-instance set-up, ubo_object_bind, the per-instance draws, draw_shape_lod
# Logging stubs: draw_material_bind (a random answer), draw_mesh_submesh_range, occl_gating_a, the stored list's draw
# and restart, a uniform object's own vfuncs, a model's own block count vfunc, the NVN procs (w[g_84ca2dd8] = 0: every
# op through its proc). Usage (repository root): work/venv/bin/python -I hr/port/tests/instance_drawers/emu.py
# <cases.bin> [n] [seed]. File: u32 n; per case: u32 kind, u32 index, u32 lod, u32 flags (draw flags / mask), u32 word
# count, words (u32 offset, u64 value) of the arena, u32 log length, log (u32 id, 4 x u64), u64 result, the context
# after (u32 geometry, flags, triangles, s32 conditional index, u64 conditional block), 4 x u32 slotTotal, 256 flag bytes.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for lo, hi in ((0x800715e0, 0x80080000), (0x80090000, 0x8009a000), (0x80296000, 0x80298000), (0x80523000, 0x80525000),
               (0x80861000, 0x80862000), (0x807cf000, 0x807d1000), (0x808ef000, 0x808f1000), (0x8359f000, 0x835a0000),
               (0x835c3000, 0x835c4000), (0x8366d000, 0x836b9000)):   # (no pointer authentication)
    for a in range(lo, hi, 4):
        v = struct.unpack_from('<I', img, a - B)[0]
        if v in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
        if v == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
def q(a): return struct.unpack_from('<Q', img, a - B)[0]
TAB = [q(0x84c304a0 + 16 * i) for i in range(512)]
DATA, STK, STUB, END = 0x10000000, 0x20000000, 0x30000000, 0x30002000
SI, M, VTM, SR, LISTS, JOB, CTX, PASS, VIEWS, X, XPAR, IPTR, INST, VREC, SPH, VLIST, ENT, UBO, UVT, QBLK, FLAGS, FSHP, MESH, PROG, LOCS, OQ, CMD = (
    DATA + o for o in (0, 0x100, 0x200, 0x400, 0xc00, 0x1400, 0x1600, 0x1800, 0x1900, 0x2700, 0x2780, 0x2800, 0x2900,
                       0x2d00, 0x3200, 0x3300, 0x3400, 0x3800, 0x4180, 0x3c00, 0x3e00, 0x3f00, 0x3f80, 0x4040, 0x4080,
                       0x40c0, 0x4100))
SIZE = 0x4300
NI, NV, NU, NQ = 6, 3, 3, 4
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff); uc.mem_write(B, bytes(img))
uc.mem_map(DATA, 0x10000); uc.mem_map(STK, 0x100000); uc.mem_map(STUB, 0x3000)
def wr(a, v, n): uc.mem_write(a, (v & ((1 << 8 * n) - 1)).to_bytes(n, 'little'))
def rd(a, n): return int.from_bytes(uc.mem_read(a, n), 'little')
X_ = [getattr(sys.modules['unicorn.arm64_const'], 'UC_ARM64_REG_X%d' % i) for i in range(31)]
def r(i): return uc.reg_read(X_[i])
def w(i): return r(i) & 0xffffffff
M64 = (1 << 64) - 1
log, rng = [], None
def L(i, *v): log.append((i, [x & M64 for x in (list(v) + [0] * 4)[:4]]))
def sx(v): return v - (1 << 32) if v >> 31 else v
def h_material():
    assert r(0) == CTX and r(1) == SI and w(2) == 0
    b = rng.choice([1, 1, 1, 1, 1, 1, 3, 0]) ; L(1, b); return b
def h_geom(): assert r(0) == CMD; L(2, w(1))
def bind(i):
    assert r(0) == CMD
    L(i, w(1), sx(w(2)), r(3), r(4))
def h_gate(): assert r(0) == OQ and r(1) == JOB; L(5, w(2) & 0xff, w(3)); return 0x5a5a
def h_stored(): assert r(0) == OQ and r(1) == JOB; L(6, w(2) & 0xff, w(3))
def h_restart(): assert r(0) == OQ and r(1) == JOB; L(7, w(2))
def h_bpv(): assert r(0) == M; L(8); return per_view
def h_reset(): assert r(0) == CMD and w(1) == 1; L(9)
def h_report(): assert r(0) == CMD and w(1) == 1; L(10, r(2))
def h_enable(): assert r(0) == CMD; L(11, w(1))
def h_cond(): assert r(0) == CMD; L(12, w(1), r(2))
def h_call():
    assert r(0) == CMD and w(1) == 1 and (r(2) - LISTS - 0x50) % 0x270 == 0
    L(13, (r(2) - LISTS - 0x50) // 0x270)
def h_addr():
    assert (r(0) - QBLK - 0x50) % 0x80 == 0
    return rd(r(0), 8)
def h_range():
    assert r(1) == JOB + 8 and w(2) == 0 and w(5) == 0 and (r(0) - MESH) % 0x38 == 0
    assert w(3) == rd(r(0) + 0x34, 2)
    L(14, (r(0) - MESH) // 0x38, w(4))
def h_tasks(): assert r(0) == CMD and w(1) == 0; L(15, w(2))
def h_align(): return 0x40
def h_bindv(): assert r(1) == CMD; L(17, (r(0) - UBO) // 0x100, w(2) << 32 | (w(3) & 0xffffffff), r(4), r(5))
def h_other(): L(16, (uc.reg_read(UC_ARM64_REG_PC) - OTHER) // 4, w(3), w(4)); assert r(0) == X and r(1) == CTX and r(2) == SI
hooks = {}
nstub = [0]
def stub(h):
    a = STUB + 4 * nstub[0]; nstub[0] += 1
    hooks[a] = h; wr(a, 0xd65f03c0, 4); return a
def pfn(slot, h): wr(q(slot), stub(h), 8)
pfn(0x84cadad0, h_reset); pfn(0x84cadad8, h_report); pfn(0x84cadab0, h_call); pfn(0x84cae868, h_enable)
pfn(0x84cae870, h_cond); pfn(0x84cae798, h_geom); pfn(0x84cae7a0, h_tasks); pfn(0x84ca9c40, h_addr)
pfn(0x84cadb38, lambda: bind(3)); pfn(0x84cadb40, lambda: bind(4))
wr(q(0x84ca2dd8), 0, 4)
S_BPV, S_ALIGN, S_BINDV = stub(h_bpv), stub(h_align), stub(h_bindv)
ENG = {0x8008fc00: h_material, 0x83607fc0: h_gate, 0x83607f60: h_stored, 0x83607f40: h_restart, 0x8029fef0: h_range}
hooks.update(ENG)
kind = 0
LIST3 = {0x00c, 0x08c, 0x14c}
def on_stub(uc_, a, sz, ud):
    v = hooks[a]()
    if v is not None: uc.reg_write(X_[0], v)
for a in ENG: wr(a, 0xd65f03c0, 4)
for a in hooks: uc.hook_add(UC_HOOK_CODE, on_stub, begin=a, end=a)
# (kind 0: the table points at these, but for the three inlined loops)
OTHER = STUB + 0x1000
for i in range(512): wr(OTHER + 4 * i, 0xd65f03c0, 4)
uc.hook_add(UC_HOOK_CODE, lambda uc_, a, sz, ud: h_other(), begin=OTHER, end=OTHER + 0x7ff)
seen = set()
OWN = [(0x800955a0, 0x80099440), (0x8366d820, 0x836a8efc), (0x80861440, 0x80861440 + 0x400), (0x835c3140, 0x835c31d4)]
def on_block(uc_, a, size, ud):
    for x in range(a, a + size, 4): seen.add(x)
for lo, hi in OWN: uc.hook_add(UC_HOOK_BLOCK, on_block, begin=lo, end=hi - 1)
fb = lambda f: struct.unpack('<I', struct.pack('<f', f))[0]

def location():
    if rng.random() < 0.1: return 0xffffffff
    s = [rng.choice([0xff, rng.randrange(8), rng.getrandbits(8)]) for _ in range(3)]
    return s[0] | s[1] << 8 | s[2] << 16 | rng.choice([0xff, 0xff, 0xfe, 0xfe, 0xfb, 0xfd, 0xfc, 0xfa, 0]) << 24

def main():
    global rng, kind, per_view
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 3000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    for c in range(n):
        kind = int(c % 3 != 0)
        index = rng.randrange(512)
        uc.mem_write(DATA, b'\0' * SIZE)
        per_view = rng.choice([1, 4, 9])
        wr(SI + 8, M, 8); wr(SI + 0x18, rng.randrange(5), 2); wr(SI + 0x54, rng.choice([rng.getrandbits(32), 0, 0x218]), 4)
        wr(SI + 0x68, SR, 8); wr(SI + 0x80, OQ, 8)
        wr(M, VTM, 8); wr(VTM + 0x1e8, rng.choice([q(0x84ca30f8), S_BPV]), 8); wr(M + 0x48, X, 8); wr(M + 0xf4, per_view, 2)
        wr(SR + 8, FSHP, 8); wr(FSHP + 0x18, MESH, 8); wr(SR + 0x638, LISTS, 8); wr(SR + 0x69c, rng.choice([3, 3, 2, 1, 0]), 1)
        wr(SR + 0x69e, rng.choice([0, 1, 2]), 1); wr(SR + 0x69f, rng.choice([0, 0, 1, 2, 3]), 1); wr(SR + 0x6a4, rng.getrandbits(12), 4)
        for l in range(3):
            wr(LISTS + 0x270 * l + 0x58, rng.getrandbits(8), 1); wr(LISTS + 0x270 * l + 0x268, rng.getrandbits(20), 4)
            wr(MESH + 0x38 * l + 0x34, 1 + rng.randrange(5), 2)
        wr(JOB + 0xd8, CMD, 8)
        wr(CTX + 0x0c, rng.choice([0, 1, 2, rng.getrandbits(32)]), 4); wr(CTX + 0x18, PASS, 8); wr(CTX + 0x28, JOB, 8)
        view = rng.randrange(NV)
        wr(CTX + 0x38, view, 1); wr(CTX + 0x3b, rng.choice([0, 1, 2]), 1); wr(CTX + 0x4c, rng.getrandbits(8), 4)
        wr(CTX + 0x50, rng.getrandbits(16), 4)
        fl = rng.getrandbits(32)
        if rng.random() < 0.6: fl = fl & ~0x70000 | 0x140 | rng.choice([0, 1 << 16, 3 << 17])   # (the inlined loops)
        wr(CTX + 0x5c, fl, 4); wr(CTX + 0x63, rng.randrange(NV), 1)
        if rng.random() < 0.6: cb = QBLK + 0x80 * rng.randrange(NQ)
        else: cb = 0
        wr(CTX + 0xc0, cb, 8); wr(CTX + 0xc8, rng.choice([-1, 0, rng.randrange(30)]) if cb else -1, 4); wr(CTX + 0xd8, PROG, 8)
        wr(PROG, LOCS, 8); wr(LOCS + 0x20, location(), 4); wr(LOCS + 0x24, location(), 4)
        wr(PASS + 0xa, rng.choice([0, 0, 1, 6]), 1); wr(PASS + 0x18, VIEWS, 8)
        for v in range(NV):
            cam = VIEWS + 0x480 * v + 0x60
            for k in range(4):
                d = [rng.uniform(-1, 1) for _ in range(3)] + [rng.uniform(-1, 5)]
                for i in range(4): wr(cam + 8 + 16 * k + 4 * i, fb(d[i]), 4)
            for k in range(4):
                for i in range(4): wr(cam + 0x108 + 16 * k + 4 * i, fb(rng.uniform(-1, 1) if k < 3 else rng.uniform(-3, 3)), 4)
            wr(cam + 0x1c8, fb(rng.uniform(-5, 1)), 4); wr(cam + 0x1cc, fb(rng.uniform(1, 20)), 4)
        wr(X + 8, XPAR, 8); wr(XPAR + 0x10, rng.choice([0, 8, 8, 0xfff7, rng.getrandbits(16)]), 2)
        wr(X + 0x10, IPTR, 8); wr(X + 0x22, rng.choice([0, 1, 3, 6, 6]), 2); wr(X + 0x30, rng.choice([0, 1, 2, 3, 3]), 4); wr(X + 0x38, VLIST, 8)
        for u in range(NU):
            a = UBO + 0x100 * u
            wr(a, UVT + 0x60 * u, 8)
            t = rng.choice([0, 0, 1, 2])
            wr(UVT + 0x60 * u + 0x28, (0x8002a580, 0x80365940, S_ALIGN)[t], 8)
            wr(UVT + 0x60 * u + 0x50, (0x8353e5d0, 0x834bc160, S_BINDV)[t], 8)
            wr(a + 0x40, rng.choice([0x10, 0x100, 0x234]), 4); wr(a + 0x48, rng.randrange(1, 9), 2); wr(a + 0x4a, rng.getrandbits(8), 1)
            wr(a + 0x80, 0x500000000 + 0x100000 * u, 8); wr(a + 0x88, rng.choice([0x10, 0x100]), 4)
        for k in range(NQ):
            a = QBLK + 0x80 * k
            wr(a + 0xc, rng.randrange(1, 12), 2); wr(a + 0xf, rng.randrange(3), 1); wr(a + 0x12, rng.getrandbits(16), 2)
            wr(a + 0x18, rng.choice([0x100, 0x100, 5]), 4); wr(a + 0x20, FLAGS, 8); wr(a + 0x28, rng.getrandbits(8), 4)
            wr(a + 0x50, 0x1000000000 * (k + 1), 8)
        qb = lambda: rng.choice([0, 1, 1, 1]) and QBLK + 0x80 * rng.randrange(NQ)
        for i in range(NI):
            a = INST + 0xa0 * i
            wr(IPTR + 8 * i, a, 8); wr(a + 8, VREC + 0xc0 * i, 8); wr(a + 0x10, UBO + 0x100 * rng.randrange(NU), 8)
            wr(a + 0x28, SPH + 16 * i, 8); wr(a + 0x70, rng.choice([7, 7, rng.getrandbits(3)]), 4)
            wr(a + 0x80, rng.choice([0, 0, 1, 2, 0x10000]), 4); wr(a + 0x84, rng.randrange(6), 2)
            wr(a + 0x86, rng.choice([1, 1, 0x201, 0x201, 0x200]), 2); wr(a + 0x88, rng.getrandbits(16), 2); wr(a + 0x90, qb(), 8)
            for k in range(3): wr(SPH + 16 * i + 4 * k, fb(rng.uniform(-4, 4)), 4)
            wr(SPH + 16 * i + 12, fb(rng.uniform(0, 4)), 4)
            for v in range(NV):
                wr(VREC + 0xc0 * i + 0x40 * v + 0x18, qb(), 8); wr(VREC + 0xc0 * i + 0x40 * v + 0x28, rng.randrange(20), 4)
        for v in range(NV):
            wr(VLIST + 16 * v, rng.choice([0, 1, 3, 6, 6, 6, -1]), 4); wr(VLIST + 16 * v + 8, rng.choice([ENT + 0xf0 * v] * 7 + [0]), 8)
            for i in range(NI):
                a = ENT + 0xf0 * v + 0x28 * i
                wr(a, UBO + 0x100 * rng.randrange(NU), 8); wr(a + 8, qb(), 8); wr(a + 0x10, qb(), 8); wr(a + 0x18, rng.randrange(20), 4)
                wr(a + 0x1c, rng.choice([7, 7, rng.getrandbits(3)]), 4); wr(a + 0x20, rng.choice([0, 0, 1, 2, 0x10000]), 4)
                wr(a + 0x24, rng.randrange(40), 2); wr(a + 0x26, rng.randrange(4), 1)
        lod = rng.randrange(4)
        flags = rng.choice([rng.getrandbits(32), 0, 8]) if kind == 0 else rng.choice([1, 2, 0, 0x10001, rng.getrandbits(32)])
        for i in range(512): wr(0x84c304a0 + 16 * i, OTHER + 4 * i if kind == 0 and i not in LIST3 else TAB[i], 8)
        before = bytes(uc.mem_read(DATA, SIZE))
        words = [(o, v) for o, (v,) in zip(range(0, SIZE, 8), struct.iter_unpack('<Q', before)) if v]
        del log[:]
        for i in range(31): uc.reg_write(X_[i], 0)
        args = [SI, CTX, lod, flags] if kind == 0 else [X, CTX, SI, lod, flags]
        for i, v in enumerate(args): uc.reg_write(X_[i], v)
        uc.reg_write(UC_ARM64_REG_SP, STK + 0x80000); uc.reg_write(X_[30], END)
        try: uc.emu_start(0x800955a0 if kind == 0 else TAB[index], END, count=2000000)
        except UcError as e: raise RuntimeError('case %d kind %d index %x pc %x lr %x: %s' % (c, kind, index, uc.reg_read(UC_ARM64_REG_PC), r(30), e))
        assert uc.reg_read(UC_ARM64_REG_PC) == END, (c, index, hex(uc.reg_read(UC_ARM64_REG_PC)))
        res = w(0) if kind == 1 and index not in LIST3 else 0
        out.write(struct.pack('<5I', kind, index, lod, flags, len(words)) + b''.join(struct.pack('<IQ', *x) for x in words))
        out.write(struct.pack('<I', len(log)) + b''.join(struct.pack('<I4Q', i, *v) for i, v in log))
        out.write(struct.pack('<QIIIIQ', res, rd(CTX + 0x3b, 1), rd(CTX + 0x5c, 4), rd(CTX + 0x50, 4), rd(CTX + 0xc8, 4), rd(CTX + 0xc0, 8)))
        out.write(b''.join(struct.pack('<I', rd(QBLK + 0x80 * k + 0x28, 4)) for k in range(NQ)) + bytes(uc.mem_read(FLAGS, 256)))
    out.close()
    for lo, hi in OWN[:2]:
        print('coverage: %d / %d' % (sum(a in seen for a in range(lo, hi, 4)), (hi - lo) // 4), file=sys.stderr)

main()
