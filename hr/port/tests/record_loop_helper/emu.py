# Runs render_job_record's clone for job mask 0x80 (0x80085d44..0x80085f44 with its side blocks 0x80086ab0..,
# 0x80086b4c.., 0x80086b88.., 0x80087038.., 0x80087050.., 0x800870dc.., 0x800873ac..) under unicorn on random queues and
# writes the cases with the engine's results for host.cpp. Entered at 0x80085d44 with x9 = 0x80, w1 the count, x25 the
# records, w21 the draw flags, [sp+0xc8] -> the item mask and the context at sp+0x108; stopped at 0x80086694 (the loop's
# end). Logging stubs: the state group copy 0x80085f48 (-> 0x80085dbc; sets ctx+0x5b), the state class copy 0x80086054
# (-> 0x80085dd8; sets ctx+0x5a), draw_occlusion_helper 0x80078fc0, the inline [g_84cb5d50] drawer 0x80086ac0 (->
# 0x80085ea4) and any other drawer (blr), the model's vfunc +0x1e8 when not a default, the NVN procs ResetCounter /
# ReportCounter / BufferGetAddress ([g_84ca2dd8]'s word 0: every op through its proc).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/record_loop_helper/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 k, k x u64 inputs (the layout in host.cpp), u32 m log entries (u32 id, 3 x u64), then
# u8 class, u8 group, per model per view: u32 X+0x28, u32 dirty length, the dirty bytes.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
ENTRY, END_AT = 0x80085d44, 0x80086694
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
def q(a): return struct.unpack_from('<Q', img, a - B)[0]
def bra(at, to): struct.pack_into('<I', img, at - B, 0x14000000 | (((to - at) >> 2) & 0x3ffffff))
DEF_BPV, HLP_BPV, DEF_DRAW, HLP_DRAW = q(0x84ca30f8), q(0x84ca3468), q(0x84cb5dc0), q(0x84cb5d50)
assert len({DEF_BPV, HLP_BPV}) == 2 and len({DEF_DRAW, HLP_DRAW}) == 2
GROUP_AT, CLASS_AT, HELPER, INLINE_DRAW = 0x80085f48, 0x80086054, 0x80078fc0, 0x80086ac0
bra(GROUP_AT, 0x80085dbc); bra(CLASS_AT, 0x80085dd8); bra(INLINE_DRAW, 0x80085ea4)
struct.pack_into('<I', img, HELPER - B, 0xd65f03c0)
DIRTY_WORD = q(0x84ca2dd8)
PFN_RESET, PFN_REPORT, PFN_ADDR = q(0x84cadad0), q(0x84cadad8), q(0x84ca9c40)

DATA, STK, STUB, CMD = 0x10000000, 0x20000000, 0x30000000, 0x30100000
STUB_BPV, STUB_DRAW, STUB_RESET, STUB_REPORT, STUB_ADDR = (STUB + 4 * i for i in range(5))
NV, NM, NI, NR = 4, 3, 4, 8
GPU = 0x1000000000

def run(rng):
    count = rng.choice([0, -1, 1, 2, 3, 5, 8, 8, 8])
    p = dict(count=count, item_mask=rng.choice([0xffffffff, 1, 6, rng.getrandbits(32)]),
             draw_flags=rng.getrandbits(32), view=rng.randrange(NV), unk_4c=rng.getrandbits(32),
             cls=rng.choice([0xff, rng.getrandbits(8), rng.randrange(16), 0x80 | rng.randrange(16), 0x40 | rng.randrange(16)]),
             group=rng.choice([-1, 0, 1]), flags=rng.getrandbits(32), class_mask=rng.choice([0, 0xffffffff, rng.getrandbits(32)]))
    small = lambda n: rng.randrange(n) if rng.random() < 0.85 else rng.getrandbits(16)
    models = []
    for _ in range(NM):
        views = []
        for _ in range(NV):
            views.append(dict(has=rng.random() < 0.7, base=small(12), unk_0c=small(4), unk_0f=rng.choice([0, 1, 2, 3, 255]),
                              dcount=rng.choice([0, 1, rng.randrange(64)]), unk_28=rng.getrandbits(32)))
        models.append(dict(kind=rng.choice([0, 0, 1, 2]), f4=small(6), c8=rng.choice([small(6), rng.getrandbits(32)]),
                           call=rng.choice([small(6), rng.getrandbits(32)]), unk_48=int(rng.random() < 0.2), views=views))
    items = [dict(kind=rng.choice([0, 0, 1, 2]), model=rng.randrange(NM), shape=small(8)) for _ in range(NI)]
    recs = [dict(mask=rng.choice([rng.getrandbits(32), 1, 2, 0]), state=rng.getrandbits(16), item=rng.randrange(NI))
            for _ in range(NR)]

    uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
    uc.mem_map(B, (len(img) + 0xfff) & ~0xfff); uc.mem_write(B, bytes(img))
    for base in (DATA, STK): uc.mem_map(base, 0x100000)
    uc.mem_map(STUB, 0x200000)
    for a in (STUB_BPV, STUB_DRAW, STUB_RESET, STUB_REPORT, STUB_ADDR): uc.mem_write(a, struct.pack('<I', 0xd65f03c0))
    w = lambda a, v, n: uc.mem_write(a, (v & ((1 << 8 * n) - 1)).to_bytes(n, 'little'))
    w(DIRTY_WORD, 0, 4)
    w(PFN_RESET, STUB_RESET, 8); w(PFN_REPORT, STUB_REPORT, 8); w(PFN_ADDR, STUB_ADDR, 8)
    # layout
    REC, ITEM, IVT, MOD, MVT, BLK, XS, DIRTY, JOB, MASKW = (DATA + o for o in (
        0x0, 0x400, 0x1400, 0x2400, 0x3400, 0x4400, 0x8400, 0xa000, 0xf000, 0xf800))
    X = lambda m, v: XS + (m * NV + v) * 0x80
    D = lambda m, v: DIRTY + (m * NV + v) * 0x100
    for m, md in enumerate(models):
        a = MOD + m * 0x200
        w(a, MVT + m * 0x200, 8)
        w(MVT + m * 0x200 + 0x1e8, (DEF_BPV, HLP_BPV, STUB_BPV)[md['kind']], 8)
        w(a + 0x40, BLK + m * 0x800, 8); w(a + 0x48, md['unk_48'], 8)
        w(a + 0xc8, md['c8'], 4); w(a + 0xf4, md['f4'], 2)
        for v, vd in enumerate(md['views']):
            w(BLK + m * 0x800 + 0x100 * v + 0x68, X(m, v) if vd['has'] else 0, 8)
            w(BLK + m * 0x800 + 0x100 * v + 0x78, vd['base'], 4)
            x = X(m, v)
            w(x + 0xc, vd['unk_0c'], 2); w(x + 0xf, vd['unk_0f'], 1); w(x + 0x18, vd['dcount'], 4)
            w(x + 0x20, D(m, v), 8); w(x + 0x28, vd['unk_28'], 4)
            uc.mem_write(D(m, v), bytes(rng.choice([0, 0, 2, 0x80]) for _ in range(max(vd['dcount'], 1))))
            vd['dirty_in'] = bytes(uc.mem_read(D(m, v), max(vd['dcount'], 1)))
    for i, it in enumerate(items):
        a = ITEM + i * 0x100
        w(a, IVT + i * 0x100, 8); w(IVT + i * 0x100 + 0x58, (DEF_DRAW, HLP_DRAW, STUB_DRAW)[it['kind']], 8)
        w(a + 8, MOD + it['model'] * 0x200, 8); w(a + 0x18, it['shape'], 2)
    for r, rd in enumerate(recs):
        a = REC + 0x40 + r * 0x18
        w(REC + 8 * r, a, 8); w(a + 8, rd['mask'], 4); w(a + 0xe, rd['state'], 2); w(a + 0x10, ITEM + rd['item'] * 0x100, 8)
    w(JOB + 0xd8, CMD, 8); w(MASKW, p['item_mask'], 4)
    sp = STK + 0x8000
    ctx = sp + 0x108
    w(sp + 0xc8, MASKW, 8)
    w(ctx + 0x28, JOB, 8); w(ctx + 0x38, p['view'], 1); w(ctx + 0x4c, p['unk_4c'], 4)
    w(ctx + 0x5a, p['cls'], 1); w(ctx + 0x5b, p['group'], 1); w(ctx + 0x5c, p['flags'], 4); w(ctx + 0x68, p['class_mask'], 4)
    uc.reg_write(UC_ARM64_REG_SP, sp)
    uc.reg_write(UC_ARM64_REG_X9, 0x80); uc.reg_write(UC_ARM64_REG_X1, count & 0xffffffff)
    uc.reg_write(UC_ARM64_REG_X25, REC); uc.reg_write(UC_ARM64_REG_X21, p['draw_flags'])
    uc.reg_write(UC_ARM64_REG_X26, 0xdead); uc.reg_write(UC_ARM64_REG_X24, 0xdead)

    log = []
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
        elif addr == STUB_BPV:
            m = (reg(UC_ARM64_REG_X0) - MOD) // 0x200
            log.append((2, m, 0, 0)); uc.reg_write(UC_ARM64_REG_X0, models[m]['call'])
        elif addr == STUB_RESET:
            log.append((3, reg(UC_ARM64_REG_X0), reg(UC_ARM64_REG_X1) & 0xffffffff, 0))
        elif addr == HELPER:
            assert reg(UC_ARM64_REG_X1) == ctx
            log.append((4, item_id(reg(UC_ARM64_REG_X0)), reg(UC_ARM64_REG_X2) & 0xffffffff, reg(UC_ARM64_REG_X3) & 0xffffffff))
        elif addr == STUB_DRAW:
            assert reg(UC_ARM64_REG_X1) == ctx
            log.append((5, item_id(reg(UC_ARM64_REG_X0)), reg(UC_ARM64_REG_X2) & 0xffffffff, reg(UC_ARM64_REG_X3) & 0xffffffff))
        elif addr == INLINE_DRAW:
            log.append((5, item_id(reg(UC_ARM64_REG_X23)), reg(UC_ARM64_REG_X2) & 0xffffffff, reg(UC_ARM64_REG_X21) & 0xffffffff))
        elif addr == STUB_ADDR:
            xa = reg(UC_ARM64_REG_X0) - 0x50
            xi = (xa - XS) // 0x80
            log.append((6, xi, 0, 0)); uc.reg_write(UC_ARM64_REG_X0, GPU + (xi << 20))
        elif addr == STUB_REPORT:
            log.append((7, reg(UC_ARM64_REG_X0), reg(UC_ARM64_REG_X2), reg(UC_ARM64_REG_X1) & 0xffffffff))
    uc.hook_add(UC_HOOK_CODE, hook)
    uc.emu_start(ENTRY, END_AT, count=200000)
    assert uc.reg_read(UC_ARM64_REG_PC) == END_AT, hex(uc.reg_read(UC_ARM64_REG_PC))

    ins = [p['count'] & 0xffffffff, p['item_mask'], p['draw_flags'], p['view'], p['unk_4c'], p['cls'], p['group'] & 0xff,
           p['flags'], p['class_mask']]
    for md in models:
        ins += [md['kind'], md['f4'], md['c8'], md['call'], md['unk_48']]
        for vd in md['views']:
            ins += [int(vd['has']), vd['base'], vd['unk_0c'], vd['unk_0f'], vd['dcount'], vd['unk_28']]
            ins += list(vd['dirty_in'].ljust(64, b'\0')[:64])
    for it in items: ins += [it['kind'], it['model'], it['shape']]
    for rd in recs: ins += [rd['mask'], rd['state'], rd['item']]
    out = struct.pack('<I', len(ins)) + struct.pack('<%dQ' % len(ins), *ins)
    out += struct.pack('<I', len(log)) + b''.join(struct.pack('<I3Q', *e) for e in log)
    out += bytes(uc.mem_read(ctx + 0x5a, 2))
    for m, md in enumerate(models):
        for v, vd in enumerate(md['views']):
            n = max(vd['dcount'], 1)
            out += struct.pack('<II', struct.unpack('<I', uc.mem_read(X(m, v) + 0x28, 4))[0], n) + bytes(uc.mem_read(D(m, v), n))
    return out

reached = set()
path = sys.argv[1]
n = int(sys.argv[2]) if len(sys.argv) > 2 else 2000
rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
with open(path, 'wb') as f:
    f.write(struct.pack('<I', n))
    for _ in range(n): f.write(run(rng))
SPANS = ((0x80085d44, 0x80085f48), (0x80086ab0, 0x80086ac4), (0x80086b4c, 0x80086b64), (0x80086b88, 0x80086ba4),
         (0x80087038, 0x80087044), (0x80087050, 0x80087058), (0x800870dc, 0x80087100), (0x800873ac, 0x800873c4))
total = {a for lo, hi in SPANS for a in range(lo, hi, 4)}
print('coverage: %d / %d' % (len(reached & total), len(total)), file=sys.stderr)
print('unreached: ' + ' '.join(hex(a) for a in sorted(total - reached)), file=sys.stderr)
