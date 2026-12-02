# Runs the engine's view_main_records_set 0x8035a240 (kind 0) and view_camera_set 0x8035a410 (kind 1) under unicorn,
# with the frustum code (sead_persp_proj_inline_b 0x8035a8c0, f_8035bf10, frustum_corners_set 0x80361370), math_tanf and
# mtx34_inverse from the image. view_frustum_cluster_frame_begin 0x80365cf0 is stubbed and logged.
# The case: four view records of random bytes, a view count 0..4, the camera holder's flags, an attachment or none, the
# main and the default camera and projection; cameras are rotations with a translation (sometimes scaled, sometimes with
# a row of zeros), the projections perspective or orthographic with the image's own functions.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/camera_views/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 kind, index, argument, view count, holder flags, has camera, has projection, has
# attachment, the depth mode; u64 user data; 4 cameras 0x30 (main, default, attachment, kind 1's cull camera); 3
# projections (u32 class 0 perspective 1 orthographic, 0xf0 bytes before; main, default, attachment); the views 4 x 0x480
# before; then the views after, the projections' 0xf0 after, u32 the cluster call's count and its two offsets (the
# cluster's on the pipeline, the frustum's on the views).
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for lo, hi in ((0x8035a000, 0x8035d800), (0x80360a00, 0x80361700), (0x85750000, 0x85760000)):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
        if w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
for g in (0x84e9f6f8, 0x84dffa78, 0x84dffa88, 0x84e9f6d8):
    img[g - B] = 1   # (the type statics are set up)
CLUSTER = 0x80365cf0
struct.pack_into('<I', img, CLUSTER - B, 0xd65f03c0)
def img64(a): return struct.unpack_from('<Q', img, a - B)[0]
T_NO, OFF_F, OFF_O, M_ORTHO, M_PERSP, ROT, NEAR, NEAR_O, FAR, FAR_O, FOVY, FOVY_O, ASP, ASP_O = (img64(a) for a in (
    0x84cb4cc8, 0x84cb4c78, 0x84cb4c88, 0x84cb4c90, 0x84cb4c80, 0x84cb4c50, 0x84cb4c58, 0x84ca9d00, 0x84cb4c60,
    0x84ca9d08, 0x84cb4c68, 0x84ca9d18, 0x84cb4c70, 0x84ca9d10))
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
D, STK, END = 0x10000000, 0x20000000, 0x30000000
uc.mem_map(D, 0x20000); uc.mem_map(STK, 0x10000); uc.mem_map(END, 0x1000)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
PIPE, VIEWS, HOLDER, CAM, PROJ, VTP, VTO, ATT = D, D + 0x8000, D + 0xa000, D + 0xb000, D + 0xc000, D + 0xd000, D + 0xd100, D + 0xe000
G_CAM, G_PROJ, G_MODE = img64(0x84cb5840), img64(0x84cb5848), 0x84e9f6c0
log = []
uc.hook_add(UC_HOOK_CODE, lambda u, a, s, d: log.append((u.reg_read(UC_ARM64_REG_X0) - PIPE, u.reg_read(UC_ARM64_REG_X1) - VIEWS)), begin=CLUSTER, end=CLUSTER)
RANGES = ((0x8035a240, 0x8035a404), (0x8035a410, 0x8035a70c))
cov = set()
def block(u, a, size, d):
    for x in range(a, a + size, 4):
        if any(lo <= x < hi for lo, hi in RANGES): cov.add(x)
uc.hook_add(UC_HOOK_BLOCK, block)

def fl(*x): return struct.pack('<%df' % len(x), *x)
def camera(rng):
    q = [rng.gauss(0, 1) for _ in range(4)]
    s = sum(x * x for x in q) ** 0.5
    w, x, y, z = (c / s for c in q)
    rot = [[1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)],
           [2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)],
           [2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)]]
    k = rng.choice([1.0, 1.0, 1.0, rng.uniform(0.5, 2.0)])
    rows = [[v * k for v in r] + [rng.uniform(-200, 200)] for r in rot]
    if rng.random() < 0.04: rows[rng.randrange(3)][:3] = [0.0, 0.0, 0.0]
    return fl(*(v for r in rows for v in r))
def projection(rng):
    ortho = rng.random() < 0.25
    p = bytearray(0xf0)
    struct.pack_into('<Q', p, 0, VTO if ortho else VTP)
    p[8] = 1; p[9] = 1; p[0xa] = rng.choice([0, 0, 1]); p[0xb] = rng.choice([0, 1, 2])
    struct.pack_into('<iff', p, 0x8c, rng.randrange(6), rng.choice([1.0, 0.5]), rng.choice([0.0, 1.0]))
    near, far = rng.uniform(0.05, 5.0), rng.uniform(50, 2000)
    if ortho: p[0x98:0xb0] = fl(near, far, rng.uniform(1, 50), -rng.uniform(1, 50), -rng.uniform(1, 50), rng.uniform(1, 50))
    else:
        import math
        fov = rng.uniform(0.3, 2.0)
        o = rng.choice([0.0, rng.uniform(-0.2, 0.2)])
        p[0x98:0xbc] = fl(near, far, fov, math.sin(fov / 2), math.cos(fov / 2), math.tan(fov / 2), rng.uniform(0.5, 2.5), o, o * 0.5)
    return (1 if ortho else 0), bytes(p)

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 3000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    vtp, vto = [0] * 13, [0] * 13
    vtp[0] = vto[0] = T_NO
    vtp[4:9] = [NEAR, FAR, FOVY, ASP, OFF_F]; vto[4:9] = [NEAR_O, FAR_O, FOVY_O, ASP_O, OFF_O]
    vtp[11], vto[11] = M_PERSP, M_ORTHO
    vtp[12] = vto[12] = ROT
    for _ in range(n):
        kind = rng.choice([0, 0, 1])
        index = rng.choice([0, 1, 2, 3, 4, 0xffffffff])
        arg = rng.choice([0, 1, 2, rng.getrandbits(32)])
        count = rng.choice([3, 4, 4, 0, 1, 2])
        flags = rng.choice([0, 0x23, 0x3, 0x22, 0x21, 0x2, rng.getrandbits(16)])
        hascam, hasproj, hasatt = (int(rng.random() < 0.75) for _ in range(3))
        mode = rng.choice([0, 1])
        user = rng.getrandbits(64)
        cams = [camera(rng) for _ in range(4)]
        if kind == 1 and rng.random() < 0.5: cams[3] = cams[0]
        projs = [projection(rng) for _ in range(3)]
        views = bytearray(rng.getrandbits(8) for _ in range(4 * 0x480))
        for v in range(4):
            views[0x480 * v + 0x30:0x480 * v + 0x60] = camera(rng)
            views[0x480 * v + 0x60 + 0xd8:0x480 * v + 0x60 + 0x108] = camera(rng)
            views[0x480 * v + 0x60 + 0x188:0x480 * v + 0x60 + 0x1c8] = fl(*(rng.uniform(-2, 2) for _ in range(16)))
        uc.mem_write(D, bytes(0x20000))
        uc.mem_write(VTP, struct.pack('<13Q', *vtp)); uc.mem_write(VTO, struct.pack('<13Q', *vto))
        uc.mem_write(VIEWS, bytes(views))
        for i in range(3): uc.mem_write(PROJ + 0x100 * i, projs[i][1])
        for i in range(4): uc.mem_write(CAM + 0x100 * i + 8, cams[i])
        uc.mem_write(ATT + 0x10, cams[2]); uc.mem_write(ATT + 0x160, struct.pack('<Q', PROJ + 0x200))
        uc.mem_write(HOLDER + 0x78, struct.pack('<QQ', CAM if hascam else 0, PROJ if hasproj else 0))
        uc.mem_write(HOLDER + 0x8a, struct.pack('<H', flags))
        uc.mem_write(HOLDER + 0x1f0, struct.pack('<Q', ATT if hasatt else 0))
        uc.mem_write(PIPE + 0x10, struct.pack('<IIQ', count, 0, VIEWS))
        uc.mem_write(PIPE + 0x5f0, struct.pack('<Q', HOLDER))
        uc.mem_write(PIPE + 0x54c0, struct.pack('<Q', user))
        uc.mem_write(0x84cb5840, struct.pack('<Q', CAM + 0x100)); uc.mem_write(0x84cb5848, struct.pack('<Q', PROJ + 0x100))
        uc.mem_write(G_MODE, struct.pack('<i', mode))
        log.clear()
        regs = [PIPE, arg] if kind == 0 else [PIPE, index, CAM + 8, PROJ, CAM + 0x308, PIPE + 0x54c0]
        for i, v in enumerate(regs): uc.reg_write(UC_ARM64_REG_X0 + i, v)
        uc.reg_write(UC_ARM64_REG_SP, STK + 0x8000); uc.reg_write(UC_ARM64_REG_LR, END)
        uc.ctl_flush_tb()
        uc.emu_start(0x8035a240 if kind == 0 else 0x8035a410, END, count=1000000)
        assert uc.reg_read(UC_ARM64_REG_PC) == END
        out.write(struct.pack('<9IQ', kind, index, arg, count, flags, hascam, hasproj, hasatt, mode, user))
        out.write(b''.join(cams))
        for c, p in projs: out.write(struct.pack('<I', c) + p)
        out.write(bytes(views)); out.write(bytes(uc.mem_read(VIEWS, 4 * 0x480)))
        for i in range(3): out.write(bytes(uc.mem_read(PROJ + 0x100 * i, 0xf0)))
        out.write(struct.pack('<I', len(log)))
        for e in log: out.write(struct.pack('<2I', *e))
    out.close()
    total = [x for lo, hi in RANGES for x in range(lo, hi, 4)]
    print('coverage: %d / %d' % (len(cov), len(total)), file=sys.stderr)
    print('unreached: ' + ' '.join('%x' % x for x in total if x not in cov), file=sys.stderr)

main()
