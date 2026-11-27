# Runs the engine's f_80733620 (the cascade light basis, whole, with f_807339c0 native), f_8356a8f0 (kType2's basis,
# with f_8356aa20 / f_8356aad0 / f_80730ec0 / f_807339c0 native), f_807339c0 (the LookAt camera update) and
# f_80730ec0 alone under unicorn on random inputs and writes each case with the engine's outputs for host.cpp.
# pacibsp / retab patched to nop / ret; libc_memcpy done in Python. Inputs: state views with random / unit / zero /
# huge rows (the infinite-length rescale) and translations, fit bytes with bit 0 set or clear, camera views parallel to
# the state's row 2 (the fallback, both branches), null x1 / x2; LookAt eyes / ats equal or not, ups of any length;
# NaN / inf / +-0 / denormal components. uc.ctl_flush_tb() before each run; each run must stop at the return address.
# Usage (repository root):
#   work/venv/bin/python -I hr/port/tests/cascade_light_basis/emu.py <cases.bin> [n per kind] [seed]
import math, random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
BASIS, BASIS_RETAB, LOOKAT = 0x80733620, 0x807338b0, 0x807339c0
TYPE2, TYPE2_RETAB, LVIEW, LVIEW_RETAB = 0x8356a8f0, 0x8356a9fc, 0x80730ec0, 0x80731004
MEMCPY = 0x83c62370

img = bytearray(open(IMG, 'rb').read())
struct.pack_into('<I', img, BASIS - B, 0xd503201f)
struct.pack_into('<I', img, BASIS_RETAB - B, 0xd65f03c0)
struct.pack_into('<I', img, MEMCPY - B, 0xd65f03c0)
for a in (TYPE2, LVIEW): struct.pack_into('<I', img, a - B, 0xd503201f)
for a in (TYPE2_RETAB, LVIEW_RETAB): struct.pack_into('<I', img, a - B, 0xd65f03c0)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
D, STK, RET = 0x100000, 0x400000, 0x500000
uc.mem_map(D, 0x10000); uc.mem_map(STK, 0x10000); uc.mem_map(RET, 0x1000)
STATE, CAM, OV, OP, LCAM, LOUT, UPV, EYE, DIR = D, D + 0x100, D + 0x200, D + 0x300, D + 0x400, D + 0x500, D + 0x600, D + 0x610, D + 0x620

def hook(uc, a, sz, ud):
    x0, x1, x2 = (uc.reg_read(r) for r in (UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2))
    uc.mem_write(x0, bytes(uc.mem_read(x1, x2)))
uc.hook_add(UC_HOOK_CODE, hook, begin=MEMCPY, end=MEMCPY)

rng = None
SPECIAL = [0x7fc00000, 0xffc00000, 0x7f800001, 0xff812345, 0x7fa00000, 0x7f800000, 0xff800000, 0, 0x80000000, 1,
           0x80000005, 0x7f7fffff, 0xff7fffff]
def fb(v):
    if math.isfinite(v) and abs(v) > 3.4028234663852886e38: v = math.copysign(math.inf, v)
    return struct.unpack('<I', struct.pack('<f', v))[0]
def rf(scale=10.0):
    r = rng.random()
    if r < 0.03: return rng.choice(SPECIAL)
    if r < 0.06: return fb(rng.uniform(-3e38, 3e38))
    if r < 0.09: return fb(rng.uniform(-1e-20, 1e-20))
    return fb(rng.uniform(-scale, scale))
def unit_rows():
    # a rotation (orthonormal rows) or random rows
    a, b, c = (rng.uniform(-math.pi, math.pi) for _ in range(3))
    ca, sa, cb, sb, cc, sc = math.cos(a), math.sin(a), math.cos(b), math.sin(b), math.cos(c), math.sin(c)
    return [[cb * cc, -cb * sc, sb], [sa * sb * cc + ca * sc, -sa * sb * sc + ca * cc, -sa * cb],
            [-ca * sb * cc + sa * sc, ca * sb * sc + sa * cc, ca * cb]]
def view34():
    m = [rf() for _ in range(12)]
    r = rng.random()
    if r < 0.5:
        rows = unit_rows()
        for i in range(3):
            for j in range(3): m[4 * i + j] = fb(rows[i][j])
    if rng.random() < 0.05: m[8:11] = [0, 0, 0]
    if rng.random() < 0.05: m[8:11] = [fb(rng.choice([3e38, -3e38])), rf(), rf()]
    if rng.random() < 0.05: m[8:11] = [fb(rng.uniform(-1e-15, 1e-15)) for _ in range(3)]
    return m

def run(fn, regs):
    uc.ctl_flush_tb()
    for r_, v in regs + [(UC_ARM64_REG_SP, STK + 0x8000), (UC_ARM64_REG_X30, RET)]: uc.reg_write(r_, v)
    uc.emu_start(fn, RET, count=200000)
    assert uc.reg_read(UC_ARM64_REG_PC) == RET, hex(uc.reg_read(UC_ARM64_REG_PC))

def main():
    global rng
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 2000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', 4 * n))
    for _ in range(2 * n):   # kind 0: f_80733620; kind 2: f_8356a8f0
        uc.mem_write(D, bytes(0x1000))
        st = view34() + [rf() for _ in range(16)]
        fit = rng.choice([1, 1, 1, 0, 3, 2, 0xff])
        cam = view34()
        if rng.random() < 0.2:   # parallel (or anti-parallel) to the state's row 2: the fallback
            s = rng.choice([1.0, -1.0, 2.5, 1e-3])
            cam[8:11] = [fb(struct.unpack('<f', struct.pack('<I', v))[0] * s) for v in st[8:11]]
            if rng.random() < 0.5: st[8:11] = [fb(v) for v in rng.choice([(0, 1, 0), (0, 0, 1), (1, 0, 0), (0.6, 0.8, 0), (0.6, 0, 0.8), (0.1, 0.99, 0.1)])]; cam[8:11] = st[8:11]
        uc.mem_write(STATE, struct.pack('<28I', *st) + bytes([fit]))
        uc.mem_write(CAM, struct.pack('<12I', *cam))
        uc.mem_write(OV, b'\xa5' * 0x30); uc.mem_write(OP, b'\xa5' * 0x40)
        nv = rng.random() < 0.05; np_ = rng.random() < 0.05
        kind = rng.choice([0, 2])
        if kind == 2:   # x3: the up vector's address ((0, 0, 1) in the image; others here); cam[8:11] the vector
            u = rng.choice([[0, 0, 0x3f800000]] * 3 + [cam[8:11], [fb(rng.uniform(-1, 1)) for _ in range(3)]])
            if rng.random() < 0.2: u = list(st[8:11])
            cam[8:11] = u
            uc.mem_write(UPV, struct.pack('<3I', *u))
        run(BASIS if kind == 0 else TYPE2, [(UC_ARM64_REG_X0, STATE), (UC_ARM64_REG_X1, 0 if nv else OV),
                    (UC_ARM64_REG_X2, 0 if np_ else OP), (UC_ARM64_REG_X3, CAM if kind == 0 else UPV)])
        out.write(struct.pack('<I', kind) + struct.pack('<28I', *st) + bytes([fit, nv, np_]) + struct.pack('<12I', *cam))
        out.write(bytes(uc.mem_read(OV, 0x30)) + bytes(uc.mem_read(OP, 0x40)))
    for _ in range(n):   # kind 1: f_807339c0
        uc.mem_write(D, bytes(0x1000))
        up = [rf(2.0) for _ in range(3)]
        def rd_():
            r = rng.random()
            if r < 0.03: return struct.unpack('<d', struct.pack('<Q', rng.choice([0x7ff8000000000000, 0xfff8000000000001, 0x7ff0000000000001, 0x7ff0000000000000, 0, 0x8000000000000000])))[0]
            if r < 0.06: return rng.uniform(-1e300, 1e300)
            return rng.uniform(-1000, 1000)
        eye = [rd_() for _ in range(3)]
        at = [rd_() for _ in range(3)]
        r = rng.random()
        if r < 0.1: at = list(eye)
        elif r < 0.2: at = [e + rng.uniform(-1e-12, 1e-12) for e in eye]
        elif r < 0.25: at[rng.randrange(3)] = eye[0]
        out_init = [rf() for _ in range(12)]
        uc.mem_write(LCAM + 0x50, struct.pack('<3I', *up))
        uc.mem_write(LCAM + 0x60, struct.pack('<6d', *eye, *at))
        uc.mem_write(LOUT, struct.pack('<12I', *out_init))
        run(LOOKAT, [(UC_ARM64_REG_X0, LCAM), (UC_ARM64_REG_X1, LOUT)])
        out.write(struct.pack('<I', 1) + struct.pack('<3I', *up) + struct.pack('<6d', *eye, *at) + struct.pack('<12I', *out_init))
        out.write(bytes(uc.mem_read(LOUT, 0x30)))
    for _ in range(n):   # kind 3: f_80730ec0
        uc.mem_write(D, bytes(0x1000))
        eye = [rf(1000.0) for _ in range(3)]
        dr = [rf(2.0) for _ in range(3)]
        if rng.random() < 0.1: dr = [0, 0, 0]
        up = [rf(2.0) for _ in range(3)]
        if rng.random() < 0.1: up = [fb(rng.choice([3e38, -3e38])), rf(), rf()]
        if rng.random() < 0.1: up = [fb(rng.uniform(-1e-14, 1e-14)) for _ in range(3)]
        uc.mem_write(EYE, struct.pack('<3I', *eye)); uc.mem_write(DIR, struct.pack('<3I', *dr)); uc.mem_write(UPV, struct.pack('<3I', *up))
        uc.mem_write(LOUT, b'\xa5' * 0x30)
        run(LVIEW, [(UC_ARM64_REG_X0, LOUT), (UC_ARM64_REG_X1, EYE), (UC_ARM64_REG_X2, DIR), (UC_ARM64_REG_X3, UPV)])
        out.write(struct.pack('<I', 3) + struct.pack('<9I', *eye, *dr, *up) + bytes(uc.mem_read(LOUT, 0x30)))

main()
