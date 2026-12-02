# Runs render_job_record's job mask and its inline record loop under unicorn and writes the cases with the engine's
# results for host_libs.cpp:
#   kind 0: the job mask, 0x80085bac..0x80085d30 (with its side blocks 0x80086c58, 0x80086fe8, 0x80086f68..0x80086f90,
#           0x80086fa8, 0x800865e8, 0x80087000, 0x800873cc..): entered with x27 = the pass, x20 = the pass word,
#           x25 = [sp+0xc8] = the key, x26 = the queue, x28 = the job and the context at sp+0x108; stopped at
#           0x80085d30 (x9 the mask, w21 the draw flags). Logged: the two state calls (pfn_nvnCommandBufferSetLineWidth,
#           SetPointSize: s0) and the key's delegate check (its isNoDummy: the empty delegate's, the bound one's or
#           another, called: a logging stub returning the case's bit).
#   kind 1: the kSel40 clone (the inline record loop with the default drawer's material bind and path choice),
#           0x8008663c..0x80086694, entered with w1 the count, x25 the records, w24 = [sp+0xd0] the item mask,
#           w21 = [sp+0xa4] the draw flags. Logging stubs: the state group block 0x80087cb4 (-> 0x80087490; sets
#           ctx+0x5b) and the class block 0x80087810 (-> 0x800874ac; sets ctx+0x5a), a model's blocks-per-view vfunc
#           when not the default, a non-default drawer (blr), draw_material_bind 0x8008fc00 (the case's bit),
#           occl_gating_a / b / c, draw_mesh_submesh_range 0x8029fef0, the NVN procs ResetCounter, ReportCounter,
#           BufferGetAddress, SetGeometryProcessingMode, CallCommands, DrawMeshTasks ([g_84ca2dd8]'s word 0: every op
#           through its proc). The items' path flags choose the whole mesh or the stored list (the per-view list, the
#           occluder and run paths are not generated: their draws are inline here and ported elsewhere).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/job_record/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 kind, u32 k, k x u64 inputs (the layout in host_libs.cpp), u32 m log entries (u32 id,
# 3 x u64), then kind 0: u32 mask, u32 draw flags, u32 ctx flags, u8 first view; kind 1: u8 class, u8 group,
# u8 geometry mode, u32 ctx flags, s32 triangles, per model per view: u32 dirty length, the dirty bytes.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
def q(a): return struct.unpack_from('<Q', img, a - B)[0]
def bra(at, to): struct.pack_into('<I', img, at - B, 0x14000000 | (((to - at) >> 2) & 0x3ffffff))
def ret(at): struct.pack_into('<I', img, at - B, 0xd65f03c0)
# the job mask
MASK_ENTRY, MASK_END = 0x80085bac, 0x80085d30
DUMMY_NODUMMY, BOUND_NODUMMY = q(0x84cb5da8), q(0x84ca9d48)
PFN_LINE, PFN_POINT = q(0x84cadae0), q(0x84cae818)
# the inline loop
LOOP_ENTRY, LOOP_END = 0x8008663c, 0x80086694
GROUP_AT, CLASS_AT = 0x80087cb4, 0x80087810
bra(GROUP_AT, 0x80087490); bra(CLASS_AT, 0x800874ac)
MATERIAL, GATE_A, GATE_B, GATE_C, SUBMESH_RANGE = 0x8008fc00, 0x83607fc0, 0x83607730, 0x83607e80, 0x8029fef0
for a in (MATERIAL, GATE_A, GATE_B, GATE_C, SUBMESH_RANGE): ret(a)
DEF_BPV, DEF_DRAW = q(0x84ca30f8), q(0x84cb5dc0)
DIRTY_WORD = q(0x84ca2dd8)
PFN_RESET, PFN_REPORT, PFN_ADDR = q(0x84cadad0), q(0x84cadad8), q(0x84ca9c40)
PFN_GEOM, PFN_CALL, PFN_TASKS = q(0x84cae798), q(0x84cadab0), q(0x84cae7a0)

DATA, STK, STUB, CMD = 0x10000000, 0x20000000, 0x30000000, 0x30100000
STUBS = [STUB + 4 * i for i in range(16)]
(S_LINE, S_POINT, S_NODUMMY, S_BPV, S_DRAW, S_RESET, S_REPORT, S_ADDR, S_GEOM, S_CALL, S_TASKS) = STUBS[:11]
NV, NM, NI, NR, NS, NL = 4, 3, 5, 8, 3, 16
GPU = 0x1000000000

def mapped():
    uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
    uc.mem_map(B, (len(img) + 0xfff) & ~0xfff); uc.mem_write(B, bytes(img))
    for base in (DATA, STK): uc.mem_map(base, 0x100000)
    uc.mem_map(STUB, 0x200000)
    for a in STUBS: uc.mem_write(a, struct.pack('<I', 0xd65f03c0))
    w = lambda a, v, n: uc.mem_write(a, (v & ((1 << 8 * n) - 1)).to_bytes(n, 'little'))
    for p, s in ((PFN_LINE, S_LINE), (PFN_POINT, S_POINT), (PFN_RESET, S_RESET), (PFN_REPORT, S_REPORT),
                 (PFN_ADDR, S_ADDR), (PFN_GEOM, S_GEOM), (PFN_CALL, S_CALL), (PFN_TASKS, S_TASKS)):
        w(p, s, 8)
    w(DIRTY_WORD, 0, 4)
    return uc, w

def fbits(rng): return rng.choice([0, 0x3f800000, 0x40000000, rng.getrandbits(32)])

def mask_case(rng):
    uc, w = mapped()
    p = dict(word=rng.getrandbits(64), pflags=rng.getrandbits(16), qflags=rng.getrandbits(8),
             main_view=rng.choice([0, 1, 2, 0xff, rng.getrandbits(8)]), first_view=rng.choice([0xff, 0xff, 0, 1, 2, rng.getrandbits(8)]),
             state_a=fbits(rng), state_b=fbits(rng), ctx_view=rng.choice([0, 1, 2, 0xff, rng.getrandbits(8)]),
             ctx_flags=rng.getrandbits(32), key_view=rng.choice([0, 1, 2, 0xff, rng.getrandbits(32)]),
             unk0c=rng.choice([0xffff, 0xffff, 0, rng.getrandbits(32)]), delegate=rng.choice([0, 0, 1, 2]),
             call_bit=rng.getrandbits(32), queue_flags=rng.getrandbits(8))
    PASS, KEY, QUEUE, JOB, VT = DATA, DATA + 0x1000, DATA + 0x2000, DATA + 0x3000, DATA + 0x4000
    w(PASS + 0xa, p['qflags'], 1); w(PASS + 0xb, p['main_view'], 1); w(PASS + 0xc, p['pflags'], 2)
    w(PASS + 0xe, p['first_view'], 1); w(PASS + 0x560, p['state_a'], 4); w(PASS + 0x564, p['state_b'], 4)
    w(KEY + 8, p['key_view'], 4); w(KEY + 0xc, p['unk0c'], 4)
    w(VT + 0x10, (DUMMY_NODUMMY, BOUND_NODUMMY, S_NODUMMY)[p['delegate']], 8); w(KEY + 0x50, VT, 8)
    w(QUEUE + 8, p['queue_flags'], 1); w(JOB + 0xd8, CMD, 8)
    sp = STK + 0x8000
    ctx = sp + 0x108
    w(sp + 0xc8, KEY, 8); w(ctx + 0x63, p['ctx_view'], 1); w(ctx + 0x5c, p['ctx_flags'], 4)
    uc.reg_write(UC_ARM64_REG_SP, sp)
    for r, v in ((UC_ARM64_REG_X27, PASS), (UC_ARM64_REG_X20, p['word']), (UC_ARM64_REG_X25, KEY),
                 (UC_ARM64_REG_X26, QUEUE), (UC_ARM64_REG_X28, JOB)):
        uc.reg_write(r, v)
    log = []
    def hook(uc_, addr, size, _):
        reached.add(addr)
        if addr == S_LINE: log.append((0, uc.reg_read(UC_ARM64_REG_X0), uc.reg_read(UC_ARM64_REG_S0), 0))
        elif addr == S_POINT: log.append((1, uc.reg_read(UC_ARM64_REG_X0), uc.reg_read(UC_ARM64_REG_S0), 0))
        elif addr == S_NODUMMY:
            assert uc.reg_read(UC_ARM64_REG_X0) == KEY + 0x50
            log.append((2, 0, 0, 0)); uc.reg_write(UC_ARM64_REG_X0, p['call_bit'])
    uc.hook_add(UC_HOOK_CODE, hook)
    uc.emu_start(MASK_ENTRY, MASK_END, count=10000)
    assert uc.reg_read(UC_ARM64_REG_PC) == MASK_END, hex(uc.reg_read(UC_ARM64_REG_PC))
    ins = [p[k] for k in ('word', 'pflags', 'qflags', 'main_view', 'first_view', 'state_a', 'state_b', 'ctx_view',
                          'ctx_flags', 'key_view', 'unk0c', 'delegate', 'call_bit', 'queue_flags')]
    out = struct.pack('<I', len(ins)) + struct.pack('<%dQ' % len(ins), *ins)
    out += struct.pack('<I', len(log)) + b''.join(struct.pack('<I3Q', *e) for e in log)
    out += struct.pack('<III', uc.reg_read(UC_ARM64_REG_X9) & 0xffffffff, uc.reg_read(UC_ARM64_REG_X21) & 0xffffffff,
                       struct.unpack('<I', uc.mem_read(ctx + 0x5c, 4))[0])
    out += bytes(uc.mem_read(PASS + 0xe, 1))
    return out

def loop_case(rng):
    uc, w = mapped()
    count = rng.choice([1, 2, 3, 5, 8, 8, 8])
    draw_flags = rng.choice([rng.getrandbits(32), rng.getrandbits(8), 0xc1, 0xc3, 0xc9, 0x80 | rng.getrandbits(5)])
    p = dict(count=count, item_mask=rng.choice([0xffffffff, 1, 6, rng.getrandbits(32)]), draw_flags=draw_flags,
             view=rng.randrange(NV), cls=rng.choice([0xff, rng.getrandbits(8), rng.randrange(16), 0x80 | rng.randrange(16)]),
             group=rng.choice([-1, 0, 1]), flags=rng.getrandbits(32), class_mask=rng.choice([0, 0xffffffff, rng.getrandbits(32)]),
             geom=rng.choice([0, 1, 2]), tris=rng.getrandbits(16))
    small = lambda n: rng.randrange(n) if rng.random() < 0.85 else rng.getrandbits(16)
    models = []
    for _ in range(NM):
        views = []
        for _ in range(NV):
            views.append(dict(has=rng.random() < 0.7, base=small(12), unk_0c=small(4), unk_0f=rng.choice([0, 1, 2, 3, 255]),
                              dcount=rng.choice([0, 1, rng.randrange(64)])))
        models.append(dict(kind=rng.choice([0, 0, 1]), f4=small(6), call=rng.choice([small(6), rng.getrandbits(32)]),
                           unk_48=int(rng.random() < 0.2), views=views))
    shapes = []
    for _ in range(NS):
        lods = [dict(valid=rng.getrandbits(8), tris=rng.getrandbits(20)) for _ in range(NL)]
        shapes.append(dict(geom=rng.choice([0, 1, 2]), kind=rng.choice([0, 0, 1, 2, 3]), tasks=rng.getrandbits(12),
                           lods=lods, submeshes=[rng.getrandbits(8) for _ in range(NL)]))
    items = []
    for _ in range(NI):
        cat = rng.choice(['whole', 'whole', 'stored'])
        path = rng.getrandbits(32)
        if cat == 'stored' and draw_flags & 0x10: path |= 0x10
        else: path &= ~(draw_flags & 0x51)
        items.append(dict(kind=rng.choice([0, 0, 0, 1]), model=rng.randrange(NM), shape_index=small(8),
                          lod_bits=rng.getrandbits(16), path=path & 0xffffffff, inst=rng.choice([0, 1, 2, rng.getrandbits(16)]),
                          shape=rng.randrange(NS), query=rng.randrange(3), material=rng.getrandbits(32)))
    recs = [dict(mask=rng.choice([rng.getrandbits(32), 1, 2, 0]), state=rng.getrandbits(16), item=rng.randrange(NI))
            for _ in range(NR)]
    gate_bits = [rng.getrandbits(32) for _ in range(16)]

    REC, ITEM, IVT, MOD, MVT, BLK, XS, DIRTY, SHP, LODL, FSHP, MESH, QRY = (DATA + o for o in (
        0x0, 0x400, 0x1400, 0x2400, 0x3400, 0x4400, 0x8400, 0xa000, 0x10000, 0x20000, 0x30000, 0x31000, 0x34000))
    X = lambda m, v: XS + (m * NV + v) * 0x80
    D = lambda m, v: DIRTY + (m * NV + v) * 0x100
    for m, md in enumerate(models):
        a = MOD + m * 0x200
        w(a, MVT + m * 0x200, 8)
        w(MVT + m * 0x200 + 0x1e8, (DEF_BPV, S_BPV)[md['kind']], 8)
        w(a + 0x40, BLK + m * 0x800, 8); w(a + 0x48, md['unk_48'], 8); w(a + 0xf4, md['f4'], 2)
        for v, vd in enumerate(md['views']):
            w(BLK + m * 0x800 + 0x100 * v + 0x68, X(m, v) if vd['has'] else 0, 8)
            x = X(m, v)
            w(x + 0xc, vd['unk_0c'], 2); w(x + 0xf, vd['unk_0f'], 1); w(x + 0x18, vd['dcount'], 4); w(x + 0x20, D(m, v), 8)
            uc.mem_write(D(m, v), bytes(rng.choice([0, 0, 2, 0x80]) for _ in range(max(vd['dcount'], 1))))
            vd['dirty_in'] = bytes(uc.mem_read(D(m, v), max(vd['dcount'], 1)))
    for s, sd in enumerate(shapes):
        a = SHP + s * 0x800
        w(a + 8, FSHP + s * 0x100, 8); w(a + 0x638, LODL + s * 0x2800, 8)
        w(a + 0x69e, sd['geom'], 1); w(a + 0x69f, sd['kind'], 1); w(a + 0x6a4, sd['tasks'], 4)
        w(FSHP + s * 0x100 + 0x18, MESH + s * 0x400, 8)
        for l, ld in enumerate(sd['lods']):
            w(LODL + s * 0x2800 + 0x270 * l + 0x58, ld['valid'], 1); w(LODL + s * 0x2800 + 0x270 * l + 0x268, ld['tris'], 4)
            w(MESH + s * 0x400 + 0x38 * l + 0x34, sd['submeshes'][l], 2)
    for i, it in enumerate(items):
        a = ITEM + i * 0x100
        w(a, IVT + i * 0x100, 8); w(IVT + i * 0x100 + 0x58, (DEF_DRAW, S_DRAW)[it['kind']], 8)
        w(a + 8, MOD + it['model'] * 0x200, 8); w(a + 0x18, it['shape_index'], 2); w(a + 0x1e, it['lod_bits'], 2)
        w(a + 0x54, it['path'], 4); w(a + 0x5c, it['inst'], 2); w(a + 0x68, SHP + it['shape'] * 0x800, 8)
        w(a + 0x78, 0, 8); w(a + 0x80, QRY + it['query'] * 0x40, 8)
    for r, rd in enumerate(recs):
        a = REC + 0x40 + r * 0x18
        w(REC + 8 * r, a, 8); w(a + 8, rd['mask'], 4); w(a + 0xe, rd['state'], 2); w(a + 0x10, ITEM + rd['item'] * 0x100, 8)
    JOB = DATA + 0x1f000
    w(JOB + 0xd8, CMD, 8)
    sp = STK + 0x8000
    ctx = sp + 0x108
    w(sp + 0xd0, p['item_mask'], 8); w(sp + 0xa4, draw_flags, 4); w(sp + 0x90, REC, 8)
    w(ctx + 0x28, JOB, 8); w(ctx + 0x38, p['view'], 1); w(ctx + 0x3b, p['geom'], 1); w(ctx + 0x50, p['tris'], 4)
    w(ctx + 0x5a, p['cls'], 1); w(ctx + 0x5b, p['group'], 1); w(ctx + 0x5c, p['flags'], 4); w(ctx + 0x68, p['class_mask'], 4)
    uc.reg_write(UC_ARM64_REG_SP, sp)
    uc.reg_write(UC_ARM64_REG_X1, count); uc.reg_write(UC_ARM64_REG_X25, REC)
    uc.reg_write(UC_ARM64_REG_X24, p['item_mask']); uc.reg_write(UC_ARM64_REG_X21, draw_flags)
    uc.reg_write(UC_ARM64_REG_X26, DIRTY_WORD)

    log = []
    gate_at = [0]
    item_id = lambda a: (a - ITEM) // 0x100
    reg = lambda r: uc.reg_read(r)
    def hook(uc_, addr, size, _):
        reached.add(addr)
        if addr == GROUP_AT:
            g = reg(UC_ARM64_REG_X10) & 0xffffffff
            log.append((0, g, 0, 0)); w(ctx + 0x5b, g, 1)
        elif addr == CLASS_AT:
            c = reg(UC_ARM64_REG_X20) & 0xffffffff
            log.append((1, c, 0, 0)); w(ctx + 0x5a, c, 1)
        elif addr == S_BPV:
            m = (reg(UC_ARM64_REG_X0) - MOD) // 0x200
            log.append((2, m, 0, 0)); uc.reg_write(UC_ARM64_REG_X0, models[m]['call'])
        elif addr == S_RESET:
            log.append((3, reg(UC_ARM64_REG_X0), reg(UC_ARM64_REG_X1) & 0xffffffff, 0))
        elif addr == S_DRAW:
            assert reg(UC_ARM64_REG_X1) == ctx
            log.append((4, item_id(reg(UC_ARM64_REG_X0)), reg(UC_ARM64_REG_X2) & 0xffffffff, reg(UC_ARM64_REG_X3) & 0xffffffff))
        elif addr == MATERIAL:
            assert reg(UC_ARM64_REG_X0) == ctx and reg(UC_ARM64_REG_X2) & 0xffffffff == 0
            i = item_id(reg(UC_ARM64_REG_X1))
            log.append((5, i, 0, 0)); uc.reg_write(UC_ARM64_REG_X0, items[i]['material'])
        elif addr == GATE_A:
            assert reg(UC_ARM64_REG_X1) == JOB and reg(UC_ARM64_REG_X3) & 0xffffffff == 0
            b = gate_bits[gate_at[0] % 16]; gate_at[0] += 1
            log.append((6, (reg(UC_ARM64_REG_X0) - QRY) // 0x40, reg(UC_ARM64_REG_X2) & 0xff, 0)); uc.reg_write(UC_ARM64_REG_X0, b)
        elif addr == GATE_B:
            assert reg(UC_ARM64_REG_X1) == ctx
            log.append((7, item_id(reg(UC_ARM64_REG_X0)), 0, 0))
        elif addr == GATE_C:
            assert reg(UC_ARM64_REG_X1) == JOB
            log.append((8, (reg(UC_ARM64_REG_X0) - QRY) // 0x40, reg(UC_ARM64_REG_X2) & 0xff, 0))
        elif addr == S_GEOM:
            log.append((9, reg(UC_ARM64_REG_X0), reg(UC_ARM64_REG_X1) & 0xffffffff, 0))
        elif addr == S_CALL:
            l = reg(UC_ARM64_REG_X2) - 0x50 - LODL
            log.append((10, reg(UC_ARM64_REG_X0), l // 0x2800, (l % 0x2800) // 0x270))
        elif addr == SUBMESH_RANGE:
            m = reg(UC_ARM64_REG_X0) - MESH
            assert reg(UC_ARM64_REG_X1) == JOB + 8 and reg(UC_ARM64_REG_X2) & 0xffffffff == 0 and reg(UC_ARM64_REG_X5) & 0xffffffff == 0
            log.append((11, (m // 0x400) * 16 + (m % 0x400) // 0x38, reg(UC_ARM64_REG_X3) & 0xffffffff, reg(UC_ARM64_REG_X4) & 0xffffffff))
        elif addr == S_TASKS:
            log.append((12, reg(UC_ARM64_REG_X0), reg(UC_ARM64_REG_X1) & 0xffffffff, reg(UC_ARM64_REG_X2) & 0xffffffff))
        elif addr == S_ADDR:
            xi = (reg(UC_ARM64_REG_X0) - 0x50 - XS) // 0x80
            log.append((13, xi, 0, 0)); uc.reg_write(UC_ARM64_REG_X0, GPU + (xi << 20))
        elif addr == S_REPORT:
            log.append((14, reg(UC_ARM64_REG_X0), reg(UC_ARM64_REG_X2), reg(UC_ARM64_REG_X1) & 0xffffffff))
    uc.hook_add(UC_HOOK_CODE, hook)
    uc.emu_start(LOOP_ENTRY, LOOP_END, count=400000)
    assert uc.reg_read(UC_ARM64_REG_PC) == LOOP_END, hex(uc.reg_read(UC_ARM64_REG_PC))

    ins = [count, p['item_mask'], draw_flags, p['view'], p['cls'], p['group'] & 0xff, p['flags'], p['class_mask'],
           p['geom'], p['tris']]
    for md in models:
        ins += [md['kind'], md['f4'], md['call'], md['unk_48']]
        for vd in md['views']:
            ins += [int(vd['has']), vd['unk_0c'], vd['unk_0f'], vd['dcount']]
            ins += list(vd['dirty_in'].ljust(64, b'\0')[:64])
    for sd in shapes:
        ins += [sd['geom'], sd['kind'], sd['tasks']]
        for l, ld in enumerate(sd['lods']): ins += [ld['valid'], ld['tris'], sd['submeshes'][l]]
    for it in items:
        ins += [it[k] for k in ('kind', 'model', 'shape_index', 'lod_bits', 'path', 'inst', 'shape', 'query', 'material')]
    for rd in recs: ins += [rd['mask'], rd['state'], rd['item']]
    ins += gate_bits
    out = struct.pack('<I', len(ins)) + struct.pack('<%dQ' % len(ins), *ins)
    out += struct.pack('<I', len(log)) + b''.join(struct.pack('<I3Q', *e) for e in log)
    out += bytes(uc.mem_read(ctx + 0x5a, 2)) + bytes(uc.mem_read(ctx + 0x3b, 1))
    out += uc.mem_read(ctx + 0x5c, 4) + uc.mem_read(ctx + 0x50, 4)
    for m, md in enumerate(models):
        for v, vd in enumerate(md['views']):
            n = max(vd['dcount'], 1)
            out += struct.pack('<I', n) + bytes(uc.mem_read(D(m, v), n))
    return out

reached = set()
path = sys.argv[1]
n = int(sys.argv[2]) if len(sys.argv) > 2 else 2000
rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
with open(path, 'wb') as f:
    f.write(struct.pack('<I', n))
    for c in range(n):
        kind = c & 1
        f.write(struct.pack('<I', kind))
        f.write(mask_case(rng) if kind == 0 else loop_case(rng))
SPANS = ((MASK_ENTRY, MASK_END), (0x8008663c, 0x8008666c), (0x80087460, 0x80087708), (0x800882b0, 0x80088308),
         (0x80088468, 0x800884ac), (0x80088534, 0x80088578), (0x800885e8, 0x80088610), (0x80088a08, 0x80088a38),
         (0x80089458, 0x80089484))
total = {a for lo, hi in SPANS for a in range(lo, hi, 4)}
print('coverage: %d / %d' % (len(reached & total), len(total)), file=sys.stderr)
print('unreached: ' + ' '.join(hex(a) for a in sorted(total - reached)), file=sys.stderr)
