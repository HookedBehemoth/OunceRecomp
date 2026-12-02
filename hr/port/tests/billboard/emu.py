# Runs the engine's billboard bone matrix shape_billboard_matrix 0x814ffe20 (nn::g3d::SkeletonObj::CalculateBillboardMtx)
# under unicorn with its real callees: the mode dispatch shape_billboard_mode_apply 0x81501860 and, through its table
# g_8489ab30, the six mode functions (world view vector 0x81501930, world view point 0x81501a00, screen view vector
# 0x81501bb0, screen view point 0x815016c0, Y axis view vector 0x81501c50, Y axis view point 0x81501db0). Writes the cases
# with the engine's results for host_libs.cpp. pacibsp / autibsp / retab patched over 0x814ffe20..0x81501f58.
# Inputs: the modes 2..7 (the caller never passes 0 or 1: mode 1's table entry is null) with random high flag bits;
# camera matrices: rotation times a uniform scale plus a translation, or a general matrix (|det| >= 0.2), or one with a
# zero column (det 0: the engine's inverse is zero); bone world matrices: rotation times a per-axis scale plus a
# translation, with axis-aligned specials (the bone's Y axis along the view direction, the bone at the viewpoint, a zero
# Y column) that take the modes' fallbacks; screen directions random or zero; combine-world bit 0 random. The padding
# lanes (w) are zero, as in the game's matrices.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/billboard/emu.py <cases.bin> [n] [seed]
import math, random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for a in range(0x814ffe20, 0x81501f58, 4):
    w = struct.unpack_from('<I', img, a - B)[0]
    if w in (0xd503237f, 0xd50323ff):
        struct.pack_into('<I', img, a - B, 0xd503201f)
    elif w == 0xd65f0fff:
        struct.pack_into('<I', img, a - B, 0xd65f03c0)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
D, STK, END = 0x10000000, 0x20000000, 0x30000000
uc.mem_map(D, 0x10000)
uc.mem_map(STK, 0x10000)
uc.mem_map(END, 0x1000)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
ENTRY = 0x814ffe20
# The fallback blocks of the view-point and Y-axis modes (the up vector along the facing direction, then also along
# the view Y / Z axis); printed as coverage to stderr
FALLBACKS = [0x81501afc, 0x81501b28, 0x81501b84, 0x815017b0, 0x815017dc, 0x81501838, 0x81501d88, 0x81501eac,
             0x81501ed8, 0x81501f34]
reached = set()


def cover(uc, addr, size, ud):
    reached.add(addr)


for a in FALLBACKS:
    uc.hook_add(UC_HOOK_CODE, cover, begin=a, end=a)
NB = 4
SKEL, BONES, STATES, WORLDS, CAM, OUT = D, D + 0x100, D + 0x400, D + 0x800, D + 0xc00, D + 0xd00


def rotation(rng):
    # a random unit quaternion's matrix, columns
    q = [rng.gauss(0, 1) for _ in range(4)]
    n = math.sqrt(sum(v * v for v in q)) or 1.0
    w, x, y, z = (v / n for v in q)
    return [[1 - 2 * (y * y + z * z), 2 * (x * y + w * z), 2 * (x * z - w * y)],
            [2 * (x * y - w * z), 1 - 2 * (x * x + z * z), 2 * (y * z + w * x)],
            [2 * (x * z + w * y), 2 * (y * z - w * x), 1 - 2 * (x * x + y * y)]]


def mat(cols, t):
    return [list(cols[0]) + [0.0], list(cols[1]) + [0.0], list(cols[2]) + [0.0], list(t) + [0.0]]


def det3(c):
    return (c[0][0] * (c[1][1] * c[2][2] - c[1][2] * c[2][1]) - c[1][0] * (c[0][1] * c[2][2] - c[0][2] * c[2][1]) +
            c[2][0] * (c[0][1] * c[1][2] - c[0][2] * c[1][1]))


def camera(rng, force):
    k = 0.0 if force else rng.random()
    if k < 0.2:    # identity rotation: the axis-aligned specials stay exact
        return mat([[1, 0, 0], [0, 1, 0], [0, 0, 1]], [rng.randrange(-50, 50) for _ in range(3)])
    if k < 0.3:    # a general matrix
        while True:
            c = [[rng.uniform(-2, 2) for _ in range(3)] for _ in range(3)]
            if abs(det3(c)) >= 0.2:
                return mat(c, [rng.uniform(-100, 100) for _ in range(3)])
    if k < 0.33:   # singular: a zero column
        r = rotation(rng)
        r[rng.randrange(3)] = [0.0, 0.0, 0.0]
        return mat(r, [rng.uniform(-100, 100) for _ in range(3)])
    s = rng.choice([1.0, rng.uniform(0.5, 2.0)])
    r = rotation(rng)
    return mat([[v * s for v in col] for col in r], [rng.uniform(-100, 100) for _ in range(3)])


def world(rng, cam, force):
    identity = cam[0][:3] == [1, 0, 0] and cam[1][:3] == [0, 1, 0] and cam[2][:3] == [0, 0, 1]
    if force or rng.random() < (0.7 if identity else 0.1):    # axis-aligned with integer scales and translations
        sc = [rng.choice([1, 2, 0.5, -1]) for _ in range(3)]
        cols = [[sc[0], 0, 0], [0, sc[1], 0], [0, 0, sc[2]]]
        # the bone's Y axis along a view axis
        cols[1] = [0, 0, 0]
        cols[1][1 if force else rng.randrange(3)] = sc[1]
        t = [rng.randrange(-20, 20) for _ in range(3)]
        j = 0.5 if force else rng.random()
        if j < 0.3:       # the bone at the viewpoint (an identity camera: at minus its translation)
            t = [-cam[3][0], -cam[3][1], -cam[3][2]]
        elif j < 0.6:     # the bone on a view axis
            a = 1 if force else rng.choice([0, 1, 1, 2])
            t = [-cam[3][0], -cam[3][1], -cam[3][2]]
            t[a] += rng.choice([-5, 5, 10])
        if not force and rng.random() < 0.1:
            cols[1] = [0, 0, 0]
        return mat(cols, t)
    r = rotation(rng)
    sc = [rng.choice([1.0, rng.uniform(0.1, 10.0)]) for _ in range(3)]
    return mat([[v * sc[i] for v in r[i]] for i in range(3)], [rng.uniform(-100, 100) for _ in range(3)])


def pack(m):
    return struct.pack('<16f', *[v for col in m for v in col])


def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 3000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    for _ in range(n):
        mode = rng.randrange(2, 8)
        flags = mode | (rng.getrandbits(13) << 3 if rng.random() < 0.3 else 0)
        bone = rng.randrange(NB)
        combine = rng.choice([0, 1, rng.getrandbits(32)])
        # 3 %: the double fallback of the view-point modes (the up vector and the view Y axis both along the facing
        # direction: an identity camera, the bone on its Y axis with its Y column, a screen direction along Y)
        force = mode in (3, 5, 7) and rng.random() < 0.06
        cam = camera(rng, force)
        wm = world(rng, cam, force)
        k = rng.random()
        direction = (0.0, rng.choice([1.0, -2.0])) if force else (0.0, 0.0) if k < 0.1 else rng.choice([(1.0, 0.0), (-1.0, 0.0), (0.0, 1.0), (0.0, -2.0)]) if k < 0.2 else \
            (rng.uniform(-2, 2), rng.uniform(-2, 2))
        uc.mem_write(D, bytes(0x1000))
        uc.mem_write(SKEL + 0x10, struct.pack('<QQQ', BONES, STATES, WORLDS))
        uc.mem_write(BONES + 0x58 * bone + 0x2e, struct.pack('<H', flags))
        uc.mem_write(STATES + 0x60 * bone + 0x30, struct.pack('<2f', *direction))
        uc.mem_write(WORLDS + 0x40 * bone, pack(wm))
        uc.mem_write(CAM, pack(cam))
        uc.reg_write(UC_ARM64_REG_SP, STK + 0x8000)
        for r, v in zip((UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2, UC_ARM64_REG_X3, UC_ARM64_REG_X4),
                        (SKEL, OUT, CAM, bone, combine)):
            uc.reg_write(r, v)
        uc.reg_write(UC_ARM64_REG_X30, END)
        uc.ctl_flush_tb()
        uc.emu_start(ENTRY, END, count=100000)
        assert uc.reg_read(UC_ARM64_REG_PC) == END, hex(uc.reg_read(UC_ARM64_REG_PC))
        # File: u32 n; per case: u16 flags, u32 bone, u32 combine, the camera, the world matrix, the direction, the
        # result (0x40 bytes)
        out.write(struct.pack('<HII', flags, bone, combine) + pack(cam) + pack(wm) + struct.pack('<2f', *direction))
        out.write(bytes(uc.mem_read(OUT, 0x40)))
    print('coverage: %d / %d' % (len(reached), len(FALLBACKS)), file=sys.stderr)
    if len(reached) < len(FALLBACKS):
        print('unreached: ' + ' '.join(hex(a) for a in FALLBACKS if a not in reached), file=sys.stderr)


main()
