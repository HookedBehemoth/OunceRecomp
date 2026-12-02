# Runs the engine's model_variant_flag_set 0x80518e00, model_shape_pass_bits_build 0x8051f560 (with f_805203a0),
# model_cascade_mask_build 0x805100d0, model_unit_material_param_set 0x80513400 and _by_name 0x809856a0 under unicorn
# on random material sets, units and shapes and writes the cases with the engine's results for host_libs.cpp. The
# unit's vfuncs are the ModelUnit class's own code (+0x190 0x80d12740, +0x1e8, +0x1f0, +0x238, +0x128) except the
# material count (+0xc8) and the parameter index (+0xe0), which are stubs; the shapes' +0x40 is the default
# 0x83607630. Usage (repository root):
#   work/venv/bin/python -I hr/port/tests/model_pass_bits/emu.py <cases.bin> [n] [seed]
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
OBJ, STK, STUB = 0x100000, 0x400000, 0x500000
uc.mem_map(OBJ, 0x40000); uc.mem_map(STK, 0x10000); uc.mem_map(STUB, 0x1000)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
SP = STK + 0x8000
S_MATS, S_INDEX, S_STOP = STUB, STUB + 0x10, STUB + 0x20
st = {}
reached = set()
FUNCS = [(0x80518e00, 0x80518f64), (0x8051f560, 0x8052039c), (0x805203a0, 0x805203e4), (0x805100d0, 0x805108cc),
         (0x80513400, 0x80513498), (0x809856a0, 0x80985744), (0x80d12740, 0x80d1281c), (0x835ba090, 0x835ba104)]

def hook(uc, a, sz, ud):
    if a == S_MATS: r = st['mats'] & 0xffffffff
    elif a == S_INDEX: r = st['index'][uc.reg_read(UC_ARM64_REG_W1)] & 0xffffffff
    else: return
    uc.reg_write(UC_ARM64_REG_X0, r)
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
uc.hook_add(UC_HOOK_CODE, hook, begin=STUB, end=STUB + 0x1f)
def cover(uc, a, sz, ud): reached.add(a)
for lo, hi in FUNCS: uc.hook_add(UC_HOOK_CODE, cover, begin=lo, end=hi - 1)

def call(pc, *args, s0=None):
    for i, v in enumerate(args): uc.reg_write(UC_ARM64_REG_X0 + i, v & 0xffffffffffffffff)
    if s0 is not None: uc.reg_write(UC_ARM64_REG_S0, struct.unpack('<I', struct.pack('<f', s0))[0])
    uc.reg_write(UC_ARM64_REG_SP, SP); uc.reg_write(UC_ARM64_REG_X29, 0); uc.reg_write(UC_ARM64_REG_X30, S_STOP)
    uc.emu_start(pc, S_STOP, count=400000)
    assert uc.reg_read(UC_ARM64_REG_PC) == S_STOP, hex(uc.reg_read(UC_ARM64_REG_PC))

M, V, S, O = 5, 4, 6, 3      # materials, views, shapes, units (the one called with and two other owners)
VT, IVT, HOLD, INFO, RECS, Q = OBJ, OBJ + 0x400, OBJ + 0x500, OBJ + 0x600, OBJ + 0x700, OBJ + 0x800
BOX, ITEMP, ITEMS, SREC, SPH = OBJ + 0x900, OBJ + 0xa00, OBJ + 0x1000, OBJ + 0x2000, OBJ + 0x3000
MATS, MPTR, SHAD, TAB, REC, PARAM, VALS = (OBJ + 0x4000, OBJ + 0x5000, OBJ + 0x6000, OBJ + 0x7000, OBJ + 0x8000,
                                           OBJ + 0x18000, OBJ + 0xa000)
OVER, NAME, SHARED, OFFS = OBJ + 0xb000, OBJ + 0xb100, OBJ + 0xc000, OBJ + 0xd000
UNIT = [OBJ + 0x10000 + 0x400 * i for i in range(O)]
SET = [OBJ + 0x12000 + 0x100 * i for i in range(O)]
CACHE = [OBJ + 0x13000 + 0x400 * i for i in range(O)]
ENT, VIEWS = OBJ + 0x15000, OBJ + 0x16000
w = lambda a, fmt, *v: uc.mem_write(a, struct.pack('<' + fmt, *v))
rd = lambda a, n: bytes(uc.mem_read(a, n))

def state():
    out = b''
    for i in range(O): out += rd(SET[i] + 0x18, 0x20) + b''.join(rd(CACHE[i] + 0x78 * v + 0x74, 1) for v in range(V))
    out += rd(ENT, 0x14 * M) + rd(VIEWS, 0xc * M * V)
    return out + b''.join(rd(ITEMS + 0x100 * i + 0x22, 2) for i in range(S))

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 5000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    for off, fn in ((0xc8, S_MATS), (0xe0, S_INDEX), (0x128, 0x80513400), (0x190, 0x80d12740), (0x1e8, 0x80517330),
                    (0x1f0, 0x80517340), (0x238, 0x835ba090)): w(VT + off, 'Q', fn)
    w(IVT + 0x40, 'Q', 0x83607630)
    f = lambda lo, hi: struct.unpack('<f', struct.pack('<f', rng.uniform(lo, hi)))[0]
    pick = rng.choice
    for _ in range(n):
        op = rng.randrange(7)     # 0 variant flag, 1 2 pass bits, 3 4 cascade mask, 5 the parameter setters, 6 the view flag
        mats, views = rng.randrange(0 if rng.random() < 0.1 else 1, M + 1), rng.randrange(0 if rng.random() < 0.1 else 1, V + 1)
        if op >= 3: views = max(views, 1)
        shapes = rng.randrange(0, S + 1)
        ptrs, over = rng.random() < 0.3, rng.random() < 0.2
        st['mats'] = mats if rng.random() < 0.95 else pick([0, -1])
        iflags = rng.getrandbits(32) & ~(1 << 20) | (1 << 20 if rng.random() < 0.1 else 0)
        nrec = rng.randrange(1, M + 2)
        rflags = [pick([0, 0x20, 0x28, 0x20, rng.getrandbits(16)]) for _ in range(M + 1)]
        # ---- the units, sets and caches
        for i in range(O):
            w(UNIT[i], 'Q', VT)
            w(UNIT[i] + 0x38, 'Q', SET[i])
            w(UNIT[i] + 0x60, 'Q', OVER if over else UNIT[i] + 0x68)
            w(UNIT[i] + 0x78, 'Q', HOLD)
            w(UNIT[i] + 0xf4, 'HH', shapes, mats)
            w(UNIT[i] + 0x100, 'QQQ', SREC, MATS, MPTR if ptrs else 0)
            w(UNIT[i] + 0x158, 'Q', ITEMP)
            vc = views if i == 0 else rng.randrange(0, V + 1)
            w(SET[i], 'QQQ', CACHE[i], ENT if i == 0 else 0, VIEWS if i == 0 else 0)
            w(SET[i] + 0x18, 'IHHBBBBIHHIBB', rng.getrandbits(32), mats, 0, vc, rng.getrandbits(8), 0, 0, rng.getrandbits(32),
              0, rng.getrandbits(16), rng.getrandbits(32), pick([0, 0xf, rng.getrandbits(8)]), 0)
            w(SET[i] + 0x32, '6x')
            for v in range(V): w(CACHE[i] + 0x78 * v + 0x74, 'B', rng.getrandbits(8))
        w(UNIT[0] + 0x14, 'H', rng.getrandbits(16))
        w(HOLD + 0x18, 'Q', INFO)
        w(INFO + 0x10, 'IIQ', nrec, 0, RECS); w(INFO + 0x88, 'I', iflags)
        for k in range(M + 1): w(RECS + 0xc * k + 8, 'H', rflags[k])
        for k in range(M):
            s = rng.getrandbits(32)
            if rng.random() < 0.5: s &= rng.getrandbits(32)
            if op in (3, 4) and rng.random() < 0.8: s &= ~0xb
            if rng.random() < 0.2: s |= 0x48000
            w(ENT + 0x14 * k, 'IIIHHBBBB', s, rng.getrandbits(32) & (0xffffffff if rng.random() < 0.6 else ~0x3ffc0) |
              (2 if rng.random() < 0.8 else 0), rng.getrandbits(32), 0, rng.getrandbits(16), rng.getrandbits(8), 0,
              rng.getrandbits(8), 0)
        for k in range(M * V):
            w(VIEWS + 0xc * k, 'IBBHI', rng.getrandbits(32) & (0xffffffff if rng.random() < 0.6 else ~0x1ffe0), rng.getrandbits(8),
              rng.getrandbits(8), 0, rng.getrandbits(32))
        # ---- the materials
        vparam, types, offs, vals, opt = [], [], [], [], []
        for k in range(M):
            at = MATS + 0x80 * (M - 1 - k if ptrs else k)
            w(MPTR + 8 * k, 'Q', at)
            w(at, 'QQQ', SHAD + 0x100 * k, 0, SHARED + 0x20 * k)
            w(at + 0x2c, 'B', rng.getrandbits(8))
            w(at + 0x48, 'Q', VALS + 0x200 * k)
            w(SHAD + 0x100 * k + 0x10, 'Q', TAB + 0x100 * k)
            w(SHAD + 0x100 * k + 0x60, 'Q', OFFS + 0x40 * k)
            w(SHAD + 0x100 * k + 0x88, 'Q', PARAM + 0x200 * k)
            w(TAB + 0x100 * k, 'Q', TAB + 0x100 * k + 0x10)
            w(TAB + 0x100 * k + 0x30, 'Q', REC + 0x100 * k)
            vparam.append(pick([-1, 0, 1, 2, 3])); w(PARAM + 0x200 * k + 0xc, 'h', vparam[k])
            opt.append(rng.getrandbits(32)); w(PARAM + 0x200 * k + 0x160, 'I', opt[k])
            for p in range(4):
                types.append(rng.randrange(0, 0x1f)); offs.append(4 * rng.randrange(0, 16))
                w(REC + 0x100 * k + 0x18 * p + 0x10, 'HB', offs[-1], types[-1])
            vals.append([pick([0.0, -0.5, 0.5, 1.0, 1.0, 1.5]) for _ in range(64)])
            w(VALS + 0x200 * k, '64f', *vals[k])
            w(OFFS + 0x40 * k, '4i', *[pick([-1, 0, 16, rng.getrandbits(31)]) for _ in range(4)])
            w(SHARED + 0x20 * k, 'I', rng.getrandbits(32))
        # ---- the shapes
        grid = lambda: pick([0.02, 0.05, 0.5, 1.0, 2.0, 25.0, 50.0, f(0, 60)])
        items = []
        for i in range(S):
            present = rng.random() < 0.85
            owner, rec, mat = rng.randrange(-1, O), rng.randrange(S), rng.randrange(M + 1)
            if op in (3, 4): owner = max(owner, 0)   # (the sphere is read through the owner)
            w(ITEMP + 8 * i, 'Q', ITEMS + 0x100 * i if present else 0)
            a = ITEMS + 0x100 * i
            w(a, 'QQ', IVT, UNIT[owner] if owner >= 0 else 0)
            w(a + 0x18, 'HH', rec, mat); w(a + 0x22, 'H', rng.getrandbits(16))
            w(SREC + 0x70 * i + 0x38, 'Q', SPH + 0x20 * i)
            sp = [f(-20, 20), f(-20, 20), f(-20, 20), f(-5, 5), grid()]
            if rng.random() < 0.3: sp[4] = -sp[4] * 0.1
            w(SPH + 0x20 * i, '5f', *sp)
            items.append((present, owner, rec, mat, sp))
        osp = [f(-20, 20), f(-20, 20), f(-20, 20), grid()]
        w(OVER, '4f', *osp)
        if over and op in (3, 4):
            # every item's sphere is the override: the union box of a negative radius is empty
            if rng.random() < 0.2: osp[3] = -osp[3]; w(OVER, '4f', *osp)
        # ---- the quality and the box
        q20, qf, q8a = pick([0, 1, 1, 2]), rng.getrandbits(32), pick([0, 0, 1, rng.getrandbits(8)])
        thr = [(grid(), pick([0.02, 0.04, 0.16, 1.0, f(0, 2)])) for _ in range(4)]
        w(Q + 0x20, 'BxxxI', q20, qf); w(Q + 0x8a, 'B', q8a)
        if op in (3, 4) and rng.random() < 0.5:
            # the per-shape box decides: small model thresholds, the ratios around the boxes' sizes
            qf = qf | 1 << 20 | 1 << 24; qf &= ~(1 << 12)
            thr = [(pick([0.02, 20.0, f(0, 40)]), f(0, 3)) for _ in range(4)]
            w(Q + 0x20, 'BxxxI', q20, qf)
            nrec = 1; rflags[0] = 0x20; w(INFO + 0x10, 'I', nrec); w(RECS + 8, 'H', 0x20)
        for c in range(4): w(Q + 0x28 + 0x14 * c, 'ff', *thr[c])
        lo = [f(-10, 10) for _ in range(3)]
        box = lo + [lo[i] + grid() for i in range(3)]
        w(BOX, '6f', *box); box = struct.unpack('<6f', rd(BOX, 24))
        # ---- the inputs
        out.write(struct.pack('<BiiiBB', op, mats, st['mats'], shapes, ptrs, over) + state())
        out.write(struct.pack('<II%dH' % (M + 1), iflags, nrec, *rflags))
        out.write(struct.pack('<BIB8f6f', q20, qf, q8a, *[x for t in thr for x in t], *box))
        out.write(struct.pack('<4f', *osp))
        for present, owner, rec, mat, sp in items: out.write(struct.pack('<BbHH5f', present, owner, rec, mat, *sp))
        for k in range(M):
            out.write(struct.pack('<hB4B4H', vparam[k], opt[k] & 0xff, *types[4 * k:4 * k + 4], *offs[4 * k:4 * k + 4]) + rd(VALS + 0x200 * k, 256))
            out.write(rd(OFFS + 0x40 * k, 16) + rd(SHARED + 0x20 * k, 4))
            out.write(rd(MATS + 0x80 * (M - 1 - k if ptrs else k) + 0x2c, 1))
        out.write(rd(UNIT[0] + 0x14, 2))
        a0 = rng.randrange(M); a1 = rng.randrange(0, 32); a2 = rng.getrandbits(32); a3 = rng.randrange(-1, max(views, 1))
        idx = [pick([-1, 0, 1, 2, 3]) for _ in range(M)]
        val = f(-2, 2)
        if op == 0: call(0x80518e00, SET[0], a0, a1, a2, a3)
        elif op <= 2: call(0x8051f560, SET[0], UNIT[0])
        elif op <= 4: call(0x805100d0, Q, UNIT[0], BOX)
        elif op == 6: call(0x835ba090, UNIT[0], a0, a1, a3 & 3)
        else:
            st['index'] = idx
            w(NAME, 'Q', NAME + 0x20)
            if a1 & 1: call(0x809856a0, UNIT[0], NAME, s0=val)
            else: call(0x80513400, UNIT[0], a0, a3 & 3, s0=val)
        ret = uc.reg_read(UC_ARM64_REG_W0) if op == 6 else 0
        out.write(struct.pack('<iIIi%difI' % M, a0, a1, a2, a3, *idx, val, ret))
        out.write(state())
        for k in range(M):
            out.write(rd(VALS + 0x200 * k, 256) + rd(SHARED + 0x20 * k, 4) + rd(MATS + 0x80 * (M - 1 - k if ptrs else k) + 0x2c, 1))
        out.write(rd(UNIT[0] + 0x14, 2))
    out.close()
    total = [x for lo, hi in FUNCS for x in range(lo, hi, 4) if struct.unpack_from('<I', img, x - B)[0] not in (0, 0xd503201f)]
    missed = [hex(x) for x in total if x not in reached]
    print(f'coverage: {len(total) - len(missed)} / {len(total)}', file=sys.stderr)
    if missed: print('unreached: ' + ' '.join(missed), file=sys.stderr)

main()
