# Runs the engine's vfx_view_param_build 0x8027d040 and then vfx_view_param_finish 0x8027cde0 (the NnVfx3ViewParam
# block) under unicorn and writes each case with the engine's results for host_libs.cpp (nn::vfx::ViewParam::Build /
# Finish, libs/src/vfx/vfx_ViewParam.cpp).
# Image code run as is (pacibsp patched to nop, retab to ret): the two functions, f_814e6be0 (the 4x3 to 4x4 store)
# and util_hash64_block 0x812bb500.
# Arguments: x0 the block, w1 / w2 the viewport width / height, q0..q3 the view (four columns, x y z; lane 3 random
# garbage, finite and below 1000, in a third of the cases), q4..q7 the projection (four columns), [sp] near and [sp + 8] far (the vector
# registers are taken); Finish: s0 / s1.
# Cases: the block prefilled with random bytes or the defaults; views: camera rotations with translations, scaled /
# skewed / random, singular (a zero or repeated column, zero), specials; projections: perspective (both depth
# conventions), orthographic, random, singular, specials; viewports 1..4096, sometimes 0 or negative.
# File: u32 n; per case: the block before (0x208), the view (0x40), the projection (0x40), s32 width, s32 height,
# f32 near, far, scale, fovY; the block after Build (0x208); the block after Finish (0x208).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/vfx_view_param/emu.py <cases.bin> [n] [seed]
import math, random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
BUILD, FINISH = 0x8027d040, 0x8027cde0
COVER = [(BUILD, 477), (FINISH, 12), (0x814e6be0, 20), (0x812bb500, 154)]
DATA, STK, END = 0x10000000, 0x20000000, 0x30000000

img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for lo, n in COVER:
    for a in range(lo, lo + 4 * n, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd503233f):
            struct.pack_into('<I', img, a - B, 0xd503201f)
        elif w in (0xd65f0fff, 0xd65f0bff):
            struct.pack_into('<I', img, a - B, 0xd65f03c0)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
uc.mem_map(DATA, 0x1000)
uc.mem_map(STK, 0x10000)
uc.mem_map(END, 0x1000)
uc.mem_write(END, struct.pack('<I', 0xd65f03c0))
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)

COV = set()
for lo, n in COVER:
    COV.update(range(lo, lo + 4 * n, 4))
hits = set()


def block(uc, addr, size, ud):
    for a in range(addr, addr + size, 4):
        if a in COV:
            hits.add(a)


uc.hook_add(UC_HOOK_BLOCK, block)


def fb(x):
    return struct.unpack('<I', struct.pack('<f', x))[0]


def f32(x):
    return struct.unpack('<f', struct.pack('<f', x))[0]


SPECIALS = [0, 0x80000000, 0x7f800000, 0xff800000, 0x7fc00000, 0xffc00000, 0x00000001, 0x7f7fffff, 0x3f800000]


def run(entry, x, q, s=(), stack=b''):
    for i in range(32):
        uc.reg_write(UC_ARM64_REG_Q0 + i, 0)
    for i, v in enumerate(x):
        uc.reg_write(UC_ARM64_REG_X0 + i, v & 0xffffffffffffffff)
    for i, v in enumerate(q):
        uc.reg_write(UC_ARM64_REG_Q0 + i, v)
    for i, v in enumerate(s):
        uc.reg_write(UC_ARM64_REG_Q0 + i, v)
    sp = STK + 0x8000
    uc.mem_write(sp, stack + bytes(16))
    uc.reg_write(UC_ARM64_REG_SP, sp)
    uc.reg_write(UC_ARM64_REG_X30, END)
    uc.emu_start(entry, END, count=200000)
    assert uc.reg_read(UC_ARM64_REG_PC) == END


def vec(words):
    v = 0
    for i, w in enumerate(words):
        v |= (w & 0xffffffff) << (32 * i)
    return v


def rotation(rng):
    # a random rotation (unit quaternion) as three columns
    q = [rng.gauss(0, 1) for _ in range(4)]
    n = math.sqrt(sum(c * c for c in q)) or 1.0
    w, x, y, z = (c / n for c in q)
    m = [[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
         [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
         [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]]
    return [[m[r][c] for r in range(3)] for c in range(3)]   # columns


def make_view(rng):
    k = rng.random()
    if k < 0.6:
        cols = rotation(rng)
        t = [rng.uniform(-5000, 5000) for _ in range(3)]
        cols = cols + [t]
    elif k < 0.75:
        cols = rotation(rng)
        s = [rng.choice([1, rng.uniform(0.01, 100)]) for _ in range(3)]
        cols = [[c * s[i] for c in cols[i]] for i in range(3)]
        cols = [[c + rng.uniform(-0.3, 0.3) for c in col] for col in cols]
        cols.append([rng.uniform(-100, 100) for _ in range(3)])
    elif k < 0.85:
        cols = [[rng.uniform(-10, 10) for _ in range(3)] for _ in range(4)]
    elif k < 0.95:
        cols = rotation(rng) + [[rng.uniform(-100, 100) for _ in range(3)]]
        kind = rng.randrange(4)
        if kind == 0:
            cols[rng.randrange(3)] = [0.0, 0.0, 0.0]
        elif kind == 1:
            i = rng.randrange(3)
            cols[(i + 1) % 3] = list(cols[i])
        elif kind == 2:
            cols = [[0.0, 0.0, 0.0] for _ in range(4)]
        else:
            cols[2] = [0.0, 0.0, 0.0]
            cols[0][2] = cols[1][2] = 0.0   # the view direction of zero length
    else:
        cols = rotation(rng) + [[rng.uniform(-100, 100) for _ in range(3)]]
    words = [[fb(c) for c in col] for col in cols]
    if k >= 0.95:
        for _ in range(rng.randrange(1, 4)):
            words[rng.randrange(4)][rng.randrange(3)] = rng.choice(SPECIALS)
    # (lane 3 garbage, finite and small: the engine's determinant subtracts the lanes' product from itself)
    lane3 = [fb(rng.uniform(-1000, 1000)) if rng.random() < 0.33 else 0 for _ in range(4)]
    return [col + [lane3[i]] for i, col in enumerate(words)]


def make_proj(rng):
    k = rng.random()
    m = [[0.0] * 4 for _ in range(4)]   # m[row][col]
    if k < 0.6:
        fovy = rng.uniform(0.1, 2.8)
        aspect = rng.uniform(0.3, 3.0)
        n = rng.uniform(0.01, 10)
        f = n + rng.uniform(1, 100000)
        t = 1 / math.tan(fovy / 2)
        m[0][0] = t / aspect
        m[1][1] = t
        if rng.random() < 0.5:
            m[2][2] = -(f + n) / (f - n)
            m[2][3] = -2 * f * n / (f - n)
        else:
            m[2][2] = -f / (f - n)
            m[2][3] = -f * n / (f - n)
        m[3][2] = -1.0
        if rng.random() < 0.2:
            m[0][2] = rng.uniform(-0.5, 0.5)
            m[1][2] = rng.uniform(-0.5, 0.5)
    elif k < 0.75:
        w, h = rng.uniform(1, 5000), rng.uniform(1, 5000)
        n, f = rng.uniform(-100, 10), rng.uniform(100, 100000)
        m[0][0], m[1][1], m[2][2] = 2 / w, 2 / h, -2 / (f - n)
        m[0][3], m[1][3], m[2][3] = rng.uniform(-1, 1), rng.uniform(-1, 1), -(f + n) / (f - n)
        m[3][3] = 1.0
    elif k < 0.85:
        m = [[rng.uniform(-10, 10) for _ in range(4)] for _ in range(4)]
    elif k < 0.95:
        m = [[rng.uniform(-10, 10) for _ in range(4)] for _ in range(4)]
        kind = rng.randrange(3)
        if kind == 0:
            m[rng.randrange(4)] = [0.0] * 4
        elif kind == 1:
            i = rng.randrange(4)
            m[(i + 1) % 4] = list(m[i])
        else:
            m = [[0.0] * 4 for _ in range(4)]
    else:
        m = [[rng.uniform(-10, 10) for _ in range(4)] for _ in range(4)]
    words = [[fb(m[r][c]) for r in range(4)] for c in range(4)]   # columns
    if k >= 0.95:
        for _ in range(rng.randrange(1, 4)):
            words[rng.randrange(4)][rng.randrange(4)] = rng.choice(SPECIALS)
    return words


def make_prefill(rng):
    if rng.random() < 0.5:
        return bytes(rng.getrandbits(8) for _ in range(0x208))
    b = bytearray(0x208)
    struct.pack_into('<2f', b, 0x20, 0.1, 1000.0)
    struct.pack_into('<4f', b, 0x30, 1.57079637, 1.57079637, 0.0, 0.001)
    struct.pack_into('<I', b, 0x0c, rng.getrandbits(32))
    return bytes(b)


def make_float(rng, lo, hi):
    if rng.random() < 0.05:
        return rng.choice(SPECIALS)
    return fb(rng.uniform(lo, hi))


def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 3000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    for _ in range(n):
        pre = make_prefill(rng)
        view, proj = make_view(rng), make_proj(rng)
        w = rng.choice([rng.randrange(1, 4097), rng.randrange(1, 4097), rng.randrange(1, 4097), 0,
                        -rng.randrange(1, 100), rng.getrandbits(31)])
        h = rng.choice([rng.randrange(1, 4097), rng.randrange(1, 4097), rng.randrange(1, 4097), 0,
                        -rng.randrange(1, 100), rng.getrandbits(31)])
        near, far = make_float(rng, 0.001, 10), make_float(rng, 10, 100000)
        scale, fovy = make_float(rng, 0, 4), make_float(rng, 0, 3)
        uc.mem_write(DATA, pre)
        run(BUILD, (DATA, w, h), [vec(c) for c in view] + [vec(c) for c in proj],
            stack=struct.pack('<II', near, 0) + struct.pack('<II', far, 0))
        built = bytes(uc.mem_read(DATA, 0x208))
        run(FINISH, (DATA,), [], s=(scale, fovy))
        finished = bytes(uc.mem_read(DATA, 0x208))
        out.write(pre)
        out.write(b''.join(struct.pack('<4I', *c) for c in view))
        out.write(b''.join(struct.pack('<4I', *c) for c in proj))
        out.write(struct.pack('<ii4I', w, h, near, far, scale, fovy))
        out.write(built + finished)
    print('coverage: %d / %d' % (len(hits), len(COV)), file=sys.stderr)
    miss = sorted(COV - hits)
    if miss:
        print('unreached: ' + ' '.join('%x' % a for a in miss[:40]), file=sys.stderr)


main()
