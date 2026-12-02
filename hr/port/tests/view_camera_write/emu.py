# Runs the engine's ubo_view_camera_write 0x806dc520 on one view (a1 0: m4 from the last copy) under unicorn and writes
# the cases with the members it writes from the view's own record for host_libs.cpp: m0, m1, m18, m22, m24.
# The view record: random matrices and frustum fields, near / far / tan / aspect with their edge cases (0, negative,
# equal), the projection sign and depth mode bytes, the plane flags, the pipeline mask and the range flag g_84e9f6c0.
# The block: the c3 layout's offsets, two copies (the current one 1), the default alignment slot (no virtual calls), no
# light cluster and no depth grid.
# File: u32 n; per case: the view record 0x480, u32 the pipeline mask, u32 the range flag, then the written members
# m0 0xe0, m1 0x40, m18 0x10, m22 0x224, m24 0x10 (the copy filled with 0xa5 before).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/view_camera_write/emu.py <cases.bin> [n] [seed]
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for lo, hi in ((0x806dc520, 0x806ddc00),):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff):
            struct.pack_into('<I', img, a - B, 0xd503201f)
        elif w == 0xd65f0fff:
            struct.pack_into('<I', img, a - B, 0xd65f03c0)
DEFAULT_ALIGN = struct.unpack_from('<Q', img, 0x84cb56e0 - B)[0]
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
D, STK, STUB = 0x10000000, 0x20000000, 0x30000000
END = STUB + 0x800
uc.mem_map(D, 0x40000)
uc.mem_map(STK, 0x10000)
uc.mem_map(STUB, 0x1000)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)

PIPE, V, VT, LAYOUT, X, Y, BASE = D, D + 0x1000, D + 0x2000, D + 0x2100, D + 0x2400, D + 0x2500, D + 0x10000
OFFS = [0x0, 0xe0, 0x120, 0x140, 0x150, 0x230, 0x290, 0x2a0, 0x3a0, 0x3b0, 0x3b8, 0x3c0, 0x400, 0x410, 0x420, 0x428, 0x430,
        0x440, 0x780, 0x7c0, 0x920, 0x940, 0x9d0, 0xc10, 0x3030, 0x3040]
SIZE = 0x3500
ENDS = OFFS[1:] + [0x34f0]
layout = b''.join(struct.pack('<IIHH', 1, o, (e - o) // 4, 0) for o, e in zip(OFFS, ENDS))
CUR = BASE + SIZE   # (copy 1; copy 0 at BASE)
MEMBERS = ((0x0, 0xe0), (0xe0, 0x40), (0x780, 0x10), (0x9d0, 0x224), (0x3030, 0x10))


def f32(x):
    return struct.pack('<f', x)


def floats(rng, n, lo=-2.0, hi=2.0):
    return b''.join(f32(rng.uniform(lo, hi)) for _ in range(n))


def edge(rng, normal):
    k = rng.random()
    if k < 0.06:
        return 0.0
    if k < 0.1:
        return -normal
    return normal


def view_record(rng):
    v = bytearray(rng.getrandbits(8) for _ in range(0x480))
    # (a camera's view: a rotation, scaled now and then, and a translation; a row of zeros: singular)
    q = [rng.gauss(0, 1) for _ in range(4)]
    s = sum(x * x for x in q) ** 0.5
    w, x, y, z = (c / s for c in q)
    rot = [[1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)],
           [2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)],
           [2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)]]
    scale = rng.choice([1.0, 1.0, rng.uniform(0.1, 4.0)])
    rows = [[rot[r][c] * scale for c in range(3)] + [rng.uniform(-1000, 1000)] for r in range(3)]
    if rng.random() < 0.05:
        rows[rng.randrange(3)][0:3] = [0.0, 0.0, 0.0]
    v[0:0x30] = b''.join(f32(c) for r in rows for c in r)
    F = 0x60
    v[F + 0x08:F + 0x48] = floats(rng, 16)
    v[F + 0x48:F + 0xa8] = floats(rng, 24, -500, 500)
    v[F + 0xa8:F + 0x1c8] = floats(rng, 12 + 12 + 16 + 16 + 16)
    near = edge(rng, rng.uniform(0.05, 10.0))
    far = near if rng.random() < 0.05 else edge(rng, near + rng.uniform(1.0, 30000.0))
    tan = edge(rng, rng.uniform(0.1, 3.0))
    aspect = edge(rng, rng.uniform(0.5, 3.0))
    struct.pack_into('<8f', v, F + 0x1c8, near, far, rng.uniform(0.2, 2.5), aspect, rng.uniform(0, 4), tan, rng.uniform(0, 4),
                     rng.uniform(0, 1))
    v[F + 0x1e8:F + 0x1f0] = floats(rng, 2, -0.5, 0.5)
    v[F + 0x268] = rng.getrandbits(8)
    v[F + 0x269] = rng.randrange(4)
    struct.pack_into('<f', v, 0x2ec, rng.choice([2.0, rng.uniform(-4, 4)]))
    struct.pack_into('<QQ', v, 0x2d0, 0, 0)
    struct.pack_into('<Q', v, 0x2e0, 0)
    struct.pack_into('<H', v, 0x468, rng.getrandbits(16))
    v[0x46a] = rng.getrandbits(8) | 1
    # (the block: [+0x3e0] the vtable-like object, +0x3f0 the layout, +0x3f8 the current copy, +0x400 the offset, +0x418
    # the memory object chain to the base, +0x420 the size, +0x428 the stride, +0x42a the copy state)
    struct.pack_into('<QQQQ', v, 0x3e0, VT, 0, 0, CUR)
    struct.pack_into('<Q', v, 0x3f0, LAYOUT + 0x200)
    struct.pack_into('<QQQ', v, 0x400, 0, 0, 0)
    struct.pack_into('<Q', v, 0x418, X)
    struct.pack_into('<IIHB', v, 0x420, SIZE, 0, 1, 0x12)
    return v


def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 2000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    uc.mem_write(VT, struct.pack('<Q', 0) * 5 + struct.pack('<Q', DEFAULT_ALIGN))
    uc.mem_write(LAYOUT, layout)
    uc.mem_write(LAYOUT + 0x200, struct.pack('<Q', LAYOUT))
    uc.mem_write(X + 0x10, struct.pack('<Q', Y))
    uc.mem_write(Y + 0x100, struct.pack('<Q', BASE))
    out.write(struct.pack('<I', n))
    for _ in range(n):
        v = view_record(rng)
        mask, flag = rng.getrandbits(32), rng.choice([0, 0, 1, 0x100])
        uc.mem_write(V, bytes(v))
        uc.mem_write(PIPE, b'\0' * 0x600)
        uc.mem_write(PIPE + 0x10, struct.pack('<i', 1))
        uc.mem_write(PIPE + 0x18, struct.pack('<Q', V))
        uc.mem_write(PIPE + 0x5e0, struct.pack('<I', mask))
        uc.mem_write(0x84e9f6c0, struct.pack('<I', flag))
        uc.mem_write(BASE, b'\xa5' * (2 * SIZE))
        uc.reg_write(UC_ARM64_REG_SP, STK + 0x8000)
        uc.reg_write(UC_ARM64_REG_X0, PIPE)
        uc.reg_write(UC_ARM64_REG_X1, 0)
        uc.reg_write(UC_ARM64_REG_X30, END)
        uc.ctl_flush_tb()
        uc.emu_start(0x806dc520, END, count=2000000)
        assert uc.reg_read(UC_ARM64_REG_PC) == END, hex(uc.reg_read(UC_ARM64_REG_PC))
        out.write(bytes(v))
        out.write(struct.pack('<II', mask, flag))
        for o, s in MEMBERS:
            out.write(bytes(uc.mem_read(CUR + o, s)))


main()
