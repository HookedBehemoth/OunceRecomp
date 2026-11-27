# Runs the engine's sun_shadow_cascade_setup 0x80733120 (whole, with cascade_planes_build 0x80731c40 native) under
# unicorn on random records, fit states, camera matrices and distances, and writes the cases with the engine's results
# for host.cpp. pacibsp / retab patched to nop / ret. The four hooks are patched to ret and done in Python: f_80733620
# and f_8356a8f0 write a random light basis (rotations with translations; sometimes random, a zero, huge or infinite
# row 2, or NaN) to x1 / x2, sun_shadow_lispsm_fit writes random fitted matrices to R+0x2e8..+0x358 and sometimes new
# distances to R+0x144 / +0x154, sun_shadow_slice_body writes nothing; their arguments are logged.
# Usage (repository root):
#   work/venv/bin/python -I hr/port/tests/sun_shadow_cascade_setup/emu.py <cases.bin> [n] [seed]
import math, random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
FN, FN_RETAB = 0x80733120, 0x80733614
BASIS, BASIS2, SLICE, FIT = 0x80733620, 0x8356a8f0, 0x807352f0, 0x80733be0
img = bytearray(open(IMG, 'rb').read())
struct.pack_into('<I', img, FN - B, 0xd503201f)
struct.pack_into('<I', img, FN_RETAB - B, 0xd65f03c0)
for _a in (BASIS, BASIS2, SLICE, FIT): struct.pack_into('<I', img, _a - B, 0xd65f03c0)
G680 = struct.unpack_from('<Q', img, 0x84c9e680 - B)[0]
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
OBJ, STK, RET = 0x100000, 0x400000, 0x500000
uc.mem_map(OBJ, 0x2000); uc.mem_map(STK, 0x10000); uc.mem_map(RET, 0x1000)
R, STATE, VIEW, PROJ = OBJ, OBJ + 0x800, OBJ + 0x900, OBJ + 0xa00
RSIZE = 0x628
fbits = lambda x: struct.unpack('<I', struct.pack('<f', x))[0]
ffrom = lambda r: struct.unpack('<f', struct.pack('<I', r & 0xffffffff))[0]

def rot(rng):
    a, b, c = (rng.uniform(-math.pi, math.pi) for _ in range(3))
    ca, sa, cb, sb, cc, sc = math.cos(a), math.sin(a), math.cos(b), math.sin(b), math.cos(c), math.sin(c)
    return [[cb * cc, -cb * sc, sb], [sa * sb * cc + ca * sc, -sa * sb * sc + ca * cc, -sa * cb],
            [-ca * sb * cc + sa * sc, ca * sb * sc + sa * cc, ca * cb]]

def view(rng):
    r = rng.random()
    if r < 0.05: return [rng.uniform(-2, 2) for _ in range(12)]
    m = rot(rng); t = [rng.uniform(-500, 500) for _ in range(3)]
    v = [m[0][0], m[0][1], m[0][2], t[0], m[1][0], m[1][1], m[1][2], t[1], m[2][0], m[2][1], m[2][2], t[2]]
    r = rng.random()
    if r < 0.05: v[8:11] = [0.0, 0.0, 0.0]
    elif r < 0.10: v[8:11] = [x * 3e38 for x in v[8:11]]
    elif r < 0.13: v[rng.choice([8, 9, 10])] = math.inf
    elif r < 0.15: v[rng.randrange(12)] = math.nan
    elif r < 0.18: v[8:11] = [x * 1e-15 for x in v[8:11]]
    return v

def proj(rng):
    r = rng.random()
    if r < 0.05: return [rng.uniform(-2, 2) for _ in range(16)]
    n, f = rng.uniform(0.05, 50), rng.uniform(60, 5000)
    if r < 0.5:
        t = math.tan(rng.uniform(0.2, 1.2)); a = rng.uniform(0.5, 2.5)
        return [1 / (t * a), 0, 0, 0, 0, 1 / t, 0, 0, 0, 0, -(f + n) / (f - n), -2 * f * n / (f - n), 0, 0, -1, 0]
    w, h = rng.uniform(1, 500), rng.uniform(1, 500)
    return [2 / w, 0, 0, rng.uniform(-1, 1), 0, 2 / h, 0, rng.uniform(-1, 1), 0, 0, -2 / (f - n), -(f + n) / (f - n),
            0, 0, 0, 1]

st = {}
def hook(uc, a, sz, ud):
    x = [uc.reg_read(UC_ARM64_REG_X0 + i) for i in range(4)]
    s = [ffrom(uc.reg_read(UC_ARM64_REG_S0 + i)) for i in range(2)]
    if a in (BASIS, BASIS2):
        st['log'].append((a, x[0], x[1], x[2], x[3]))
        uc.mem_write(x[1], struct.pack('<12f', *st['lv'])); uc.mem_write(x[2], struct.pack('<16f', *st['lp']))
    elif a == SLICE:
        st['log'].append((a, x[0], x[1], x[2], fbits(s[0]), fbits(s[1])))
    elif a == FIT:
        st['log'].append((a, x[0], x[1], x[2] & 0xffffffff, x[3], uc.reg_read(UC_ARM64_REG_D0), uc.reg_read(UC_ARM64_REG_D1)))
        if st['fv'] is not None: uc.mem_write(R + 0x2e8, struct.pack('<12f16f', *st['fv'], *st['fp']))
        if st['fd'] is not None: uc.mem_write(R + 0x144, struct.pack('<f', st['fd'][0])); uc.mem_write(R + 0x154, struct.pack('<f', st['fd'][1]))
uc.hook_add(UC_HOOK_CODE, hook, begin=BASIS, end=BASIS)
uc.hook_add(UC_HOOK_CODE, hook, begin=BASIS2, end=BASIS2)
uc.hook_add(UC_HOOK_CODE, hook, begin=SLICE, end=SLICE)
uc.hook_add(UC_HOOK_CODE, hook, begin=FIT, end=FIT)

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 5000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<IQ', n, G680))
    for _ in range(n):
        rec = bytearray(rng.getrandbits(8) for _ in range(RSIZE))
        struct.pack_into('<i', rec, 0x70, rng.choice([0, 1, 2, 2, rng.getrandbits(32) - (1 << 31)]))
        struct.pack_into('<i', rec, 0x490, rng.choice([0, 5, -1, 30]))
        fit_type = rng.choice([0, 1, 1, 1, 2, rng.getrandbits(8)])
        cv, cp = view(rng), proj(rng)
        near, far = rng.uniform(0.1, 100), rng.uniform(100, 3000)
        if rng.random() < 0.05: near = rng.choice([0.0, math.nan, -5.0])
        eps = rng.uniform(0, 1)
        st.update(log=[], lv=view(rng), lp=proj(rng),
                  fv=view(rng) if rng.random() < 0.7 else None, fd=None)
        st['fp'] = proj(rng)
        if rng.random() < 0.3: st['fd'] = (rng.uniform(0.1, 100), rng.uniform(100, 3000))
        uc.mem_write(R, bytes(rec))
        uc.mem_write(STATE, bytes(rng.getrandbits(8) for _ in range(0x80)))
        uc.mem_write(STATE + 0x70, bytes([fit_type]))
        uc.mem_write(VIEW, struct.pack('<12f', *cv)); uc.mem_write(PROJ, struct.pack('<16f', *cp))
        for r_, val in ((UC_ARM64_REG_X0, R), (UC_ARM64_REG_X1, STATE), (UC_ARM64_REG_X2, VIEW),
                        (UC_ARM64_REG_X3, PROJ), (UC_ARM64_REG_SP, STK + 0x8000), (UC_ARM64_REG_X30, RET)):
            uc.reg_write(r_, val)
        for i, v in enumerate((near, far, eps)): uc.reg_write(UC_ARM64_REG_S0 + i, fbits(v))
        uc.ctl_flush_tb()
        uc.emu_start(FN, RET, count=200000)
        assert uc.reg_read(UC_ARM64_REG_PC) == RET
        res = uc.mem_read(R, RSIZE)
        out.write(struct.pack('<12f16fffff', *cv, *cp, near, far, eps, 0.0))
        out.write(struct.pack('<B12f16f', fit_type, *st['lv'], *st['lp']))
        fv = st['fv'] or [0.0] * 12
        fd = st['fd'] or (0.0, 0.0)
        out.write(struct.pack('<BB12f16fff', st['fv'] is not None, st['fd'] is not None, *fv, *st['fp'], *fd))
        out.write(bytes(rec)); out.write(bytes(res))
        # the logged hook calls: kind, then the checks the host repeats
        out.write(struct.pack('<I', len(st['log'])))
        for e in st['log']:
            k = {BASIS: 0, BASIS2: 1, SLICE: 2, FIT: 3}[e[0]]
            vals = list(e[1:]) + [0] * (6 - len(e[1:]))
            out.write(struct.pack('<I6Q', k, *vals))

main()
