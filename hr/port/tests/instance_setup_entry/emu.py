# Runs the engine's model_instance_setup entry 0x805134c0..0x80513984 (with f_80519aa0 and model_variant_flag_set
# from the image) under unicorn on random units and material sets, and writes the cases with the engine's results for
# host.cpp. pacibsp / retab patched to nop / ret; the guard g_84ca3480's byte set; model_unit_actor_info_flags
# 0x80511b90 and the unit's vfuncs (+0 the cast: null, +0xc8 the material count, +0x228 the view count, +0x238 the
# variant value, +0x230 the default 0x835b9f70 or a stub) done in Python. Then f_80519aa0 alone with a random n
# (every switch case and n > 24) on the case's original materials. Usage (repository root):
#   work/venv/bin/python -I hr/port/tests/instance_setup_entry/emu.py <cases.bin> [n] [seed]
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
START, STOP = 0x805134c0, 0x80513984
INFO = 0x80511b90
img = bytearray(open(IMG, 'rb').read())
for a in (0x805134c0, 0x80519aa0):
    struct.pack_into('<I', img, a - B, 0xd503201f)
struct.pack_into('<I', img, 0x80519bf8 - B, 0xd65f03c0)
GUARD = struct.unpack_from('<Q', img, 0x84ca3480 - B)[0]
img[GUARD - B] = 1
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
uc.mem_map(0, 0x1000)                        # [[g_84c9e740]]+0x1e8 and [[unit+0x78]+0x18] read zeros
OBJ, STK, STUB = 0x100000, 0x400000, 0x500000
uc.mem_map(OBJ, 0x10000); uc.mem_map(STK, 0x10000); uc.mem_map(STUB, 0x1000)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
S_CAST, S_MC, S_VC, S_VAR, S_MF = STUB, STUB + 0x10, STUB + 0x20, STUB + 0x30, STUB + 0x40
RET = STUB + 0x800
U, VT, SET, MATS, VIEWS, MPTR, CACHE, SHAD = (OBJ, OBJ + 0x1000, OBJ + 0x2000, OBJ + 0x2100, OBJ + 0x2400,
                                              OBJ + 0x2800, OBJ + 0x3000, OBJ + 0x4000)
SP = STK + 0x8000
MAXM, MAXV = 6, 4

st = {}
def hook(uc, a, sz, ud):
    r = None
    if a == S_CAST: r = 0
    elif a == S_MC: r = st['mc']
    elif a == S_VC: r = st['vc']
    elif a == S_VAR:
        m, v = uc.reg_read(UC_ARM64_REG_X1) & 0xffffffff, uc.reg_read(UC_ARM64_REG_X3) & 0xffffffff
        r = (st['varmask'] >> ((m * st['vc'] + v) & 31)) & 0xffffffff
    elif a == S_MF:
        m, n = uc.reg_read(UC_ARM64_REG_X1) & 0xffffffff, uc.reg_read(UC_ARM64_REG_X2) & 0xffffffff
        r = (st['mfmask'] >> ((m * 3 + n) & 31)) & 0xffffffff
    elif a == INFO:
        st['info'] += 1; r = uc.reg_read(UC_ARM64_REG_X0)
    if r is not None:
        uc.reg_write(UC_ARM64_REG_X0, r)
        uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
uc.hook_add(UC_HOOK_CODE, hook, begin=STUB, end=STUB + 0x100)
uc.hook_add(UC_HOOK_CODE, hook, begin=INFO, end=INFO)

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 5000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    for _ in range(n):
        mc = rng.randrange(0, MAXM + 1); vc = rng.randrange(0, MAXV + 1)
        setcount = mc if rng.random() < 0.9 else rng.randrange(0, mc + 1)
        st.update(mc=mc, vc=vc, varmask=rng.getrandbits(32), mfmask=rng.getrandbits(32), info=0)
        default_mf = rng.random() < 0.8
        ptrs = rng.random() < 0.3
        sflags = rng.getrandbits(8)
        mats = [(rng.getrandbits(32), rng.getrandbits(32), rng.getrandbits(32), rng.getrandbits(16)) for _ in range(MAXM)]
        views = [rng.getrandbits(32) for _ in range(MAXM * MAXV)]
        opts = [bytes(rng.choice([0, 2, rng.getrandbits(8)]) for _ in range(5)) for _ in range(MAXM)]
        uc.mem_write(OBJ, bytes(0x8000))
        vt = bytearray(0x300)
        struct.pack_into('<Q', vt, 0, S_CAST); struct.pack_into('<Q', vt, 0xc8, S_MC)
        struct.pack_into('<Q', vt, 0x228, S_VC); struct.pack_into('<Q', vt, 0x238, S_VAR)
        struct.pack_into('<Q', vt, 0x230, 0x835b9f70 if default_mf else S_MF)
        uc.mem_write(VT, bytes(vt))
        uc.mem_write(U, struct.pack('<Q', VT))
        uc.mem_write(U + 0x38, struct.pack('<Q', SET))
        uc.mem_write(U + 0x78, struct.pack('<Q', 0))
        uc.mem_write(U + 0x108, struct.pack('<QQ', OBJ + 0x6000, MPTR if ptrs else 0))
        for m in range(MAXM):
            mat = (OBJ + 0x6000 + 0x80 * m) if not ptrs else (OBJ + 0x5000 + 0x80 * (MAXM - 1 - m))
            uc.mem_write(mat, struct.pack('<Q', SHAD + 0x100 * m))
            if ptrs: uc.mem_write(MPTR + 8 * m, struct.pack('<Q', mat))
            uc.mem_write(SHAD + 0x100 * m + 0x88, struct.pack('<Q', CACHE + 0x300 * m))
            c = CACHE + 0x300 * m; o = opts[m]
            uc.mem_write(c + 0x15d, o[0:1]); uc.mem_write(c + 0x160, o[1:3]); uc.mem_write(c + 0x208, o[3:5])
            s, f, pb, pf = mats[m]
            uc.mem_write(MATS + 0x14 * m, struct.pack('<IIIHH', s, f, pb, 0, pf))
        uc.mem_write(VIEWS, b''.join(struct.pack('<III', w, 0, 0) for w in views))
        uc.mem_write(SET, struct.pack('<QQQ', 0, MATS, VIEWS))
        uc.mem_write(SET + 0x1c, struct.pack('<HHBB', setcount, 0, vc, sflags))
        uc.ctl_flush_tb()
        uc.reg_write(UC_ARM64_REG_SP, SP)
        uc.reg_write(UC_ARM64_REG_X0, 0x7777)
        uc.reg_write(UC_ARM64_REG_X1, U)
        uc.emu_start(START, STOP, count=200000)
        assert uc.reg_read(UC_ARM64_REG_PC) == STOP, hex(uc.reg_read(UC_ARM64_REG_PC))
        rm = [struct.unpack('<IIIHH', uc.mem_read(MATS + 0x14 * m, 0x10)) for m in range(MAXM)]
        rv = [struct.unpack('<I', uc.mem_read(VIEWS + 0xc * i, 4))[0] for i in range(MAXM * MAXV)]
        rf = uc.mem_read(SET + 0x21, 1)[0]
        out.write(struct.pack('<IIIIIBBBB', mc, vc, st['varmask'], st['mfmask'], setcount, default_mf, ptrs, sflags, 0))
        for m in range(MAXM): out.write(struct.pack('<IIIH', mats[m][0], mats[m][1], mats[m][2], mats[m][3]) + opts[m])
        out.write(struct.pack('<%dI' % (MAXM * MAXV), *views))
        for m in range(MAXM): out.write(struct.pack('<IIH', rm[m][0], rm[m][1], rm[m][4]))
        out.write(struct.pack('<%dI' % (MAXM * MAXV), *rv))
        out.write(struct.pack('<BI', rf, st['info']))

        # f_80519aa0 called directly with any n (the entry only passes 2, 3, 20), on the case's original materials
        nopt = rng.choice([rng.randrange(0, 32), rng.randrange(0, 25), 24, rng.getrandbits(32)])
        for m in range(MAXM):
            s_, f_, pb, pf = mats[m]
            uc.mem_write(MATS + 0x14 * m, struct.pack('<IIIHH', s_, f_, pb, 0, pf))
        uc.mem_write(SET + 0x21, bytes([sflags]))
        uc.ctl_flush_tb()
        uc.reg_write(UC_ARM64_REG_SP, SP)
        uc.reg_write(UC_ARM64_REG_X0, U)
        uc.reg_write(UC_ARM64_REG_X1, nopt)
        uc.reg_write(UC_ARM64_REG_X30, RET)
        uc.emu_start(0x80519aa0, RET, count=200000)
        assert uc.reg_read(UC_ARM64_REG_PC) == RET, hex(uc.reg_read(UC_ARM64_REG_PC))
        out.write(struct.pack('<I', nopt))
        for m in range(MAXM): out.write(uc.mem_read(MATS + 0x14 * m, 8))
        out.write(uc.mem_read(SET + 0x21, 1))

main()
