# Runs the engine's f_80513080 0x80513080 (whole) and model_instance_setup's scene overrides 0x80514f80..0x80515028
# under unicorn on random units, and writes the cases with the engine's results for host.cpp. pacibsp / retab patched
# to nop / ret; the guard g_84ca3058's byte set; model_shape_pass_bits_build 0x8051f560 (counted), material_option_bool
# 0x80512b40 (a bit per material resource) and the unit's vfuncs (+0 the cast, +0x1e8 the item count) done in Python.
# The overrides start at 0x80514f80 with x25 = [x29-0x28] = the model and x24 = 0x400001 (as at 0x80514f5c).
# Step 4 runs 0x80515028..0x80515050 (with 0x80515b70..0x80515c04, 0x80516050..) with x19 = [sp+0x28] = the unit,
# x22 = Q and [sp+0x48] = the env; model_cascade_mask_build, f_805203f0 and model_unit_material_param_set_by_name
# are patched to ret and their calls logged, the unit's vfunc +0xc8 (the material count) done in Python.
# Usage (repository root):
#   work/venv/bin/python -I hr/port/tests/instance_setup_tail/emu.py <cases.bin> [n] [seed]
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
FIN, FIN_RETAB = 0x80513080, 0x805131c8
OVR, OVR_STOP = 0x80514f80, 0x80515028
PBB, MOB = 0x8051f560, 0x80512b40
CMB, FADE, SBN = 0x805100d0, 0x805203f0, 0x809856a0      # step 4's callees, done in Python
CAS, CAS_STOP = 0x80515028, 0x80515050
img = bytearray(open(IMG, 'rb').read())
struct.pack_into('<I', img, FIN - B, 0xd503201f)
struct.pack_into('<I', img, FIN_RETAB - B, 0xd65f03c0)
for _a in (CMB, FADE, SBN): struct.pack_into('<I', img, _a - B, 0xd65f03c0)   # ret: logged by the hook
GUARD = struct.unpack_from('<Q', img, 0x84ca3058 - B)[0]
img[GUARD - B] = 1
FAR_NAME = struct.unpack_from('<Q', img, 0x84caa128 - B)[0]
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
OBJ, STK, STUB = 0x100000, 0x400000, 0x500000
uc.mem_map(OBJ, 0x20000); uc.mem_map(STK, 0x10000); uc.mem_map(STUB, 0x1000)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
S_CAST, S_CNT, RET = STUB, STUB + 0x10, STUB + 0x800
S_MCNT = STUB + 0x20
SHADOW_ALPHA = struct.unpack_from('<Q', img, 0x84caa1a8 - B)[0]
SP = STK + 0x8000
NI, NO, NV = 8, 3, 4          # items, owner units (0 is the unit itself), view caches per set

def cstr(a):
    o = a - B
    return bytes(img[o:img.index(b'\0', o)])

NAMES = [(0xa6fb0c13, 0x83cc98b4), (0xf2f11612, 0x83e235d3), (0x806d7462, 0x83d07289), (0x94bfdacc, 0x83e1606c)]
SHAPES = [(0x5ce913bb, 0x83cd56fd), (0x7857cb7b, 0x83cbc576), (0xf37de166, 0x83de1a3c), (0x41f16e66, 0x83ce2710),
          (0x186048c4, 0x83cbc5bc)]

st = {}
def hook(uc, a, sz, ud):
    r = None
    if a == S_CAST: r = st['cast']
    elif a == S_CNT: r = st['count'] & 0xffffffff
    elif a == PBB: st['pbb'] += 1; r = 0
    elif a == S_MCNT: r = st['mcount'] & 0xffffffff
    elif a == CMB:
        st['log'].append(('c', uc.reg_read(UC_ARM64_REG_X0), uc.reg_read(UC_ARM64_REG_X1), uc.reg_read(UC_ARM64_REG_X2)))
    elif a == FADE:
        st['log'].append(('f', uc.reg_read(UC_ARM64_REG_X1), uc.reg_read(UC_ARM64_REG_X2) & 0xffffffff,
                          uc.reg_read(UC_ARM64_REG_X3) & 0xffffffff, uc.reg_read(UC_ARM64_REG_S0)))
    elif a == SBN:
        st['log'].append(('n', uc.reg_read(UC_ARM64_REG_X0), uc.reg_read(UC_ARM64_REG_X1), uc.reg_read(UC_ARM64_REG_S0)))
    elif a == MOB:
        assert uc.reg_read(UC_ARM64_REG_X1) == FAR_NAME
        r = st['far'].get(uc.reg_read(UC_ARM64_REG_X0), 0)
    if r is not None:
        uc.reg_write(UC_ARM64_REG_X0, r)
        uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
uc.hook_add(UC_HOOK_CODE, hook, begin=STUB, end=STUB + 0x100)
uc.hook_add(UC_HOOK_CODE, hook, begin=PBB, end=PBB)
uc.hook_add(UC_HOOK_CODE, hook, begin=MOB, end=MOB)
for _a in (CMB, FADE, SBN): uc.hook_add(UC_HOOK_CODE, hook, begin=_a, end=_a)

# layout
VT = OBJ
UNITS = [OBJ + 0x1000 + 0x400 * k for k in range(NO)]   # +0 vt, +0x38 set, +0x78 holder, +0x80, +0x158 items
SETS = [OBJ + 0x2000 + 0x100 * k for k in range(NO)]
CACHES = [OBJ + 0x3000 + 0x400 * k for k in range(NO)]
HOLDER, INFO = OBJ + 0x4000, OBJ + 0x4100
ITEMS = [OBJ + 0x5000 + 0x100 * i for i in range(NI)]
ITEMARR = OBJ + 0x6000
RES = [OBJ + 0x7000 + 0x200 * i for i in range(NI)]
# overrides
MODEL, FILE, FINFO, ENTRIES, FSHP, SRS, STR = (OBJ + 0x9000, OBJ + 0x9400, OBJ + 0x9800, OBJ + 0xa000, OBJ + 0xb000,
                                               OBJ + 0xc000, OBJ + 0x10000)
# step 4
ENV, MATS, NM = OBJ + 0x12000, OBJ + 0x13000, 6

def pick_name(rng, table, slot):
    """(hash, pointer, table index, source, the bytes): the image's string (source 0), a copy (1) or a copy with one
    byte changed (2); hashes mixed"""
    idx = rng.randrange(len(table))
    h, a = table[idx]
    if rng.random() < 0.15: h = rng.getrandbits(32)
    s = cstr(a)
    r = rng.random()
    if r < 0.4: return h, a, idx, 0, s
    if r < 0.8: c = s; src = 1
    else:
        src = 2
        c = bytearray(s); i = rng.randrange(len(c) + 1)
        if i == len(c): c += b'x'
        else: c[i] = (c[i] + 1) & 0x7f or 1
        c = bytes(c)
    p = STR + 0x80 * slot
    uc.mem_write(p, c + b'\0')
    return h, p, idx, src, c

def run(start, stop, regs):
    uc.ctl_flush_tb()          # a block cached by a run that started at this run's stop address would run past it
    uc.reg_write(UC_ARM64_REG_SP, SP)
    for k, v in regs.items(): uc.reg_write(k, v)
    uc.emu_start(start, stop, count=500000)
    assert uc.reg_read(UC_ARM64_REG_PC) == stop, hex(uc.reg_read(UC_ARM64_REG_PC))

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 5000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    for _ in range(n):
        uc.mem_write(OBJ, bytes(0x20000))
        # ---- f_80513080
        count = rng.choice([0, 1, rng.randrange(0, NI + 1), NI, NI, -1])
        cast = rng.random() < 0.85
        info = rng.getrandbits(32)
        vt = bytearray(0x300)
        struct.pack_into('<Q', vt, 0, S_CAST); struct.pack_into('<Q', vt, 0x1e8, S_CNT)
        uc.mem_write(VT, bytes(vt))
        sets = []
        for k in range(NO):
            has = k == 0 or rng.random() < 0.8
            flags, summary, pfa, vc = rng.getrandbits(8), rng.getrandbits(32), rng.getrandbits(16), rng.randrange(0, NV + 1)
            if rng.random() < 0.5: summary &= ~0x20
            if rng.random() < 0.5: pfa &= ~0x7f
            u18 = rng.getrandbits(32)
            caches = bytes(rng.getrandbits(8) for _ in range(0x78 * NV))
            sets.append((has, flags, summary, pfa, vc, u18, caches))
            uc.mem_write(UNITS[k], struct.pack('<Q', VT))
            uc.mem_write(UNITS[k] + 0x38, struct.pack('<Q', SETS[k] if has else 0))
            uc.mem_write(SETS[k], struct.pack('<Q', CACHES[k]))
            uc.mem_write(SETS[k] + 0x18, struct.pack('<I', u18))
            uc.mem_write(SETS[k] + 0x20, struct.pack('<BB', vc, flags))
            uc.mem_write(SETS[k] + 0x24, struct.pack('<I', summary))
            uc.mem_write(SETS[k] + 0x2a, struct.pack('<H', pfa))
            uc.mem_write(CACHES[k], caches)
        U = UNITS[0]
        uc.mem_write(U + 0x78, struct.pack('<Q', HOLDER)); uc.mem_write(HOLDER + 0x18, struct.pack('<Q', INFO))
        uc.mem_write(INFO + 0x88, struct.pack('<I', info))
        uc.mem_write(U + 0x80, struct.pack('<Q', 0x1234))
        uc.mem_write(U + 0x158, struct.pack('<Q', ITEMARR))
        items, far = [], {}
        for i in range(NI):
            present = rng.random() < 0.85
            owner = rng.choice([-1, 0, 1, 2])
            u22, b15b, fbit = rng.getrandbits(16), rng.choice([0, 3, rng.getrandbits(8)]), rng.getrandbits(1)
            items.append((present, owner, u22, b15b, fbit))
            uc.mem_write(ITEMARR + 8 * i, struct.pack('<Q', ITEMS[i] if present else 0))
            uc.mem_write(ITEMS[i] + 8, struct.pack('<Q', UNITS[owner] if owner >= 0 else 0))
            uc.mem_write(ITEMS[i] + 0x22, struct.pack('<H', u22))
            uc.mem_write(ITEMS[i] + 0x70, struct.pack('<Q', RES[i]))
            uc.mem_write(RES[i] + 0x15b, bytes([b15b]))
            far[RES[i]] = fbit | (rng.getrandbits(31) << 1)
        st.update(cast=U if cast else 0, count=count, pbb=0, far=far)
        setup = 0x7000_0000 + 0x10 * rng.getrandbits(16)
        run(FIN, RET, {UC_ARM64_REG_X0: setup, UC_ARM64_REG_X1: U, UC_ARM64_REG_X30: RET})
        out.write(struct.pack('<iBIQ', count, cast, info, setup))
        for s in sets: out.write(struct.pack('<BBIHBI', *s[:6]) + s[6])
        for it in items: out.write(struct.pack('<BbHBB', *it))
        out.write(struct.pack('<IQ', st['pbb'], struct.unpack('<Q', uc.mem_read(U + 0x80, 8))[0]))
        for k in range(NO):
            out.write(uc.mem_read(SETS[k] + 0x18, 4) + uc.mem_read(SETS[k] + 0x21, 1) + uc.mem_read(CACHES[k], 0x78 * NV))
        for i in range(NI): out.write(uc.mem_read(ITEMS[i] + 0x22, 2))

        # ---- the scene overrides
        mh, mp, mi, msrc, ms = pick_name(rng, NAMES, 0)
        ocount = rng.choice([0, rng.randrange(0, NI + 1), NI, NI])
        qflags = rng.getrandbits(16)
        uc.mem_write(MODEL, struct.pack('<Q', VT))
        uc.mem_write(MODEL + 0x10, struct.pack('<H', qflags))
        uc.mem_write(MODEL + 0xd8, struct.pack('<Q', FILE)); uc.mem_write(FILE + 0x60, struct.pack('<Q', FINFO))
        uc.mem_write(FINFO + 0x3d0, struct.pack('<Q', mp)); uc.mem_write(FINFO + 0x3dc, struct.pack('<I', mh))
        uc.mem_write(MODEL + 0x100, struct.pack('<Q', ENTRIES)); uc.mem_write(MODEL + 0x158, struct.pack('<Q', ITEMARR))
        shapes = []
        for i in range(NI):
            sh, sp_, si, ssrc, ss = pick_name(rng, SHAPES, 1 + i)
            pf = rng.getrandbits(32)
            shapes.append((sh, si, ssrc, ss, pf))
            uc.mem_write(ENTRIES + 0x70 * i, struct.pack('<Q', FSHP + 0x100 * i))
            uc.mem_write(FSHP + 0x100 * i + 0x48, struct.pack('<Q', SRS + 0x800 * i))
            uc.mem_write(SRS + 0x800 * i + 0x680, struct.pack('<Q', sp_))
            uc.mem_write(SRS + 0x800 * i + 0x68c, struct.pack('<I', sh))
            uc.mem_write(ITEMARR + 8 * i, struct.pack('<Q', ITEMS[i]))
            uc.mem_write(ITEMS[i] + 0x54, struct.pack('<I', pf))
        st.update(count=ocount)
        fp = SP + 0x100
        uc.mem_write(fp - 0x28, struct.pack('<Q', MODEL)); uc.mem_write(fp - 0x40, struct.pack('<Q', INFO))
        run(OVR, OVR_STOP, {UC_ARM64_REG_X25: MODEL, UC_ARM64_REG_X29: fp, UC_ARM64_REG_X24: 0x400001})
        out.write(struct.pack('<IiHBBH', mh, ocount, qflags, mi, msrc, len(ms)) + ms)
        for sh, si, ssrc, ss, pf in shapes: out.write(struct.pack('<IIBBH', sh, pf, si, ssrc, len(ss)) + ss)
        out.write(uc.mem_read(MODEL + 0x10, 2))
        for i in range(NI): out.write(uc.mem_read(ITEMS[i] + 0x54, 4))

        # ---- step 4 (0x80515028..0x8051504c, 0x80515b70..0x80515c04): x19 = [sp+0x28] = the unit, x22 = Q,
        # [sp+0x48] = the env, the box at x29 - 0x20
        e20 = rng.getrandbits(8)
        qf = rng.getrandbits(32)
        if rng.random() < 0.3: qf &= ~0xc000
        elif rng.random() < 0.3: qf = (qf & ~0xc000) | rng.choice([0x4000, 0x8000, 0xc000])
        mcount = rng.choice([-1, 0, 1, 3, NM])
        nm = rng.choice([0, 1, rng.randrange(0, NM + 1), NM])
        sflags = rng.getrandbits(8)
        mats = [(rng.getrandbits(16), rng.getrandbits(32)) for _ in range(NM)]
        quality = 0x7100_0000 + 0x10 * rng.getrandbits(12)
        vt = bytearray(0x300); struct.pack_into('<Q', vt, 0xc8, S_MCNT); uc.mem_write(VT, bytes(vt))
        uc.mem_write(U, struct.pack('<Q', VT)); uc.mem_write(U + 0x38, struct.pack('<Q', SETS[0]))
        uc.mem_write(SETS[0] + 8, struct.pack('<Q', MATS)); uc.mem_write(SETS[0] + 0x1c, struct.pack('<H', nm))
        uc.mem_write(SETS[0] + 0x21, bytes([sflags]))
        for k, (pf, fl) in enumerate(mats):
            uc.mem_write(MATS + 0x14 * k + 4, struct.pack('<I', fl)); uc.mem_write(MATS + 0x14 * k + 0xe, struct.pack('<H', pf))
        uc.mem_write(INFO + 0x88, struct.pack('<I', qf))
        uc.mem_write(ENV + 0xe20, bytes([e20])); uc.mem_write(ENV + 0xb30, struct.pack('<Q', quality))
        uc.mem_write(SP + 0x48, struct.pack('<Q', ENV)); uc.mem_write(SP + 0x28, struct.pack('<Q', U))
        st.update(mcount=mcount, log=[])
        run(CAS, CAS_STOP, {UC_ARM64_REG_X19: U, UC_ARM64_REG_X22: INFO, UC_ARM64_REG_X29: fp})
        out.write(struct.pack('<BIiHBQ', e20, qf, mcount, nm, sflags, quality))
        for pf, fl in mats: out.write(struct.pack('<HI', pf, fl))
        out.write(struct.pack('<I', len(st['log'])))
        for e in st['log']:
            if e[0] == 'c':
                assert e[2] == U and e[3] == fp - 0x20
                out.write(struct.pack('<BQIII', 0, e[1], 0, 0, 0))
            elif e[0] == 'f':
                assert e[1] == U
                out.write(struct.pack('<BQIII', 1, 0, e[2], e[3], e[4] & 0xffffffff))
            else:
                assert e[1] == U and e[2] == SHADOW_ALPHA
                out.write(struct.pack('<BQIII', 2, 0, 0, 0, e[3] & 0xffffffff))
        out.write(uc.mem_read(SETS[0] + 0x21, 1))
        for k in range(NM): out.write(uc.mem_read(MATS + 0x14 * k + 4, 4) + uc.mem_read(MATS + 0x14 * k + 0xe, 2))

main()
