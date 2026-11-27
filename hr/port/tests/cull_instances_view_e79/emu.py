# Runs one single-view entry of the per-view instance cull (table 0x84c2f838) under unicorn on random guest state and
# writes each case with the engine's results for host.cpp: entry 79 (0x812342c0, cull_cpu_occlusion_reader) or 111
# (0x83647b20, cull_instances_view_e111). The port is hr/port/cull/instances_view.cpp's cull_instances_view_entry<E>.
# pacibsp / autibsp / retab patched to nop / ret in the code that runs. Every run flushes the translation-block cache
# and must stop at the return address.
#
# Logging stubs (scripted returns from a per-case generator, so a mutated engine that makes the same calls gets the
# same returns): the query object's gate (vtable +0x10, unless the image's 0x800a8770 that the code inlines as 1) and
# adjust (+0, it rewrites the sphere copy); the model's vfuncs +0x1e8 / +0x1f0 (unless the image's defaults, which run
# or are devirtualized); the LOD owner's vfunc 0 / 1 (unless the scene's); the parameter object's cast (vtable +0);
# the instance buffer's alignment vfunc (unless the two image functions); the NVN procs through their pfn words;
# os_get_tls_value; GetCurrentCoreNumber; cull_occluder_rect_mode1 / mode2 (entered: the stub writes the rectangle).
# libc_memset and the cxa guard are done in Python (not logged). cull_arena_commit (79's out-of-line call),
# model_param_inherited_f54 / f40 and the image's default vfuncs run from the image.
#
# Objects (the data region D, zero but for what a case writes): the model and its vtables, its cull parameters, the
# instance set (0..8 instances, repeats allowed, each with 8 view records), the view record R, the view V with four
# cameras (random rotations, frustum planes) and the occluder (a 4..32 cell grid, a pyramid of 0..4 levels, every
# projection mode 0..2), the arena slots, the instance buffers, the query pool with 8 blocks and its report memory, the
# LOD scene owner with a chain of 4 parameter nodes, the instance resources with dependencies and load states, the
# model unit's LOD parameters, the read-back set K (records inline, the queues) and its cascade context (entry 111).
# Floats: ordinary values with a few percent NaN (payloads, both signs), +-inf, +-0, denormals.
#
# Coverage: the distinct instructions executed in the entry's range. Mutations: single-instruction changes planted in
# the engine; one is caught when the first 300 cases' results (the region after, x0, the hook log) differ from the
# unmutated engine's (a fault or a run past the instruction limit counts as a difference).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/cull_instances_view_e79/emu.py <cases.bin> [n] [seed]
#   [entry]
# File: u32 n, u32 entry; per case: u64 args x0..x5, u8 b[g_84ea2cd0], u32 w[g_84e9f7ac]; u32 n segments (u32 offset,
# u32 length, bytes: the region before); u64 x0; u32 n log entries (u32 id, 12 × u64 args, u64 return, 2 × u64 out);
# u32 n segments (the region's bytes after the call that differ, in 16-byte blocks).
import math, random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
ENTRIES = {79: (0x812342c0, 0x81236088), 111: (0x83647b20, 0x83649a5c)}
D, REGION = 0x10000000, 0x40000
STK, STUB = 0x20000000, 0x30000000
END = STUB + 0x800

# ---- the data region's layout (offsets from D) ----
MODEL, MVT, QVT, PARAMS, ISET, INST_ARR, QOBJ_ARR, QOBJ = 0x0, 0x200, 0x400, 0x480, 0x500, 0x580, 0x5c0, 0x600
VLISTS, R, FORCED, LODT = 0x800, 0x900, 0x980, 0x1000
INST, SPH, RECS = 0x2000, 0x2800, 0x3000          # + 0x100 i, + 0x10 i, + 0x200 i
V, CAMS, OCC, LEVELS, ARENA = 0x4000, 0x5000, 0x6000, 0x6800, 0x6900   # cameras + 0x300 k
DCELLS, PCELLS, ENTRIES_AREA = 0x7000, 0x9000, 0xb000
LODBUF, LBVT, MP_LOD, MEMBER = 0xb800, 0xba00, 0xbc00, 0xbd00   # buffers + 0x100 b
LODMAP = 0x37000                                    # the buffers' map: element index <= 12, stride <= 0x3ff (0x3100 bytes)
POOL, BLOCKS, MPQ, MPQ_BASE, DEVICE = 0xe000, 0xe200, 0xf000, 0xf200, 0xf300
REPORTS, FLAGS, LIVE, FRAME = 0x10000, 0x14000, 0x18000, 0x19000
SCENE, SVT, SPAR, NODES, LINKS, OBJS, OVT = 0x1a000, 0x1b800, 0x1b880, 0x1ba00, 0x1bc00, 0x1bd00, 0x1be00
RES, SLOTS, OWNER, LOADED, HND, DEPS, STATES = 0x1c000, 0x1c400, 0x1c800, 0x1c900, 0x1ca00, 0x1d000, 0x1e000
UNIT, UPAR, LODP, TLSR, TLSS = 0x1f000, 0x1f100, 0x1f200, 0x1f800, 0x1f900   # units + 0x400 u
K, QUEUES, QENT, SETS, PLANES = 0x20000, 0x31000, 0x31100, 0x32000, 0x35000

# ---- the stubs ----
(S_GATE, S_ADJ, S_QCOUNT, S_QOBJ, S_OWNER0, S_OWNER1, S_CAST, S_ALIGN, S_FLAGS, S_INVAL, S_FLUSH, S_FIN, S_DEV, S_DEF,
 S_STOR, S_INIT, S_TLS, S_CORE, S_RECT1, S_RECT2) = range(20)
PFN = {0x84d673b8: S_FLAGS, 0x84d67398: S_INVAL, 0x84d67390: S_FLUSH, 0x84d67498: S_FIN, 0x84d67450: S_DEV,
       0x84d67458: S_DEF, 0x84d67460: S_STOR, 0x84d67488: S_INIT}
PLT_TLS, PLT_CORE, PLT_MEMSET, PLT_GUARD_ACQ, PLT_GUARD_REL = 0x83c61cf0, 0x83c61f60, 0x83c62360, 0x83c61ca0, 0x83c61cb0
RECT1, RECT2 = 0x834bc250, 0x834bc460
DEFAULT_ALIGN, FIELD_ALIGN = 0x8002a580, 0x80365940
GATE_ONE, QCOUNT_DEFAULT, QOBJ_DEFAULT = 0x800a8770, 0x80517330, 0x80517340
SCENE_VF0, SCENE_VF1 = 0x831f48b0, 0x831f4d80
GUARD = 0x84e5d9b8                                  # [g_84ca99c0]
PARAM_TYPE = 0x84e5d9b0                             # [g_84ca99b8]

img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
PAC = {0xd503237f: 0xd503201f, 0xd503233f: 0xd503201f, 0xd50323ff: 0xd503201f, 0xd50323bf: 0xd503201f,
       0xd65f0fff: 0xd65f03c0, 0xd65f0bff: 0xd65f03c0}
for lo, hi in list(ENTRIES.values()) + [(0x81236090, 0x81236144), (0x831c2e70, 0x831c2fc0), (0x831c3360, 0x831c3400)]:
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in PAC:
            struct.pack_into('<I', img, a - B, PAC[w])
img0 = bytes(img)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, img0)
uc.mem_map(D, REGION)
uc.mem_map(STK, 0x10000)
uc.mem_map(STUB, 0x1000)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
for w, p in PFN.items():
    uc.mem_write(w, struct.pack('<Q', STUB + 0x10 * p))

st = {}

def rd(a, fmt):
    return struct.unpack('<' + fmt, bytes(uc.mem_read(a, struct.calcsize('<' + fmt))))

def reg(i):
    return uc.reg_read(UC_ARM64_REG_X0 + i) if i < 29 else 0

def xr(i):
    return uc.reg_read([UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2, UC_ARM64_REG_X3][i])

def log(id_, args, r=0, out=(0, 0)):
    a = list(args) + [0] * (12 - len(args))
    st['log'].append((id_, [v & 0xffffffffffffffff for v in a], r & 0xffffffffffffffff, out))

def ret(v=None):
    if v is not None:
        uc.reg_write(UC_ARM64_REG_X0, v & 0xffffffffffffffff)
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))

def q2(a):   # 16 bytes at a as two u64
    return rd(a, 'QQ')

def hook(uc_, addr, size, ud):
    g = st['g']
    x0, x1, x2, x3 = xr(0), xr(1), xr(2), xr(3)
    if addr == PLT_MEMSET:
        uc.mem_write(x0, bytes([x1 & 0xff]) * x2)
        return ret()
    if addr == PLT_GUARD_ACQ:
        return ret(1)
    if addr == PLT_GUARD_REL:
        uc.mem_write(GUARD, b'\x01')
        return ret()
    if addr == PLT_TLS:
        slot = x0 & 0xffffffff
        if slot == st['arena_tls']:
            v = g.choice([0, g.randint(1, 9), g.randint(1, 9) | (g.getrandbits(32) << 32)])
        else:
            lo, hi = st['tls_range']
            v = g.choice([lo, hi, g.randint(lo, hi) if lo <= hi else lo, g.getrandbits(64), 0, hi + 1])
        log(S_TLS, [slot], v)
        return ret(v)
    if addr == PLT_CORE:
        v = g.randint(0, 8)
        log(S_CORE, [], v)
        return ret(v)
    if addr in (RECT1, RECT2):
        W, H = st['grid']
        rect = []
        for lim in (W, H):
            a, b = g.randint(0, lim), g.randint(0, lim)
            if g.random() < 0.15: a, b = max(a, b), min(a, b)   # empty
            rect.append((a, b))
        r = struct.pack('<iiii', rect[0][0], rect[1][0], rect[0][1], rect[1][1])
        v = rd(x2, 'III')
        args = [x0, v[0] | v[1] << 32, v[2]]
        if addr == RECT2:
            rr = rd(x3, 'III')
            args += [rr[0] | rr[1] << 32, rr[2]]
        uc.mem_write(x1, r)
        log(S_RECT1 if addr == RECT1 else S_RECT2, args, 0, struct.unpack('<QQ', r))
        return ret()
    p = (addr - STUB) // 0x10
    if p == S_GATE:
        v = g.choice([0, 1, 1, 3, 2, g.getrandbits(32)])
        log(p, [x0], v)
        return ret(v)
    if p == S_ADJ:
        rec = bytes(uc.mem_read(x1, 0x48))
        kind, = struct.unpack_from('<I', rec, 0)
        view, = struct.unpack_from('<I', rec, 0x20)
        mdl, inst, u18 = struct.unpack_from('<QQQ', rec, 8)
        cam, sph, u38, u40 = struct.unpack_from('<QQQQ', rec, 0x28)
        s = q2(sph)
        new = s
        if g.random() < 0.6:
            new = tuple(g.getrandbits(64) if g.random() < 0.05 else
                        (fbits(g, -40, 40) | fbits(g, -40, 40) << 32) for _ in range(2))
            if g.random() < 0.8:   # a positive radius mostly
                new = (new[0], (new[1] & 0xffffffff) | fbits(g, 0, 12) << 32)
            uc.mem_write(sph, struct.pack('<QQ', *new))
        log(p, [x0, kind | view << 32, mdl, inst, u18, cam, u38, u40, s[0], s[1]], 0, new)
        return ret()
    if p == S_QCOUNT:
        v = g.choice([0, 1, 2, 3, g.randint(0, 4), -1 & 0xffffffff])
        log(p, [x0], v)
        return ret(v)
    if p == S_QOBJ:
        v = D + QOBJ + 0x40 * g.randint(0, 7)
        log(p, [x0, x1 & 0xffffffff], v)
        return ret(v)
    if p in (S_OWNER0, S_OWNER1):
        q = rd(x2, 'QQQQIIiiIIQI')
        # lod_table, camera, sphere (its 4 floats: a stack copy or the instance's), owner, view, bits, min, n, limit,
        # pad, subject, is_instance
        s = q2(q[2])
        v = g.choice([0, 1, 2, 3, 7, g.randint(-3, 20), g.getrandbits(32)])
        log(p, [x0, x1, q[0], q[1], s[0], s[1], q[3], q[4] | q[5] << 32, (q[6] & 0xffffffff) | (q[7] & 0xffffffff) << 32,
                q[8], q[10], q[11]], v)
        return ret(v)
    if p == S_CAST:
        i = (x0 - D - OBJS) // 0x10
        v = D + NODES + 0x80 * (i + 1) if i + 1 < 4 and g.random() < 0.8 else 0
        log(p, [x0, x1], v)
        return ret(v)
    if p == S_ALIGN:
        v = g.choice([1 << g.randint(0, 9), g.randint(0, 0x200), 0, 0x100])
        log(p, [x0], v)
        return ret(v)
    if p == S_FLAGS:
        v = g.choice([0, 4, g.getrandbits(32)])
        log(p, [x0], v)
        return ret(v)
    if p in (S_INVAL, S_FLUSH):
        log(p, [x0, x1, x2])
    elif p in (S_FIN, S_INIT):
        log(p, [x0])
    elif p == S_DEF:
        log(p, [])
    elif p == S_DEV:
        log(p, [x1])
    elif p == S_STOR:
        log(p, [x1, x2, x3 & 0xffffffff])
    return ret()

uc.hook_add(UC_HOOK_CODE, hook, begin=STUB, end=STUB + 0x10 * 16)
for a in (PLT_TLS, PLT_CORE, PLT_MEMSET, PLT_GUARD_ACQ, PLT_GUARD_REL, RECT1, RECT2):
    uc.hook_add(UC_HOOK_CODE, hook, begin=a, end=a)

def bad_mem(uc_, access, addr, size, value, ud):
    sys.stderr.write('bad access %d at %#x size %d, pc %#x lr %#x\n' % (access, addr, size, uc_.reg_read(UC_ARM64_REG_PC),
                                                                     uc_.reg_read(UC_ARM64_REG_X30)))
    sys.stderr.write('regs %s\nlog tail %s\n' % (' '.join('x%d=%x' % (i, uc_.reg_read(UC_ARM64_REG_X0 + i)) for i in range(29)),
                                                st['log'][-3:]))
    return False
uc.hook_add(UC_HOOK_MEM_INVALID, bad_mem)

hits = set()
def cover(uc_, addr, size, ud):
    hits.add(addr)

# ---- value generators ----
def fbits(rng, lo, hi, special=0.0):
    if rng.random() < special:
        return rng.choice([0x7fc00000 | rng.getrandbits(22), 0xffc00000 | rng.getrandbits(22),
                           0x7f800001 | rng.getrandbits(21), 0x7f800000, 0xff800000, 0, 0x80000000,
                           rng.getrandbits(23), 0x7f7fffff, 0xff7fffff])
    return struct.unpack('<I', struct.pack('<f', rng.uniform(lo, hi)))[0]

def F(mem, off, bits):
    struct.pack_into('<I', mem, off, bits)

def put(mem, off, fmt, *v):
    struct.pack_into('<' + fmt, mem, off, *v)

def rotation(rng):
    a, b, c, d = (rng.gauss(0, 1) for _ in range(4))
    n = math.sqrt(a * a + b * b + c * c + d * d) or 1
    a, b, c, d = a / n, b / n, c / n, d / n
    return [[a * a + b * b - c * c - d * d, 2 * (b * c - a * d), 2 * (b * d + a * c)],
            [2 * (b * c + a * d), a * a - b * b + c * c - d * d, 2 * (c * d - a * b)],
            [2 * (b * d - a * c), 2 * (c * d + a * b), a * a - b * b - c * c + d * d]]

def f32(x):
    return struct.unpack('<I', struct.pack('<f', x))[0]

# ---- one case ----
def case(rng, entry):
    mem = bytearray(REGION)
    sp = 0.03 if rng.random() < 0.5 else 0.0   # the share of special floats
    view = rng.choice([0, 0, 1, 2, 3, rng.randint(0, 7)])
    k = rng.choice([0, 0, 1, 2, 3])
    flags = rng.getrandbits(16)
    if rng.random() < 0.7: flags |= 0x10
    flags |= rng.getrandbits(16) << 16 if rng.random() < 0.1 else 0
    count = rng.choice([1, 1, 2, 3, rng.randint(0, 8), -1 & 0xffffffff])
    arena = rng.randint(0, 7)
    st['arena_tls'] = 0x40 + rng.randint(0, 0x30)
    lod_tls = st['arena_tls'] + 1 + rng.randint(0, 5)

    # the model and its objects
    put(mem, MODEL + 0x00, 'Q', D + MVT)
    put(mem, MODEL + 0x12, 'H', rng.getrandbits(16) | (4 if rng.random() < 0.4 else 0))
    put(mem, MODEL + 0x17, 'B', rng.choice([1, 2, 3, 4, 5, 6, 7, 8, 0, rng.getrandbits(8)]))
    put(mem, MODEL + 0x38, 'Q', D + PARAMS)
    put(mem, MODEL + 0x40, 'Q', D + LODT)
    put(mem, MODEL + 0x48, 'Q', D + ISET)
    put(mem, MODEL + 0x88, 'Q', D + SCENE if rng.random() < 0.7 else 0)
    put(mem, MODEL + 0x90, 'Q', D + QVT)
    put(mem, MODEL + 0xf4, 'H', rng.choice([0, 1, 1, 2, 3]))
    put(mem, MODEL + 0x158, 'Q', D + QOBJ_ARR)
    put(mem, MVT + 0x1e8, 'Q', QCOUNT_DEFAULT if rng.random() < 0.6 else STUB + 0x10 * S_QCOUNT)
    put(mem, MVT + 0x1f0, 'Q', QOBJ_DEFAULT if rng.random() < 0.6 else STUB + 0x10 * S_QOBJ)
    put(mem, QVT + 0x00, 'Q', STUB + 0x10 * S_ADJ)
    put(mem, QVT + 0x10, 'Q', GATE_ONE if rng.random() < 0.6 else STUB + 0x10 * S_GATE)
    put(mem, PARAMS + 0x22, 'B', k)
    put(mem, PARAMS + 0x2c, 'I', rng.getrandbits(32))
    for j in range(8):
        put(mem, QOBJ_ARR + 8 * j, 'Q', D + QOBJ + 0x40 * j)
        put(mem, QOBJ + 0x40 * j + 0x24, 'II', rng.getrandbits(32), rng.getrandbits(32))
    for v in range(8):   # the LOD tables
        t = LODT + 0x100 * v
        F(mem, t + 0, fbits(rng, -20, 80, sp))
        F(mem, t + 8, fbits(rng, 0, 0.5, sp))
        put(mem, t + 0x4c, 'B', rng.choice([0, 1, 2, 3, 4, 8, 0xff, rng.getrandbits(8)]))
    for i in range(0x40):
        put(mem, FORCED + i, 'B', rng.choice([0, 1, 2, 3, 5, 0xff, rng.getrandbits(8)]))

    # the instance set
    n_inst = rng.choice([0, 1, 2, 3, 4, 6, 8, rng.randint(1, 8)])
    vcount = rng.choice([8, 8, view + 1, view, rng.randint(0, 8)])
    put(mem, ISET + 0x10, 'Q', D + INST_ARR)
    put(mem, ISET + 0x24, 'H', n_inst)
    put(mem, ISET + 0x30, 'I', vcount)
    put(mem, ISET + 0x38, 'Q', D + VLISTS)
    for i in range(0x80):
        mem[VLISTS + i] = rng.getrandbits(8)
    rot = rotation(rng)
    tr = [rng.uniform(-30, 30) for _ in range(3)]
    for i in range(8):
        put(mem, INST_ARR + 8 * i, 'Q', D + INST + 0x100 * (i if rng.random() < 0.9 else rng.randint(0, 7)))
        a = INST + 0x100 * i
        fl = rng.getrandbits(16)
        fl = (fl | 0x40) if rng.random() < 0.9 else (fl & ~0x40)
        fl = (fl | 0x01) if rng.random() < 0.9 else (fl & ~0x01)
        put(mem, a + 0x08, 'Q', D + RECS + 0x200 * i)
        put(mem, a + 0x10, 'Q', D + LODBUF + 0x100 * rng.randint(0, 1))
        put(mem, a + 0x18, 'Q', D + RES + 0x80 * i)
        put(mem, a + 0x28, 'Q', D + SPH + 0x10 * i)
        put(mem, a + 0x6c, 'I', rng.getrandbits(32))
        vm = rng.getrandbits(32)
        vm = (vm | 1 << view) if rng.random() < 0.9 else (vm & ~(1 << view))
        put(mem, a + 0x70, 'I', vm)
        put(mem, a + 0x78, 'Q', rng.getrandbits(64))
        put(mem, a + 0x80, 'I', rng.getrandbits(32))
        put(mem, a + 0x84, 'H', rng.randint(0, 3))
        put(mem, a + 0x86, 'H', fl)
        put(mem, a + 0x88, 'H', rng.getrandbits(16))
        put(mem, a + 0x90, 'Q', rng.getrandbits(64))
        # the sphere: a view-space point in or near the frustum, back to world space
        z = rng.uniform(-60, 8)
        px, py = rng.uniform(-1.3, 1.3) * (abs(z) + 2), rng.uniform(-1.3, 1.3) * (abs(z) + 2)
        p = [px - tr[0], py - tr[1], z - tr[2]]
        w = [sum(rot[r][c] * p[r] for r in range(3)) for c in range(3)]
        s = SPH + 0x10 * i
        for c in range(3):
            F(mem, s + 4 * c, fbits(rng, -1, 1, sp) if rng.random() < 0.02 else f32(w[c]))
        F(mem, s + 12, fbits(rng, 0, 10, sp) if rng.random() < 0.9 else fbits(rng, -3, 0))
        # the view records
        for v in range(8):
            r = RECS + 0x200 * i + 0x40 * v
            own = rng.random() < 0.8
            put(mem, r + 0x00, 'Q', D + r + 0x14 if own else D + FORCED + rng.randint(0, 0x3f))
            put(mem, r + 0x08, 'I', rng.getrandbits(32))
            F(mem, r + 0x0c, fbits(rng, -5, 5, sp))
            F(mem, r + 0x10, fbits(rng, -5, 5, sp))
            put(mem, r + 0x14, 'BBB', rng.getrandbits(8), rng.getrandbits(8),
                rng.getrandbits(8) | (1 if rng.random() < 0.1 else 0) if rng.random() < 0.3 else
                rng.getrandbits(8) & ~1)
            put(mem, r + 0x18, 'Q', rng.choice([0, D + BLOCKS + 0x80 * rng.randint(0, 7)]))
            put(mem, r + 0x20, 'Q', rng.choice([0, D + BLOCKS + 0x80 * rng.randint(0, 7),
                                                 D + BLOCKS + 0x80 * rng.randint(0, 7)]))
            put(mem, r + 0x28, 'I', rng.choice([0, rng.randint(0, 8), rng.randint(0, 20)]))
            put(mem, r + 0x2c, 'I', rng.choice([0, rng.randint(0, 8), rng.randint(0, 3)]))
            put(mem, r + 0x30, 'Q', rng.getrandbits(64))
            F(mem, r + 0x38, fbits(rng, 0, 1))
            put(mem, r + 0x3c, 'I', rng.getrandbits(32))

    # the view record R and the view V
    put(mem, R + 0x00, 'Q', D + V)
    put(mem, R + 0x08, 'Q', D + PARAMS)
    put(mem, R + 0x10, 'I', rng.getrandbits(32))
    put(mem, R + 0x14, 'I', rng.getrandbits(32))
    put(mem, R + 0x18, 'BBBB', *(rng.getrandbits(8) for _ in range(4)))
    F(mem, R + 0x1c, rng.choice([0xff7fffff, fbits(rng, -50, 10, sp)]))
    F(mem, R + 0x20, fbits(rng, 0, 1))
    put(mem, R + 0x24, 'I', rng.choice([rng.getrandbits(32), rng.getrandbits(32) | 1, 3, 1, 0x1e3, 0x20, 0]))
    F(mem, R + 0x28, rng.choice([0, fbits(rng, 0, 4, sp)]))
    put(mem, R + 0x2c, 'B', rng.choice([0, 0, 1, 2, 3, rng.getrandbits(8)]))
    put(mem, R + 0x30, 'I', rng.getrandbits(32))
    put(mem, V + 0x00, 'H', view)
    F(mem, V + 0x04, fbits(rng, -60, 10, sp))
    F(mem, V + 0x08, rng.choice([f32(-1000.0), fbits(rng, -100, 10, sp)]))
    for kk in range(4):
        put(mem, V + 0x18 + 8 * kk, 'Q', D + CAMS + 0x300 * kk)
        c = CAMS + 0x300 * kk
        h, vv = rng.uniform(0.3, 1.2), rng.uniform(0.3, 1.2)
        planes = [(math.cos(h), 0, math.sin(h)), (-math.cos(h), 0, math.sin(h)), (0, math.cos(vv), math.sin(vv)),
                  (0, -math.cos(vv), math.sin(vv))]
        for j, (nx, ny, nz) in enumerate(planes):
            for e, val in enumerate((nx, ny, nz, rng.choice([0.0, rng.uniform(-2, 2)]))):
                F(mem, c + 0x08 + 0x10 * j + 4 * e, fbits(rng, -1, 1, sp) if rng.random() < 0.02 else f32(val))
        for row in range(3):
            for e in range(3):
                F(mem, c + 0xa8 + 0x10 * row + 4 * e, fbits(rng, -1, 1, sp) if rng.random() < 0.01 else f32(rot[row][e]))
            F(mem, c + 0xa8 + 0x10 * row + 12, f32(tr[row]) if rng.random() < 0.98 else fbits(rng, -9, 9, sp))
        F(mem, c + 0x1c8, fbits(rng, 0.05, 3, sp))
        F(mem, c + 0x1e0, fbits(rng, 0.4, 3, sp))
    put(mem, V + 0x818, 'Q', D + OCC if rng.random() < 0.85 else 0)
    st['grid'] = occluder(rng, mem, sp)

    # the arena
    for s in range(10):
        put(mem, ARENA + 0x18 * s, 'IIIIQ', rng.randint(0, 100), rng.randint(0, 300), rng.randint(0, 100),
            rng.getrandbits(32), rng.randint(0, 100) | (rng.getrandbits(32) << 32))
    put(mem, ARENA + 0x18 * arena + 0x10, 'Q', D + ENTRIES_AREA if rng.random() < 0.85 else 0)
    for i in range(0x200):
        mem[ENTRIES_AREA + i] = rng.getrandbits(8)

    # the instance buffers (the LOD flush)
    for b in range(2):
        a = LODBUF + 0x100 * b
        put(mem, a + 0x00, 'Q', D + LBVT + 0x40 * b)
        put(mem, LBVT + 0x40 * b + 0x28, 'Q', rng.choice([DEFAULT_ALIGN, FIELD_ALIGN, STUB + 0x10 * S_ALIGN]))
        put(mem, a + 0x18, 'Q', D + LODMAP)
        put(mem, a + 0x20, 'Q', rng.getrandbits(64))
        put(mem, a + 0x30, 'Q', rng.choice([D + MP_LOD, D + MP_LOD, 0]))
        put(mem, a + 0x40, 'I', rng.choice([rng.randint(1, 0x200), rng.randint(1, 0x40), 1]))
        put(mem, a + 0x48, 'H', rng.getrandbits(16))
        put(mem, a + 0x4a, 'B', rng.getrandbits(8))
        put(mem, a + 0x88, 'I', rng.choice([1 << rng.randint(0, 9), rng.randint(0, 0x200), 0]))
    put(mem, MEMBER + 0xa0, 'Q', D + MEMBER + 0x100)
    put(mem, MEMBER + 0x100, 'Q', D + MEMBER + 0x180)
    put(mem, MEMBER + 0x180 + 0x64, 'I', rng.randint(0, 0x100))

    # the query pool (as hr/port/tests/cull_bookkeeping)
    frame = rng.choice([rng.randint(2, 100), rng.getrandbits(32), 0, 1])
    put(mem, FRAME + 0xc, 'I', frame)
    cap = rng.choice([rng.randint(0, 0x400), rng.randint(0, 16), 0xffffffff, 0])
    cursor = rng.choice([rng.randint(0, 0x400), rng.randint(0, cap) if cap < 0x1000 else 0, 0xfffffff0, cap])
    put(mem, POOL + 0x08, 'I', cap)
    for i in range(3):
        put(mem, POOL + 0x0c + 4 * i, 'I', rng.choice([rng.getrandbits(32), rng.randint(0, 0x400),
                                                       (cursor + rng.randint(-4, 40)) & 0xffffffff]))
    put(mem, POOL + 0x18, 'I', cursor)
    ring = rng.choice([rng.randint(1, 10), 0, rng.randint(1, 3), 0xffffffff])
    index = rng.choice([rng.randint(0, 12), rng.getrandbits(32)])
    for i in range(3):
        put(mem, POOL + 0xdc + 4 * i, 'I', rng.choice([index, rng.getrandbits(32), rng.randint(0, 12)]))
    put(mem, POOL + 0xd8, 'I', ring)
    put(mem, POOL + 0xe8, 'I', index)
    put(mem, POOL + 0x138, 'I', rng.choice([rng.randint(0, 5), rng.getrandbits(32)]))
    put(mem, POOL + 0x128, 'I', rng.choice([rng.randint(0, 8), 8, 0]))
    put(mem, POOL + 0x130, 'Q', D + BLOCKS)
    put(mem, POOL + 0x68, 'I', rng.choice([rng.randint(0, 0x600), 0, 0x600]))
    put(mem, POOL + 0x70, 'Q', rng.choice([D + FLAGS, D + FLAGS, 0]))
    put(mem, POOL + 0x30, 'Q', rng.getrandbits(64))
    put(mem, POOL + 0x38, 'Q', D + MPQ)
    put(mem, POOL + 0x20, 'I', rng.getrandbits(32))
    put(mem, POOL + 0xec, 'I', rng.getrandbits(32))
    put(mem, POOL + 0xf0, 'I', rng.getrandbits(32))
    put(mem, MPQ + 0x100, 'Q', D + REPORTS)
    put(mem, MPQ + 0x10c, 'I', rng.getrandbits(32))
    put(mem, MPQ + 0x110, 'Q', rng.choice([D + MPQ_BASE, 0]))
    put(mem, MPQ_BASE + 0x18, 'Q', rng.getrandbits(64))
    put(mem, DEVICE + 0x170, 'Q', rng.getrandbits(64))
    put(mem, LIVE + 0xd34, 'I', rng.getrandbits(32))
    for b in range(8):
        a = BLOCKS + 0x80 * b
        put(mem, a + 0x08, 'I', rng.getrandbits(32))
        put(mem, a + 0x0c, 'HBB', rng.choice([rng.randint(0, 16), rng.randint(0, 4)]), rng.getrandbits(8),
            rng.randint(0, 3))
        put(mem, a + 0x11, 'B', rng.getrandbits(8))
        put(mem, a + 0x18, 'I', rng.choice([rng.randint(0, 0x600), 0, 0x600]))
        put(mem, a + 0x20, 'Q', D + FLAGS + rng.randint(0, 0x600))
        put(mem, a + 0x28, 'I', rng.choice([0, rng.randint(1, 20), rng.getrandbits(32)]))
        put(mem, a + 0x2c, 'I', rng.choice([(frame - 2) & 0xffffffff] * 3 + [frame, rng.getrandbits(32)]))
        put(mem, a + 0x30, 'Q', rng.randint(0, 0x2c00) & ~7)
        put(mem, a + 0x38, 'I', rng.getrandbits(32))
        put(mem, a + 0x40, 'Q', rng.choice([D + MPQ, D + MPQ, 0]))
        put(mem, a + 0x48, 'Q', D + POOL + 0x28)
    for i in range(0x1000):
        mem[FLAGS + i] = rng.choice([0, 1, rng.getrandbits(8)])
    for i in range(0, 0x4000, 8):
        put(mem, REPORTS + i, 'Q', rng.choice([0, rng.getrandbits(64), rng.getrandbits(8)]))

    lod_owner(rng, mem, sp, lod_tls)

    # K: the read-back records ([K+0x138], 0x5548 each, at K+0x1000) and queues, the cascade context
    nrec = rng.choice([0, 1, 2, 3, 3])
    put(mem, K + 0x130, 'I', nrec)
    put(mem, K + 0x138, 'Q', D + K + 0x1000)
    for r in range(max(nrec, 1)):
        a = K + 0x1000 + 0x5548 * r
        put(mem, a + 0x54dc, 'H', rng.getrandbits(16) | (0x600 if rng.random() < 0.6 else 0))
        put(mem, a + 0x54e1, 'B', rng.randint(0, 3))
        # the queues inline at +0x54e8 + 0x18 q (+0 capacity, +8 entries, +0x10 counter)
        for q in range(4):
            put(mem, a + 0x54e8 + 0x18 * q, 'I', rng.choice([0, 1, 4, 8, 16]))
            put(mem, a + 0x54e8 + 0x18 * q + 0x08, 'Q', D + QENT + 0x400 * r + 0x100 * q)
            put(mem, a + 0x54e8 + 0x18 * q + 0x10, 'I', rng.choice([0, 1, 3, 7, 15, 16]))
    for i in range(0xc00):
        mem[QENT + i] = rng.getrandbits(8)
    C = K + 0xae0
    put(mem, C + 0x278, 'I', rng.choice([0, 1, 2, 2]))
    put(mem, C + 0x280, 'Q', D + SETS)
    for c in range(8):
        F(mem, C + 0x2a8 + 8 * c, fbits(rng, -0.5, 2, sp))
    for s in range(2):
        a = SETS + 0x15d0 * s
        put(mem, a + 0x250, 'I', rng.choice([0, 1, 2, 3, 4, 4, 0x80000000]))
        put(mem, a + 0x388, 'I', rng.choice([0, 1, 2, 4]))
        put(mem, a + 0x390, 'Q', D + PLANES)
    for e in range(4):
        a = PLANES + 0x628 * e
        put(mem, a + 0x490, 'I', rng.choice([0, 1, 4, 6, 24, 30, 0xffffffff]))
        for j in range(24):
            nx, ny, nz = (rng.gauss(0, 1) for _ in range(3))
            n = math.sqrt(nx * nx + ny * ny + nz * nz) or 1
            for i_, val in enumerate((nx / n, ny / n, nz / n, rng.uniform(-30, 60))):
                F(mem, a + 0x494 + 0x10 * j + 4 * i_, fbits(rng, -1, 1, sp) if rng.random() < 0.02 else f32(val))
    if entry == 111 and rng.random() < 0.6:
        mem[R + 0x1b] |= 0x40

    # the image's cells
    globs = [(0x84ea2998, struct.pack('<Q', D + ARENA)), (0x84e9f7ac, struct.pack('<I', st['arena_tls'])),
             (0x84ea25f0, struct.pack('<Q', D + MEMBER)), (0x84e9fc78, struct.pack('<Q', D + FRAME)),
             (0x84ea2cc8, struct.pack('<Q', D + POOL)), (0x84e9f6c8, struct.pack('<Q', D + DEVICE)),
             (0x84e9fca8, struct.pack('<Q', D + LIVE)), (0x84ea2fe0, struct.pack('<Q', D + TLSR)),
             (0x84e9f668, struct.pack('<Q', D + TLSS))]
    ownerless = 1 if rng.random() < 0.8 else rng.choice([0, 2, rng.getrandbits(8)])
    globs.append((0x84ea2cd0, bytes([ownerless])))
    globs.append((GUARD, bytes([1 if rng.random() < 0.9 else 0])))
    args = (D + MODEL, D + R, count, D + K, flags, arena)
    return mem, globs, args, ownerless

def occluder(rng, mem, sp):
    W = rng.choice([3, 7, 15, 31, rng.randint(0, 31)])
    H = rng.choice([3, 7, 15, 31, rng.randint(0, 31)])
    stride = W + 1
    put(mem, OCC + 0x000, 'I', rng.getrandbits(32))
    put(mem, OCC + 0x5c0, 'i', stride)
    F(mem, OCC + 0x5c8, fbits(rng, -2, 5, sp))
    put(mem, OCC + 0x5d0, 'HH', W, H)
    for e, (lo, hi) in enumerate(((W / 2 - 1, W / 2 + 1), (H / 2 - 1, H / 2 + 1))):
        F(mem, OCC + 0x5d4 + 4 * e, fbits(rng, lo, hi, sp))
        F(mem, OCC + 0x5dc + 4 * e, fbits(rng, lo, hi, sp))
    put(mem, OCC + 0x668, 'Q', D + DCELLS)
    F(mem, OCC + 0x6a0, fbits(rng, -5, 40, sp))
    levels = rng.choice([0, 1, 2, 3, 4])
    top = rng.choice([levels - 1, levels - 1, -1, rng.randint(-1, 4)])
    first, cells = 0, 0
    for l in range(levels):
        rs = (W >> (l + 1)) + 1
        rows = (H >> (l + 1)) + 1
        put(mem, LEVELS + 6 * l, 'HHH', rs, rng.getrandbits(16), first)
        first += rs * rows
    npc = min(first, 0x200)
    put(mem, OCC + 0x6b0, 'I', rng.choice([npc, npc, rng.randint(0, npc)]))
    put(mem, OCC + 0x6b8, 'Q', D + PCELLS)
    put(mem, OCC + 0x6c0, 'I', rng.choice([levels, levels, rng.randint(0, 4)]))
    put(mem, OCC + 0x6c8, 'Q', D + LEVELS)
    put(mem, OCC + 0x6da, 'b', top)
    put(mem, OCC + 0x6de, 'B', rng.choice([0, 0, 0, 1, 2]))
    for i in range(0x200):
        a = PCELLS + 12 * i
        F(mem, a, fbits(rng, -5, 70, sp))
        F(mem, a + 4, fbits(rng, -5, 70, sp))
        put(mem, a + 8, 'B', rng.choice([0, 0, 1, 2, 3, rng.getrandbits(8)]))
    for i in range(0x400):
        a = DCELLS + 8 * i
        F(mem, a, fbits(rng, -5, 70, sp))
        put(mem, a + 4, 'BBBB', *(rng.getrandbits(8) for _ in range(4)))
    return W, H

def lod_owner(rng, mem, sp, lod_tls):
    put(mem, SCENE + 0x000, 'Q', D + SVT)
    put(mem, SVT + 0, 'Q', SCENE_VF0 if rng.random() < 0.9 else STUB + 0x10 * S_OWNER0)
    put(mem, SVT + 8, 'Q', SCENE_VF1 if rng.random() < 0.9 else STUB + 0x10 * S_OWNER1)
    put(mem, SCENE + 0xd50, 'Q', D + SPAR)
    put(mem, SPAR + 0x150, 'Q', D + NODES)
    F(mem, SCENE + 0xd84, fbits(rng, -10, 10, sp))
    F(mem, SCENE + 0xd88, rng.choice([0, fbits(rng, 0.3, 1.5, sp)]))
    F(mem, SCENE + 0xd8c, fbits(rng, -20, 120, sp))
    F(mem, SCENE + 0xd90, fbits(rng, 0, 3, sp))
    put(mem, SCENE + 0xe20, 'Q', rng.getrandbits(64) & ~(1 << 22) | ((1 << 22) if rng.random() < 0.5 else 0))
    put(mem, SCENE + 0xe30, 'I', rng.getrandbits(32) & ~8 | (8 if rng.random() < 0.1 else 0))
    put(mem, SCENE + 0xe36, 'B', sum(1 << b for b in range(4, 8) if rng.random() < 0.1) | rng.getrandbits(4))
    F(mem, SCENE + 0x1510, fbits(rng, 200, 1200, sp))
    F(mem, SCENE + 0x1514, fbits(rng, 0.5, 2, sp))
    for i in range(4):
        F(mem, SCENE + 0x1518 + 4 * i, fbits(rng, 0.2, 3, sp))
    for i in range(4):
        n = NODES + 0x80 * i
        put(mem, n + 0x10, 'Q', rng.choice([1, 1, 0, rng.getrandbits(64)]))
        put(mem, n + 0x18, 'Q', D + LINKS + 0x10 * i if rng.random() < 0.9 else 0)
        gen = rng.getrandbits(32)
        put(mem, n + 0x20, 'I', gen)
        F(mem, n + 0x40, fbits(rng, 0.5, 2, sp))
        F(mem, n + 0x50, fbits(rng, 1, 40, sp))
        F(mem, n + 0x54, fbits(rng, -10, 10, sp))
        for o in (0x5a, 0x5b, 0x5d):
            put(mem, n + o, 'B', rng.getrandbits(8) & ~1 | (1 if rng.random() < 0.4 else 0))
        put(mem, LINKS + 0x10 * i, 'Q', D + OBJS + 0x10 * i if rng.random() < 0.9 else 0)
        put(mem, LINKS + 0x10 * i + 0xc, 'I', gen if rng.random() < 0.85 else rng.getrandbits(32))
        put(mem, OBJS + 0x10 * i, 'Q', D + OVT)
    put(mem, OVT, 'Q', STUB + 0x10 * S_CAST)
    # the resources
    put(mem, OWNER + 0xa0, 'Q', D + LOADED)
    put(mem, LOADED, 'B', 1 if rng.random() < 0.9 else 0)
    for k in range(8):
        a = STATES + 0x200 * k
        put(mem, a + 0x04, 'B', rng.getrandbits(8))
        put(mem, a + 0x0e, 'B', rng.getrandbits(8))
        put(mem, a + 0x10, 'I', rng.choice([0xe, 0xe, 8, 8, 7, rng.randint(0, 15)]))
        put(mem, a + 0x30, 'Q', rng.choice([0, 1, rng.getrandbits(64)]))
        put(mem, a + 0xdb, 'B', rng.choice([0, 1, 1, 2, 6, 6, rng.randint(0, 9)]))
        put(mem, a + 0x163, 'B', rng.choice([0, 1, 2, 6, rng.randint(0, 9)]))
    def state():
        return D + STATES + 0x200 * rng.randint(0, 7) if rng.random() < 0.9 else 0
    for i in range(8):
        put(mem, RES + 0x80 * i + 0x68, 'Q', D + SLOTS + 0x80 * i if rng.random() < 0.95 else 0)
        s = SLOTS + 0x80 * i
        put(mem, s + 0x00, 'Q', D + OWNER if rng.random() < 0.95 else 0)
        put(mem, s + 0x08, 'Q', D + HND + 0x80 * i if rng.random() < 0.95 else 0)
        put(mem, s + 0x3c, 'I', rng.getrandbits(32) | (0x10000 if rng.random() < 0.85 else 0))
        h = HND + 0x80 * i
        put(mem, h + 0x00, 'Q', D + UNIT + 0x400 * rng.randint(0, 1) if rng.random() < 0.95 else 0)
        put(mem, h + 0x08, 'B', rng.getrandbits(8) | (0x0a if rng.random() < 0.85 else 0))
        put(mem, h + 0x10, 'Q', state())
        put(mem, h + 0x18, 'I', rng.choice([0, 1, 1, 2]))
        put(mem, h + 0x20, 'Q', rng.choice([0, 0, 5]))
        nd = rng.choice([0, 0, 1, 2, 3])
        put(mem, h + 0x30, 'i', nd)
        put(mem, h + 0x38, 'Q', D + DEPS + 0x100 * i)
        for d in range(nd):
            e = DEPS + 0x100 * i + 0x28 * d
            put(mem, e + 0x00, 'B', rng.getrandbits(8) | (0x0a if rng.random() < 0.85 else 0))
            put(mem, e + 0x08, 'Q', state())
            put(mem, e + 0x10, 'I', rng.choice([0, 1, 1, 2]))
            put(mem, e + 0x18, 'Q', rng.choice([0, 0, 5]))
    for u in range(2):
        a = UNIT + 0x400 * u
        put(mem, a + 0x78, 'Q', D + a + 0x100 if rng.random() < 0.95 else 0)
        put(mem, a + 0x100 + 0x18, 'Q', D + a + 0x200 if rng.random() < 0.95 else 0)
        q = a + 0x200
        put(mem, q + 0x38, 'i', rng.choice([0, 1, 2, 3, rng.randint(-2, 9)]))
        put(mem, q + 0x3c, 'B', rng.choice([1, 0, 0, 2]))
        F(mem, q + 0x40, fbits(rng, 0, 3, sp))
        F(mem, q + 0x44, fbits(rng, 0, 3, sp))
        for j in range(15):
            F(mem, q + 0x48 + 4 * j, fbits(rng, -0.1, 2, sp) if rng.random() < 0.9 else fbits(rng, 0, 1e-7))
        put(mem, q + 0x84, 'B', 0xff if rng.random() < 0.8 else rng.choice([0, 1, 2, 5, rng.getrandbits(8)]))
        put(mem, q + 0x87, 'B', rng.choice([0, 1, 2, 3, 4, rng.getrandbits(8)]))
        put(mem, q + 0x88, 'I', rng.getrandbits(32) & ~(7 << 22) | sum(1 << b for b in (22, 23, 24) if rng.random() < 0.4))
    lo = rng.choice([0, 0x100, rng.getrandbits(32)])
    hi = rng.choice([lo + 0x100, lo, lo - 1 if lo else 0, 0xffffffffffffffff])
    put(mem, TLSR + 0x98, 'QQ', lo, hi)
    st['tls_range'] = (lo, hi)
    put(mem, TLSS + 0x48, 'I', lod_tls)

def run_case(entry, mem, globs, args, gseed, cover_on):
    uc.mem_write(D, bytes(mem))
    for a, b in globs:
        uc.mem_write(a, b)
    st['log'] = []
    st['g'] = random.Random(gseed)
    for i, v in enumerate(args):
        uc.reg_write(UC_ARM64_REG_X0 + i, v)
    uc.reg_write(UC_ARM64_REG_SP, STK + 0x8000)
    uc.reg_write(UC_ARM64_REG_X29, STK + 0x8000)
    uc.reg_write(UC_ARM64_REG_X30, END)
    uc.ctl_flush_tb()
    h = None
    if cover_on:
        lo, hi = ENTRIES[entry]
        h = uc.hook_add(UC_HOOK_CODE, cover, begin=lo, end=hi - 4)
    try:
        uc.emu_start(ENTRIES[entry][0], END, count=2000000)
    finally:
        if h is not None: uc.hook_del(h)
    assert uc.reg_read(UC_ARM64_REG_PC) == END, hex(uc.reg_read(UC_ARM64_REG_PC))
    return uc.reg_read(UC_ARM64_REG_X0), list(st['log']), bytes(uc.mem_read(D, REGION))

def segments(before, after=None, blk=16):
    out = []
    for o in range(0, REGION, blk):
        a = (after or before)[o:o + blk]
        if (after is None and any(a)) or (after is not None and a != before[o:o + blk]):
            if out and out[-1][0] + len(out[-1][1]) == o:
                out[-1] = (out[-1][0], out[-1][1] + a)
            else:
                out.append((o, a))
    return out

# planted mutations: (entry, address, xor mask on the instruction word)
MUTS = [
    (79, 0x81235c18, 0x1),           # b.gt -> b.le (the occluder path's near test)
    (79, 0x81235c5c, 0x1),           # b.pl -> b.mi (the occluder path's plane max)
    (79, 0x81235c10, 1 << 16),       # fsub s3, s3, s0 -> other operand register (the near distance)
    (79, 0x81235b9c, 1 << 22),       # ldset -> another atomic (the pool status)
    (111, 0x83648524, 0x1),          # b.mi -> b.pl (the cascade plane test)
    (111, 0x836484cc, 0x1),          # b.pl -> b.mi (the cascade skip limit)
    (111, 0x83648ca8, 1 << 5),       # mov w9, #0x54dc -> #0x54dd (the read-back record's flags)
    (111, 0x8364945c, 1 << 22),      # ldset -> another atomic (the pool status)
]

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 1500
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    entry = int(sys.argv[4]) if len(sys.argv) > 4 else 79
    out.write(struct.pack('<II', n, entry))
    keep = []
    for c in range(n):
        mem, globs, args, ownerless = case(rng, entry)
        gseed = rng.getrandbits(64)
        x0, lg, after = run_case(entry, mem, globs, args, gseed, True)
        if c < 300: keep.append(((entry, mem, globs, args, gseed, False), (x0, lg, after)))
        out.write(struct.pack('<6QBI', *args, ownerless, st['arena_tls']))
        segs = segments(bytes(mem))
        out.write(struct.pack('<I', len(segs)))
        for o, b in segs:
            out.write(struct.pack('<II', o, len(b))); out.write(b)
        out.write(struct.pack('<QI', x0, len(lg)))
        for id_, a, r, o in lg:
            out.write(struct.pack('<I12QQ2Q', id_, *a, r, *o))
        segs = segments(bytes(mem), after)
        out.write(struct.pack('<I', len(segs)))
        for o, b in segs:
            out.write(struct.pack('<II', o, len(b))); out.write(b)
    lo, hi = ENTRIES[entry]
    rng_ = set(range(lo, hi, 4))
    miss = sorted(rng_ - hits)
    print('coverage: %d / %d' % (len(rng_ & hits), len(rng_)), file=sys.stderr)
    print('unreached: ' + (' '.join('%x' % a for a in miss) or 'none'), file=sys.stderr)
    muts = [(a, m) for e, a, m in MUTS if e == entry]
    caught = 0
    for addr, mask in muts:
        w = struct.unpack_from('<I', img0, addr - B)[0]
        uc.mem_write(addr, struct.pack('<I', w ^ mask))
        def differs(a, res):
            try: return run_case(*a) != res
            except (UcError, AssertionError): return True
        if any(differs(a, res) for a, res in keep): caught += 1
        else: print('mutation not caught: %x' % addr, file=sys.stderr)
        uc.mem_write(addr, struct.pack('<I', w))
    print('engine mutations: %d / %d' % (caught, len(muts)), file=sys.stderr)

if __name__ == '__main__':
    main()
