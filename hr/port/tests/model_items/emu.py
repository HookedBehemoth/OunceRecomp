# Runs the engine's shape item and instance set creation under unicorn on random model units and writes the cases with
# the engine's results and calls for host_libs.cpp:
#   op 0: model_unit_init's item part 0x8051cd44..0x8051cea4 (with its blocks 0x8051d234..0x8051d44c)
#   op 1: model_unit_instanced_items_create 0x8051a4e0 (instance_set_create 0x8050f200, instance_set_init 0x8050f320,
#         shape_item_create_b 0x8051df30)
#   op 2: shape_item_create_default 0x8051dac0 (shape_item_alloc 0x8051dba0, model_unit_shape_item_set 0x8051dd50,
#         shape_item_init 0x80511fd0, shape_item_submesh_count 0x801e9390, the visibility f_83604190)
#   op 3: model_unit_init's unit flags 0x8051c764..0x8051c79c (+ 0x8051d220, 0x8051d40c, 0x8051d41c)
# The allocators, the heaps, the occlusion query, the bindings, the notifications and the manager are stubs that log.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/model_items/emu.py <cases.bin> [n] [seed]
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
img = open(IMG, 'rb').read()
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
size = max(len(img), 0x05000000)
uc.mem_map(B, (size + 0xffff) & ~0xffff)
uc.mem_write(B, img)
OBJ, STK, STUB, ARENA = 0x100000, 0x400000, 0x500000, 0x600000
uc.mem_map(OBJ, 0x40000); uc.mem_map(STK, 0x10000); uc.mem_map(STUB, 0x1000); uc.mem_map(ARENA, 0x20000)
RET = struct.pack('<I', 0xd65f03c0)
uc.mem_write(STUB, RET * 0x400)
SP = STK + 0x8000
X = [UC_ARM64_REG_X0 + i for i in range(8)]
N, VW = 5, 4                     # shapes, views at most
reached = set()
SPANS = [(0x8051cd44, 0x8051cea4), (0x8051d234, 0x8051d39c), (0x8051d3c8, 0x8051d3d0), (0x8051d3ec, 0x8051d3fc),
         (0x8051d440, 0x8051d450), (0x8051c764, 0x8051c79c), (0x8051d220, 0x8051d234), (0x8051d40c, 0x8051d42c),
         (0x8051a4e0, 0x8051a588), (0x8050f200, 0x8050f318), (0x8050f320, 0x8050f67c), (0x8051df30, 0x8051e08c),
         (0x8051dac0, 0x8051dba0), (0x8051dba0, 0x8051dd48), (0x8051dd50, 0x8051df24), (0x80511fd0, 0x80512128),
         (0x801e9390, 0x801e93d4), (0x83604190, 0x836041e4)]
def cover(uc, a, sz, ud): reached.add(a)
for lo, hi in SPANS: uc.hook_add(UC_HOOK_CODE, cover, begin=lo, end=hi - 1)

U, OTHER, VT, SET, OSET, CACHE, CTX = (OBJ, OBJ + 0x400, OBJ + 0x800, OBJ + 0xc00, OBJ + 0xc80, OBJ + 0xd00, OBJ + 0x1100)
ENT, FSHP, LODS, SR, MOBJ, MPTR, HOLD, RESM = (OBJ + 0x2000, OBJ + 0x2400, OBJ + 0x3000, OBJ + 0x4000, OBJ + 0x8000,
                                               OBJ + 0x8800, OBJ + 0x8900, OBJ + 0x9000)
ITEMP, COPY, VIS, BITS0, BITS1, LISTS, RUNS = (OBJ + 0xa000, OBJ + 0xa100, OBJ + 0xa200, OBJ + 0xa300, OBJ + 0xa310,
                                               OBJ + 0xb000, 0x7000000)
RECORD, BLOCK, MFILE, MINFO, MSET, OLD, OLDVT, MGR = (OBJ + 0xc000, OBJ + 0xc080, OBJ + 0xc100, OBJ + 0xc200, OBJ + 0xc800,
                                                      OBJ + 0xd000, OBJ + 0xd800, OBJ + 0xd900)
ALLOC, AVT, ROOT, TLS, GUARD, HEAPBASE = OBJ + 0xe000, OBJ + 0xe040, OBJ + 0xe100, OBJ + 0xe200, OBJ + 0xe300, ARENA + 0x10000
M = 4
st = {}
w = lambda a, fmt, *v: uc.mem_write(a, struct.pack('<' + fmt, *v))
rd = lambda a, n: bytes(uc.mem_read(a, n))
q = lambda a: struct.unpack('<Q', rd(a, 8))[0]
arg = lambda i: uc.reg_read(X[i])
s32 = lambda v: struct.unpack('<i', struct.pack('<I', v & 0xffffffff))[0]
rel = lambda a, base, stride: (a - base) // stride if a else -1

def log(kind, a=0, b=0, c=0): st['log'].append((kind, a, b, c))
def bump(n, align=0x40):
    p = (st['bump'] + align - 1) & ~(align - 1)
    st['bump'] = p + n
    uc.mem_write(p, bytes(st['rng'].getrandbits(8) for _ in range(n)))
    return p
def item_of(a):
    for k in range(N):
        if q(ITEMP + 8 * k) == a: return k
    return -2
def alloc(n, align, null):
    r = 0 if null else bump(n)
    log(1, n, align, 1 if r else 0)
    return r

K_CAST, K_KEY, K_RUNBUF, K_ALLOC, K_DEL, K_SUB, K_VISIBLE, K_REG, K_BIND = [STUB + 0x10 * i for i in range(9)]
def h_alloc():
    n = arg(1)
    null = (n == 0x88 and st['null_item']()) or (n == 0x10 * st['views'] and n and st['null_list'])
    return alloc(n, arg(2), null)
def h_tls(): return TLS
def h_heapinit():
    log(8, s32(arg(3)), s32(arg(4)), q(arg(1)))
    w(arg(0) + 8, 'Q', HEAPBASE)
def h_heapalloc():
    log(9, arg(1), arg(2), 0 if st['null_heap'] else 1)
    return 0 if st['null_heap'] else HEAPBASE
def h_construct(): log(11, (arg(0) - HEAPBASE) // 0x98)
def h_arrayinit():
    p = arg(2)
    log(12, s32(arg(1)), struct.unpack('<iI', rd(p, 8))[0] | struct.unpack('<iI', rd(p, 8))[1] << 8, rd(p + 8, 1)[0] | rd(p + 10, 1)[0] << 8)
def h_option():
    m = (arg(0) - RESM) // 0x200
    log(5, m, 0, st['opt'][m])
    return st['opt'][m]
def h_lists():
    k = item_of(arg(0)); log(16, k, 0, st['lists'][k])
    w(arg(0) + 0x78, 'Q', LISTS + 0x100 * k if st['lists'][k] else 0)
def h_runbuf():
    log(17); st['nrun'] += 1
    return RUNS + 0x10000 * (st['nrun'] - 1)
HOOKS = {K_CAST: lambda: U if st['cast'] else 0, K_KEY: lambda: 0x1234567, K_RUNBUF: h_runbuf, K_ALLOC: h_alloc,
         K_DEL: lambda: log(7, (arg(0) - OLD) // 0x100), K_SUB: lambda: st['sub'][(arg(0) - OLD) // 0x100],
         K_VISIBLE: lambda: st['vis'][(arg(0) - OLD) // 0x100], K_REG: lambda: log(14), 0x80521a70: lambda: log(6, item_of(arg(0))),
         0x8005eca0: lambda: alloc(arg(1), arg(0), arg(1) == 0x10 * st['views'] and st['null_list']),
         0x8005ebe0: lambda: alloc(arg(0), arg(2), False), 0x835ae5c0: h_heapinit, 0x80827470: lambda: log(10),
         0x835b1fb0: h_construct, 0x80827830: h_arrayinit, 0x83628800: lambda: log(13), 0x80512b40: h_option,
         0x83607c20: lambda: log(3), 0x83607ce0: lambda: log(4, item_of(arg(2)), s32(arg(3))), 0x8051d980: h_lists}
FRAMEVT = struct.unpack_from('<Q', img, 0x84c28850 - B)[0]
HOOKS[FRAMEVT] = h_heapalloc
def hook(uc, a, sz, ud):
    f = HOOKS.get(a)
    if f is None: return
    r = f()
    if r is not None: uc.reg_write(UC_ARM64_REG_X0, r & 0xffffffffffffffff)
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
OS_TLS, MEMCPY = 0x83c61cf0, 0x83c62370
HOOKS[OS_TLS] = h_tls
for a in HOOKS: uc.hook_add(UC_HOOK_CODE, hook, begin=a, end=a)

# the engine's heap root, thread value slot and instance manager globals
w(q(0x84c9dff0), 'Q', ROOT)
w(q(0x84cb4890), 'Q', GUARD)
w(q(0x84ca9cc0), 'Q', MGR); w(MGR + 0x50, 'Q', MGR + 0x100); w(MGR + 0x100, 'Q', MGR + 0x120); w(MGR + 0x120 + 0x78, 'Q', K_REG)
w(q(0x84ca3058), 'B', 1)
w(ALLOC, 'Q', AVT); w(AVT + 0x30, 'Q', K_ALLOC)
for off, fn in ((0, K_CAST), (0x20, 0x8051a4e0), (0x28, K_KEY), (0x1e8, 0x80517330), (0x1f0, 0x80517340), (0x208, K_RUNBUF),
                (0x228, 0x80516f00), (0x250, 0x8051d520), (0x318, 0x8051dac0)): w(VT + off, 'Q', fn)
for off, fn in ((8, K_DEL), (0x20, K_VISIBLE), (0x30, K_SUB)): w(OLDVT + off, 'Q', fn)
def h_memcpy():
    uc.mem_write(arg(0), rd(arg(1), arg(2)))
HOOKS[MEMCPY] = h_memcpy
uc.hook_add(UC_HOOK_CODE, hook, begin=MEMCPY, end=MEMCPY)

def run(pc, stop, regs):
    for r, v in regs.items(): uc.reg_write(r, v)
    uc.reg_write(UC_ARM64_REG_SP, SP); uc.reg_write(UC_ARM64_REG_X29, SP + 0x200); uc.reg_write(UC_ARM64_REG_X30, STUB + 0x800)
    try: uc.emu_start(pc, stop, count=200000)
    except UcError as e:
        print(e, 'at', hex(uc.reg_read(UC_ARM64_REG_PC)), 'lr', hex(uc.reg_read(UC_ARM64_REG_X30)), st['log'], file=sys.stderr)
        raise
    assert uc.reg_read(UC_ARM64_REG_PC) == stop, hex(uc.reg_read(UC_ARM64_REG_PC))

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 5000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    st['rng'] = rng
    out.write(struct.pack('<I', n))
    pick = rng.choice
    for _ in range(n):
        op = pick([0, 0, 1, 2, 2, 3])
        st.update(log=[], bump=ARENA, nrun=0, null_list=rng.random() < 0.2, null_heap=rng.random() < 0.1, cast=rng.random() < 0.9)
        none = rng.random() < 0.1
        st['null_item'] = (lambda: rng.random() < 0.5) if none else (lambda: False)
        shapes, views = rng.randrange(0, N + 1), rng.randrange(0, VW + 1)
        st['views'] = views
        k0 = rng.randrange(max(shapes, 1))
        ring = rng.getrandbits(16)
        ptrs = rng.random() < 0.4
        null_ctx = rng.random() < 0.3
        thread = pick([0, 1])          # the thread's own allocator, else the root's
        null_root = op == 1 and st['cast'] is False and rng.random() < 0.5 and not none
        w(q(0x84c9dff0), 'Q', 0 if null_root else ROOT)
        w(ROOT + 8, 'Q', ALLOC); w(TLS + 0x88, 'Q', ALLOC)
        HOOKS[OS_TLS] = (lambda: TLS) if thread else (lambda: 0)
        w(MGR + 0x50, 'Q', MGR + 0x100 if rng.random() < 0.9 else 0)
        manager = q(MGR + 0x50) != 0
        w(CTX + 8, 'Q', 0 if null_ctx else ALLOC)
        # ---- the units, their sets
        uc.mem_write(U, bytes(0x400)); uc.mem_write(OTHER, bytes(0x400))
        for u, s in ((U, SET), (OTHER, OSET)):
            w(u, 'Q', VT); w(u + 0x38, 'Q', s)
        oset = rng.random() < 0.8
        w(OTHER + 0x38, 'Q', OSET if oset else 0)
        vc = [views, rng.randrange(0, VW + 1)]
        for i, s in enumerate((SET, OSET)):
            w(s, 'Q', CACHE + 0x200 * i); w(s + 0x20, 'B', vc[i])
            for v in range(VW): w(CACHE + 0x200 * i + 0x78 * v + 0x74, 'B', 0x10)
        qf, uf, lod = rng.getrandbits(16) & ~0x140, rng.getrandbits(16) & ~0x2440, rng.getrandbits(8)
        w(U + 0x10, 'HHHBB', qf, 0, ring, 0, lod); w(U + 0x24, 'H', 0xeeee); w(U + 0x30, 'Q', VIS)
        w(U + 0x2fc, 'H', uf); w(U + 0xe0, 'QQ', BITS0, BITS1); w(U + 0xf0, 'B', views); w(U + 0xf4, 'H', shapes)
        w(U + 0x100, 'QQQ', ENT, MOBJ, MPTR if ptrs else 0); w(U + 0x158, 'QQ', ITEMP, COPY)
        bits = [rng.getrandbits(32) | rng.getrandbits(32) for _ in range(4)]
        w(BITS0, '2I', *bits[:2]); w(BITS1, '2I', *bits[2:])
        for k in range(N): w(COPY + 0x10 * k + 8, 'B', 0xaa); w(VIS + 2 * k, 'H', 0xdddd)
        # ---- the shapes
        sh = []
        for k in range(N):
            own = k if rng.random() < 0.85 else rng.randrange(N)
            lods = rng.randrange(0, 4)
            mat, bone, fl, skip, limit = rng.randrange(M), rng.randrange(64), rng.getrandbits(8), pick([0, 1, 0xff]), pick([0, 1, 2, 5, 15])
            u6a8 = rng.getrandbits(32); ml = [(pick([3, 3, 4]), pick([0, 1, 2, 3, 9])) for _ in range(3)]
            st_lods = (own, lods, mat, bone, fl, skip, limit, u6a8, ml); sh.append(st_lods)
            F = FSHP + 0x80 * k
            w(ENT + 0x70 * k, 'Q', F); w(ENT + 0x70 * k + 0xd, 'B', skip)
            w(F + 4, 'B', fl); w(F + 0x18, 'Q', LODS + 0x100 * k); w(F + 0x48, 'Q', SR + 0x800 * k)
            w(F + 0x50, 'HHHIBB', own, mat, bone, 0, 0, lods)
            w(F + 0x5a, 'BB', 0, lods)
            for l in range(3):
                w(LODS + 0x100 * k + 0x38 * l + 0x24, 'I', ml[l][0]); w(LODS + 0x100 * k + 0x38 * l + 0x34, 'H', ml[l][1])
            w(SR + 0x800 * k + 8, 'Q', F); w(SR + 0x800 * k + 0x69c, 'B', limit); w(SR + 0x800 * k + 0x6a8, 'I', u6a8)
        st['opt'] = [pick([0, 1, 2, 3]) for _ in range(M)]
        st['lists'] = [pick([0, 1, 1]) for _ in range(N)]
        for m in range(M):
            at = MOBJ + 0x80 * (M - 1 - m if ptrs else m)
            w(MPTR + 8 * m, 'Q', at); w(at, 'Q', HOLD + 0x100 * m); w(HOLD + 0x100 * m + 0x88, 'Q', RESM + 0x200 * m)
        # ---- the old items
        st['sub'] = [pick([0, 1, 2, 3]) for _ in range(N)]; st['vis'] = [pick([0, 1, 2, 3]) for _ in range(N)]
        olds = []
        for k in range(N):
            has = rng.random() < (0.4 if op != 0 else 0.25)
            owner = pick([0, 1, 2])     # this unit, the other one, none
            b = bytes(rng.getrandbits(8) for _ in range(0x88))
            uc.mem_write(OLD + 0x100 * k, b)
            w(OLD + 0x100 * k, 'QQ', OLDVT, [U, OTHER, 0][owner])
            path, occ = rng.getrandbits(32), pick([0, 1])
            w(OLD + 0x100 * k + 0x54, 'I', path); w(OLD + 0x100 * k + 0x78, 'QQ', 0, occ)
            w(ITEMP + 8 * k, 'Q', OLD + 0x100 * k if has else 0)
            olds.append((has, owner, struct.unpack_from('<H', b, 0x1e)[0], struct.unpack_from('<H', b, 0x22)[0], path, occ, b[0x2c:0x3b]))
        instancing = rng.random() < 0.4
        if op == 1:        # every slot that had an item gets one (the engine does not check)
            for k in range(N):
                if olds[k][0] and (sh[k][0] != k or not st['cast'] or none):
                    olds[k] = (False,) + olds[k][1:]; w(ITEMP + 8 * k, 'Q', 0)
        if op == 0 and instancing:
            for k in range(N):
                if olds[k][0] and (sh[k][0] != k or not st['cast'] or none):
                    olds[k] = (False,) + olds[k][1:]; w(ITEMP + 8 * k, 'Q', 0)
        # ---- the records
        copies = pick([-1, 0, 1, 2, 3, rng.getrandbits(31)])
        vlists, u1b, f2ac = pick([0, 1, 1, 0xff]), pick([0, 1, 1, 2]), rng.getrandbits(8)
        w(RECORD, 'Q', MFILE); w(MFILE + 0x60, 'Q', MINFO); w(MINFO + 8, 'Q', MSET); w(MSET + 0x2ac, 'B', f2ac)
        w(RECORD + 0xc, 'i', copies); w(RECORD + 0x1a, 'BB', vlists, u1b); w(RECORD + 0x20, 'Q', BLOCK if instancing else 0)
        count, bf, b6 = pick([0, 1, 2, 3, -1]), rng.getrandbits(8), rng.getrandbits(8)
        w(BLOCK, 'iBBB', count, bf, 0, b6)
        out.write(struct.pack('<BiiiHHHBBBBB', op, shapes, views, k0, ring, qf, uf, lod, ptrs, st['cast'], null_ctx, manager))
        out.write(struct.pack('<BBB4I', oset, vc[0], vc[1], *bits))
        for own, lods, mat, bone, fl, skip, limit, u6a8, ml in sh:
            out.write(struct.pack('<HBHHBBBI', own, lods, mat, bone, fl, skip, limit, u6a8))
            for a, b in ml: out.write(struct.pack('<IH', a, b))
        for k in range(N): out.write(struct.pack('<ii', st['sub'][k], st['vis'][k]))
        for has, owner, limbits, kind, path, occ, slots in olds: out.write(struct.pack('<BBHHIB', has, owner, limbits, kind, path, occ) + slots)
        out.write(struct.pack('<iBBBBiBB', copies, vlists, u1b, f2ac, instancing, count, bf, b6))
        ret = None
        if op == 0:
            w(SP + 0x28, 'Q', CTX)
            run(0x8051cd44, 0x8051cea4, {UC_ARM64_REG_X19: U, UC_ARM64_REG_X27: RECORD})
        elif op == 1: run(0x8051a4e0, STUB + 0x800, {X[0]: U, X[1]: BLOCK, X[2]: CTX})
        elif op == 2:
            run(0x8051dac0, STUB + 0x800, {X[0]: U, X[1]: k0, X[2]: 0 if null_ctx else ALLOC})
            ret = uc.reg_read(X[0])
        else: run(0x8051c764, 0x8051c79c, {X[0]: U, X[1]: RECORD, X[2]: CTX})
        # ---- the results
        out.write(struct.pack('<I', len(st['log'])))
        for kind, a, b, c in st['log']: out.write(struct.pack('<Bqqq', kind, a, b, c))
        out.write(rd(U + 0x10, 2) + rd(U + 0x14, 2) + rd(U + 0x17, 1) + rd(U + 0x24, 2) + rd(U + 0x2fc, 2) + rd(VIS, 2 * N))
        for i in range(2): out.write(b''.join(rd(CACHE + 0x200 * i + 0x78 * v + 0x74, 1) for v in range(VW)))
        for k in range(N): out.write(rd(COPY + 0x10 * k + 8, 1))
        for k in range(N):
            a = q(ITEMP + 8 * k)
            if a == 0: out.write(b'\0'); continue
            if OLD <= a < OLD + 0x100 * N: out.write(b'\1')
            else: out.write(b'\2' if q(a) == 0x84c2a130 else b'\3')
            assert q(a) in (OLDVT, 0x84c2a130, 0x84c324d0)
            new = q(a) != OLDVT
            out.write(rd(a + 0x1e, 2) + rd(a + 0x22, 2) + rd(a + 0x54, 4) + struct.pack('<BB', q(a + 0x80) != 0, new))
            if new:
                out.write(struct.pack('<QB', a, rd(a + 0x20, 1)[0]) + rd(a + 0x10, 0x0e) + rd(a + 0x24, 8) + rd(a + 0x2c, 15))
                out.write(rd(a + 0x58, 3) + rd(a + 0x5c, 4) + struct.pack('<bbbb', rel(q(a + 0x60), 0, 1), q(a + 8) == U, rel(q(a + 0x68), SR, 0x800), rel(q(a + 0x70), RESM, 0x200)))
            l = q(a + 0x78)
            out.write(struct.pack('<B', l != 0))
            if l: out.write(b''.join(rd(l + 0x18 * v, 8) for v in range(VW)))
        for k in range(N):
            for v in range(VW): w(LISTS + 0x100 * k + 0x18 * v, 'Q', 0)
        x = q(U + 0x48)
        out.write(struct.pack('<B', x != 0))
        if x:
            assert q(x) == 0x84c324b0
            out.write(struct.pack('<B', q(x + 8) == U) + rd(x + 0x20, 10) + rd(x + 0x30, 4) + rd(x + 0x40, 0x5c))
            vl = q(x + 0x38); vn = struct.unpack('<I', rd(x + 0x30, 4))[0]
            out.write(struct.pack('<B', vl != 0))
            for v in range(vn): out.write(rd(vl + 0x10 * v, 4) + rd(vl + 0x10 * v + 8, 8))
            s, p = q(x + 0x18), q(x + 0x10)
            out.write(struct.pack('<BB', s != 0, p != 0))
            if p:
                assert p == HEAPBASE + 0x98 * count
                for i in range(count): out.write(struct.pack('<q', rel(q(p + 8 * i), s, 0x98) if s else q(p + 8 * i)))
        out.write(struct.pack('<b', -1 if ret is None else (ret != 0)))
    out.close()
    total = [x for lo, hi in SPANS for x in range(lo, hi, 4) if struct.unpack_from('<I', img, x - B)[0] not in (0, 0xd503201f)]
    missed = [hex(x) for x in total if x not in reached]
    print(f'coverage: {len(total) - len(missed)} / {len(total)}', file=sys.stderr)
    if missed: print('unreached: ' + ' '.join(missed), file=sys.stderr)

main()
