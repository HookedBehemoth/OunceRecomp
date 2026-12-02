# Runs the engine's sead_persp_proj_inline_b 0x8035a8c0 (with f_8035bf10 and math_tanf 0x8575c7f0 from the image) and
# math_tanf alone under unicorn on random / edge inputs; writes the cases with the engine's results for host.cpp.
# P's virtuals that are not the image's defaults are logging stubs (python, at STUBS): runtime_type (returns 0, P or
# another object), derived_update, get_offset (8 scripted bytes), update_matrix / rotate_matrix (16 scripted floats into
# x1), get_near / far / fovy / aspect (a scripted float). pacibsp / retab / autibsp patched; the static-init guards
# 0x84e9f6f8 / 0x84dffa78 / 0x84dffa88 / 0x84e9f6d8 set (done). A coverage count of the blocks reached goes to stderr.
# Then frustum_from_projection 0x80360a60 alone (with frustum_corners_set, f_8035bf10 and math_tanf from the image) on
# random F (its inverse view included), scalars, matrices and offsets, the matrix and the offset either separate or F's
# own F+0x148 / F+0x1e8 (light_local_shadow_update's call). Then f_8035bf10 alone on random F and M with w2 0..3.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/frustum_set/emu.py <cases.bin> [n_frustum] [n_tanf]
# [seed] [n_projection] [n_ortho]
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
img = bytearray(open(IMG, 'rb').read())
for lo, hi in ((0x8035a000, 0x8035c700), (0x80360a00, 0x80361700), (0x85750000, 0x85760000)):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
        if w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
for g in (0x84e9f6f8, 0x84dffa78, 0x84dffa88, 0x84e9f6d8):
    img[g - B] = 1
def img64(a): return struct.unpack_from('<Q', img, a - B)[0]
GOT = [0x84cb4cc8, 0x84cb4cd0, 0x84cb4cd8, 0x84cb4c78, 0x84cb4c88, 0x84cb4cb8, 0x84cb4c90, 0x84cb4c80, 0x84cb4cc0,
       0x84cb4c50, 0x84cb4c58, 0x84ca9d00, 0x84cb4c98, 0x84cb4c60, 0x84ca9d08, 0x84cb4ca0, 0x84cb4c68, 0x84ca9d18,
       0x84cb4ca8, 0x84cb4c70, 0x84ca9d10, 0x84cb4cb0]
K = [img64(a) for a in GOT]   # host.cpp's FrustumSetConstants in this order
(T_NOA, T_NOB, T_UPD, OFF_F, OFF_O, OFF_M, M_ORTHO, M_PERSP, M_EXPL, ROT, N_A, N_B, N_M, F_A, F_B, F_M, V_A, V_Z, V_M,
 A_A, A_O, A_M) = K
GMODE = 0x84e9f6c0

uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
DATA, DSIZE = 0x10000000, 0x10000        # host.cpp maps the same address
P, VT, F, CAM, OBJ, OBJVT = DATA, DATA + 0x100, DATA + 0x200, DATA + 0x480, DATA + 0x600, DATA + 0x700
STK, STUBS, RET = 0x20000000, 0x20100000, 0x20200000
uc.mem_map(DATA, DSIZE); uc.mem_map(STK, 0x10000); uc.mem_map(STUBS, 0x1000); uc.mem_map(RET, 0x1000)
SP = STK + 0x8000
S_RT, S_UPD, S_OFF, S_MAT, S_ROT, S_NEAR, S_FAR, S_FOVY, S_ASP = (STUBS + 0x10 * i for i in range(9))
for a in range(STUBS, STUBS + 0x100, 4): uc.mem_write(a, struct.pack('<I', 0xd65f03c0))   # ret
uc.mem_write(RET, struct.pack('<I', 0xd65f03c0))

SPECIAL = [0x7fc00000, 0xffc00000, 0x7f800001, 0x7fa00000, 0x7f800000, 0xff800000, 0, 0x80000000, 1, 0x80000001,
           0x007fffff, 0x00800000, 0x7f7fffff, 0xff7fffff, 0x3f800000, 0xbf800000, 0x29cccccd, 0x3f000000, 0xbf000000,
           0x1f13cd3b, 0x5f800000, 0x60000000, 0x3fc00000]
def fbits(x):
    if abs(x) > 3.4028234663852886e38: return 0x7f800000 | (0x80000000 if x < 0 else 0)   # (only the matrix terms)
    return struct.unpack('<I', struct.pack('<f', x))[0]
calm = [False]
def rf(rng, scale=100.0, special=0.05):
    if calm[0]: return fbits(rng.uniform(-scale, scale))
    r = rng.random()
    if r < special: return rng.choice(SPECIAL)
    if r < special + 0.02: return rng.getrandbits(32)
    if r < special + 0.06: return fbits(rng.choice([-1, 1]) * 2.0 ** rng.uniform(-40, 60))
    if r < special + 0.10: return fbits(float(rng.randint(-2, 2)))
    return fbits(rng.uniform(-scale, scale))

state = {}
log = []
cov = {}
def hook(uc, a, sz, ud):
    if 0x8035a8c0 <= a < 0x8035c640 or 0x80360a60 <= a < 0x803616c8:
        cov[a] = cov.get(a, 0) + 1
    if a == 0x857528c0: state['large'] = 1
    if STUBS <= a < STUBS + 0x100:
        x0, x1, x2, w3 = (uc.reg_read(r) for r in (UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2, UC_ARM64_REG_W3))
        k = (a - STUBS) // 0x10
        s = state
        if a == S_RT:
            log.append((k, x0, 0, 0, 0)); uc.reg_write(UC_ARM64_REG_X0, s['rt'])
        elif a == S_UPD: log.append((k, x0, 0, 0, 0))
        elif a == S_OFF:
            log.append((k, x0, 0, 0, 0)); uc.mem_write(x1, s['off'])
        elif a == S_MAT:
            log.append((k, x0, x1, 0, 0)); uc.mem_write(x1, s['mat'])
        elif a == S_ROT:
            log.append((k, x0, x1, x2, w3)); uc.mem_write(x1, s['rot'])
        else:
            log.append((k, x0, 0, 0, 0)); uc.reg_write(UC_ARM64_REG_S0, s['f'][k - 5])
uc.hook_add(UC_HOOK_CODE, hook, begin=0x8035a8c0, end=0x8035c640)
uc.hook_add(UC_HOOK_CODE, hook, begin=STUBS, end=STUBS + 0x100)
uc.hook_add(UC_HOOK_CODE, hook, begin=0x857528c0, end=0x857528c0)
uc.hook_add(UC_HOOK_CODE, hook, begin=0x80360a60, end=0x803616c8)

def call(entry, regs):
    for r, v in regs: uc.reg_write(r, v)
    uc.reg_write(UC_ARM64_REG_SP, SP); uc.reg_write(UC_ARM64_REG_LR, RET)
    uc.ctl_flush_tb()
    uc.emu_start(entry, RET, count=2000000)
    assert uc.reg_read(UC_ARM64_REG_PC) == RET, hex(uc.reg_read(UC_ARM64_REG_PC))

def put(buf, off, bits): struct.pack_into('<I', buf, off, bits & 0xffffffff)

def make_case(rng):
    p = bytearray(0xf0)
    # the class: the update_matrix / getters picked per case
    cls = rng.choice(['persp', 'persp', 'ortho', 'ortho', 'expl', 'hook'])
    vt = [0] * 13
    vt[0] = rng.choice([T_NOA, T_NOB, T_UPD, S_RT])
    vt[4] = rng.choice([N_A, N_B, N_M, S_NEAR]); vt[5] = rng.choice([F_A, F_B, F_M, S_FAR])
    vt[6] = rng.choice([V_A, V_Z, V_M, S_FOVY]); vt[7] = rng.choice([A_A, A_O, A_M, S_ASP])
    vt[8] = rng.choice([OFF_F, OFF_O, OFF_M, S_OFF]); vt[9] = S_UPD
    vt[11] = {'persp': M_PERSP, 'ortho': M_ORTHO, 'expl': M_EXPL, 'hook': S_MAT}[cls]
    vt[12] = rng.choice([ROT, ROT, ROT, S_ROT])
    struct.pack_into('<Q', p, 0, VT)
    p[8] = rng.choice([0, 1, 1, 1, 2]); p[9] = rng.choice([0, 1, 1, 3]); p[0xa] = rng.choice([0, 0, 1, 0x80])
    p[0xb] = rng.choice([0, 1, 2, 3, 0xff, 0x82])
    sc = rng.choice([1.0, 10.0, 1000.0])
    for i in range(16): put(p, 0xc + 4 * i, rf(rng, 2.0))
    for i in range(16): put(p, 0x4c + 4 * i, rf(rng, 2.0))
    put(p, 0x8c, rng.choice([0, 1, 2, 3, 4, 5, 6, -1, 0x7fffffff]))
    put(p, 0x90, rf(rng, 2.0)); put(p, 0x94, rf(rng, 2.0))
    for i in range(22): put(p, 0x98 + 4 * i, rf(rng, sc))
    nf = (rng.uniform(0.01, 10), rng.uniform(10, 5000))
    if rng.random() < 0.85:   # plausible near / far / fovy / aspect / 1/tan / bounds
        put(p, 0x98, fbits(nf[0])); put(p, 0x9c, fbits(nf[1]))
        fov = rng.uniform(0.1, 3.0)
        if cls == 'persp':
            put(p, 0xa0, fbits(fov)); put(p, 0xac, fbits(1 / max(1e-6, abs(__import__('math').tan(fov / 2)))))
            put(p, 0xb0, fbits(rng.uniform(0.3, 3)))
            if rng.random() < 0.5:
                put(p, 0xb4, 0); put(p, 0xb8, 0)
        if rng.random() < 0.5:
            put(p, 0xd8, fbits(nf[0])); put(p, 0xdc, fbits(nf[1])); put(p, 0xe0, fbits(fov))
    if rng.random() < 0.1: p[0x98:0x9c] = p[0x9c:0xa0]                  # near == far
    if not calm[0] and rng.random() < 0.05: put(p, 0xa0, rng.choice([fbits(1e9), fbits(-3e8), 0x7f800000, 0x7fc00000]))
    cam = bytearray(0x30)
    r = rng.random()
    if r < 0.1:
        for i in range(12): put(cam, 4 * i, 0 if rng.random() < 0.5 else rf(rng))
        zr = rng.randrange(3)
        for i in range(3): put(cam, 16 * zr + 4 * i, rng.choice([0, 0x80000000]))
    else:
        for i in range(12): put(cam, 4 * i, rf(rng, 2.0 if i % 4 != 3 else 100.0, 0.02))
    f = bytearray(rng.getrandbits(8) for _ in range(0x270))
    st = {'rt': rng.choice([0, P, OBJ]), 'off': bytes(struct.pack('<2I', rf(rng, 2), rf(rng, 2))),
          'mat': b''.join(struct.pack('<I', rf(rng, 2)) for _ in range(16)),
          'rot': b''.join(struct.pack('<I', rf(rng, 2)) for _ in range(16)),
          'f': [rf(rng, 100) for _ in range(4)]}
    if cls == 'hook' and rng.random() < 0.5:
        m = [0.0] * 16; m[14] = rng.choice([-1.0, 0.0]); m[15] = 1.0 if m[14] == 0 else 0.0
        m[0], m[5], m[10], m[11] = rng.uniform(0.2, 3), rng.uniform(0.2, 3), rng.uniform(-2, 2), rng.uniform(-2, 2)
        st['mat'] = struct.pack('<16f', *m)
    for k in (4, 5, 6, 7):   # the getter stubs: plausible values mostly
        if rng.random() < 0.8: st['f'][k - 4] = fbits([nf[0], nf[1], rng.uniform(0.1, 3), rng.uniform(0.3, 3)][k - 4])
    gm = rng.choice([0, 1, 2, 3])
    return p, vt, cam, f, st, gm

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 20000
    nt = int(sys.argv[3]) if len(sys.argv) > 3 else 200000
    rng = random.Random(int(sys.argv[4]) if len(sys.argv) > 4 else 1)
    out.write(struct.pack('<II', n, nt))
    out.write(struct.pack('<22Q', *K))
    out.write(struct.pack('<9Q', S_RT, S_UPD, S_OFF, S_MAT, S_ROT, S_NEAR, S_FAR, S_FOVY, S_ASP))
    ovt = [0] * 13; ovt[9] = S_UPD
    for i in range(n):
        calm[0] = rng.random() < 0.6   # (no special floats)
        p, vt, cam, f, st, gm = make_case(rng)
        state.clear(); state.update(st); log.clear()
        uc.mem_write(DATA, bytes(DSIZE))
        uc.mem_write(P, bytes(p)); uc.mem_write(VT, struct.pack('<13Q', *vt)); uc.mem_write(CAM, bytes(cam))
        uc.mem_write(F, bytes(f)); uc.mem_write(OBJ, struct.pack('<Q', OBJVT)); uc.mem_write(OBJVT, struct.pack('<13Q', *ovt))
        uc.mem_write(GMODE, struct.pack('<i', gm))
        call(0x8035a8c0, ((UC_ARM64_REG_X0, F), (UC_ARM64_REG_X1, CAM), (UC_ARM64_REG_X2, P)))
        out.write(bytes(p)); out.write(struct.pack('<13Q', *vt)); out.write(bytes(cam)); out.write(bytes(f))
        out.write(struct.pack('<QQI', st['rt'], len(log), state.get('large', 0))); out.write(st['off']); out.write(st['mat']); out.write(st['rot'])
        out.write(struct.pack('<4Ii', *st['f'], gm))
        out.write(bytes(uc.mem_read(P, 0xf0))); out.write(bytes(uc.mem_read(F, 0x270)))
        for e in log: out.write(struct.pack('<I4Q', e[0], e[1], e[2] & 0xffffffffffffffff, e[3], e[4]))
    # math_tanf alone
    tv = list(SPECIAL) + [0x3f490fda, 0x3f490fdb, 0x407b53d1, 0x407b53d2, 0x4016cbe3, 0x4016cbe4, 0x40e231d5,
                          0x40e231d6, 0x40afeddf, 0x40afede0, 0x4dc90fda, 0x39800000, 0x397fffff, 0x39000000]
    tv += [v | 0x80000000 for v in tv]
    tv += [0x4dc90fdb, 0x4dc90fdc, 0x7f7fffff, 0x7f000000, 0x5a000000, 0x6c000000, 0x4e000000]   # the large reduction
    tv += [v | 0x80000000 for v in tv[-7:]]
    while len(tv) < nt:
        r = rng.random()
        v = (rng.getrandbits(32) if r < 0.5 else fbits(rng.uniform(-30, 30)) if r < 0.7 else
             fbits(rng.uniform(-1e6, 1e6)) if r < 0.85 else rng.choice([0, 0x80000000]) | rng.randint(0x4dc90fdb, 0x7f7fffff))
        tv.append(v)
    for v in tv[:nt]:
        call(0x8575c7f0, ((UC_ARM64_REG_S0, v),))
        out.write(struct.pack('<II', v, uc.reg_read(UC_ARM64_REG_S0) & 0xffffffff))
    # frustum_from_projection alone
    npj = int(sys.argv[5]) if len(sys.argv) > 5 else n
    out.write(struct.pack('<I', npj))
    MBUF, OBUF = DATA + 0x800, DATA + 0x900
    for i in range(npj):
        mode = rng.randrange(4)
        calm[0] = rng.random() < 0.6
        f = bytearray(rng.getrandbits(8) for _ in range(0x270))
        for j in range(12): put(f, 0xd8 + 4 * j, rf(rng, 2.0 if j % 4 != 3 else 100.0, 0.02))
        sc = [rf(rng, 100) for _ in range(4)]
        if rng.random() < 0.8:
            nz, fz = rng.uniform(0.01, 10), rng.uniform(10, 5000)
            sc = [fbits(nz), fbits(fz) if rng.random() < 0.8 else fbits(30.0), fbits(rng.uniform(0.1, 3)),
                  fbits(rng.uniform(0.3, 3))]
        if rng.random() < 0.05: sc[1] = sc[0]
        if not calm[0] and rng.random() < 0.03: sc[2] = rng.choice([fbits(1e9), fbits(-3e8), 0x7f800000, 0x7fc00000])
        m = [rf(rng, 2.0) for _ in range(16)]
        r = rng.random()
        if r < 0.4:   # a perspective matrix
            n_, f_ = struct.unpack('<2f', struct.pack('<2I', sc[0], sc[1]))
            if not (abs(n_) < 1e30 and abs(f_) < 1e30): n_, f_ = 0.5, 100.0
            mm = [0.0] * 16
            mm[0], mm[5] = rng.uniform(0.2, 3), rng.uniform(0.2, 3)
            mm[2], mm[6] = rng.uniform(-0.3, 0.3), rng.uniform(-0.3, 0.3)
            d = (n_ - f_) if n_ != f_ else 1.0
            mm[10], mm[11] = (f_ + n_) / d, 2 * f_ * n_ / d
            mm[14] = -1.0
            m = [fbits(x) for x in mm]
        elif r < 0.7:  # an orthographic one
            mm = [0.0] * 16
            mm[0], mm[5], mm[10] = rng.uniform(0.001, 2), rng.uniform(0.001, 2), rng.uniform(-0.01, 0.01)
            mm[3], mm[7], mm[11] = rng.uniform(-1, 1), rng.uniform(-1, 1), rng.uniform(-2, 2)
            mm[15] = 1.0
            m = [fbits(x) for x in mm]
        off = [rf(rng, 1.0) if rng.random() < 0.5 else 0 for _ in range(2)]
        mb = struct.pack('<16I', *m); ob = struct.pack('<2I', *off)
        if mode & 1: f[0x148:0x188] = mb
        if mode & 2: f[0x1e8:0x1f0] = ob
        uc.mem_write(DATA, bytes(DSIZE))
        uc.mem_write(F, bytes(f)); uc.mem_write(MBUF, mb); uc.mem_write(OBUF, ob)
        state.clear()
        call(0x80360a60, ((UC_ARM64_REG_X0, F), (UC_ARM64_REG_X1, F + 0x148 if mode & 1 else MBUF),
                          (UC_ARM64_REG_X2, F + 0x1e8 if mode & 2 else OBUF), (UC_ARM64_REG_S0, sc[0]),
                          (UC_ARM64_REG_S1, sc[1]), (UC_ARM64_REG_S2, sc[2]), (UC_ARM64_REG_S3, sc[3])))
        out.write(struct.pack('<5I', mode, *sc)); out.write(mb); out.write(ob); out.write(bytes(f))
        out.write(struct.pack('<I', state.get('large', 0))); out.write(bytes(uc.mem_read(F, 0x270)))
    # f_8035bf10 alone, w2 0..3 (the callers pass F+0x269, 0 or 1: B16 / B17's w2 != 0 / >= 2 paths covered here)
    no = int(sys.argv[6]) if len(sys.argv) > 6 else n // 4
    out.write(struct.pack('<I', no))
    for i in range(no):
        calm[0] = rng.random() < 0.6
        f = bytearray(rng.getrandbits(8) for _ in range(0x270))
        m = [rf(rng, 2.0) for _ in range(16)]
        if rng.random() < 0.6:   # an inverse orthographic / perspective-like matrix
            mm = [rng.uniform(-3, 3) if rng.random() < 0.5 else 0.0 for _ in range(16)]
            mm[15] = rng.choice([1.0, rng.uniform(-2, 2), 0.0])
            m = [fbits(x) for x in mm]
        w2 = rng.randrange(4)
        mb = struct.pack('<16I', *m)
        uc.mem_write(DATA, bytes(DSIZE)); uc.mem_write(F, bytes(f)); uc.mem_write(MBUF, mb)
        call(0x8035bf10, ((UC_ARM64_REG_X0, F), (UC_ARM64_REG_X1, MBUF), (UC_ARM64_REG_X2, w2)))
        out.write(struct.pack('<I', w2)); out.write(mb); out.write(bytes(f)); out.write(bytes(uc.mem_read(F, 0x270)))
    out.close()
    blocks = sorted(cov)
    total = (0x8035c640 - 0x8035a8c0 + 0x803616c8 - 0x80360a60) // 4
    sys.stderr.write('coverage: %d / %d\n' % (len(cov), total))
    miss = [a for a in range(0x8035a8c0, 0x8035c640, 4) if a not in cov]
    sys.stderr.write('not reached: ' + ' '.join(hex(a) for a in miss[:400]) + '\n')
    miss = [a for a in range(0x80360a60, 0x803616c8, 4) if a not in cov]
    sys.stderr.write('frustum_from_projection / frustum_corners_set not reached: ' + ' '.join(hex(a) for a in miss) + '\n')

main()
