# Runs ubo_model_scene_view_write 0x80364ee0 (kind 1), ubo_view_camera_write 0x806dc520 with ubo_block_member_copy
# 0x80355380 (kind 2), ubo_view_m19_write 0x8007b3c0 (kind 3) and ubo_view_pool_write 0x80354ac0 (kind 4) under unicorn on whole views: several cameras, each with
# its block in every copy. Not reached: the calls of an alignment getter that is neither the default nor the test's
# between two reads of the same vtable, and the storage blocks' getter 0x80365940 (a camera's block is a uniform block).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/view_cameras/emu.py <cases.bin> [n] [seed]
import math, struct, sys
sys.path.insert(0, 'hr/port/tests')
from arena import *

emu = Emu(((0x80364ee0, 0x80365934), (0x806dc520, 0x806dde10), (0x8007b3c0, 0x8007b510), (0x80354ac0, 0x8035537c), (0x80355650, 0x80355990)), code=((0x80355380, 0x80355600),))
DEFAULT_ALIGN = struct.unpack_from('<Q', emu.img, 0x84cb56e0 - B)[0]
OFFS = [0x0, 0xe0, 0x120, 0x140, 0x150, 0x230, 0x290, 0x2a0, 0x3a0, 0x3b0, 0x3b8, 0x3c0, 0x400, 0x410, 0x420, 0x428, 0x430,
        0x440, 0x780, 0x7c0, 0x920, 0x940, 0x9d0, 0xc10, 0x3030, 0x3040]
SIZE = 0x3500
ENDS = OFFS[1:] + [0x34f0]
fl = lambda rng, n, lo=-2.0, hi=2.0: struct.pack('<%df' % n, *(rng.uniform(lo, hi) for _ in range(n)))

def layout(rng):
    return emu.new(q(emu.new(b''.join(struct.pack('<IIHH', 1, o, (e - o) // 4, rng.randrange(4)) for o, e in zip(OFFS, ENDS)))))
def vtable(rng):
    # (the default getter answers 0x100: only when the case's alignment is that)
    return emu.vtable(v28=DEFAULT_ALIGN if emu.align == 0x100 and rng.random() < .5 else emu.s_align)
def block(rng, lay, count, size=SIZE, base=True, elements=1):
    b = emu.rnd(0x88)
    mem = emu.alloc(((size + 0xff) & ~0xff) * max(count, 1) * elements + 0x40, 64)
    off = rng.choice([0, 0x40])
    inner = emu.rnd(0x118); struct.pack_into('<QI', inner, 0x100, mem, rng.choice([0, 4, 0xfffffff])); inner = emu.new(inner)
    cur = rng.randrange(max(count, 1))
    stride = ((size + emu.align - 1) & -emu.align) * elements
    emu.uc.mem_write(mem, rng.randbytes(((size + 0xff) & ~0xff) * max(count, 1) * elements + 0x40))
    cpu = mem + off + cur * stride
    null = q(0, 0, emu.new(q(0, 0, 0)))
    struct.pack_into('<Q', b, 0, vtable(rng)); struct.pack_into('<QQQ', b, 0x10, lay, cpu, off)
    struct.pack_into('<QQIIHB', b, 0x30, rng.choice([0, inner, inner]), emu.new(q(0, 0, inner)) if base else rng.choice([0, emu.new(q(0, 0, 0)), emu.new(q(0, 0, emu.new(bytes(0x110))))]),
                     size, 0, elements, cur << 4 | count)
    return b
def edge(rng, normal):
    k = rng.random()
    return 0.0 if k < .06 else -normal if k < .1 else normal

def camera(rng, lay, count, start):
    v = emu.rnd(0x480)
    k = [rng.gauss(0, 1) for _ in range(4)]; s = math.sqrt(sum(x * x for x in k)); w, x, y, z = (c / s for c in k)
    rot = [[1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)], [2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)],
           [2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)]]
    scale = rng.choice([1.0, 1.0, rng.uniform(.1, 4)])
    rows = [[c * scale for c in r] + [rng.uniform(-1000, 1000)] for r in rot]
    if rng.random() < .07: rows[rng.randrange(3)][0:3] = [0.0] * 3
    v[0:0x30] = struct.pack('<12f', *(c for r in rows for c in r))
    v[0x68:0x2a8] = fl(rng, 144)
    near = edge(rng, rng.uniform(.05, 10)); far = near if rng.random() < .05 else edge(rng, near + rng.uniform(1, 30000))
    struct.pack_into('<8f', v, 0x228, near, far, rng.uniform(.2, 2.5), edge(rng, rng.uniform(.5, 3)), rng.uniform(0, 4), edge(rng, rng.uniform(.1, 3)), 1.0, .5)
    v[0x248:0x250] = fl(rng, 2)
    v[0x2c8] = rng.getrandbits(8); v[0x2c9] = rng.randrange(4)
    occluder, grid = rng.choice([0, emu.alloc(16)]), rng.choice([0, emu.new(rng.randbytes(0x2420))])
    struct.pack_into('<QQQ', v, 0x2d0, occluder, rng.choice([0, emu.new(rng.randbytes(0x430))]), grid)
    struct.pack_into('<f', v, 0x2ec, rng.choice([2.0, rng.uniform(-4, 4)]))
    v[0x3e0:0x468] = block(rng, lay, count, elements=rng.choice([1, 1, 2]))
    struct.pack_into('<HB', v, 0x468, rng.getrandbits(16) & rng.getrandbits(16), rng.getrandbits(8) & 0xfe | start)
    return v

def view(rng, cams, lay, count):
    r = emu.rnd(0x604)
    data = b''.join(bytes(camera(rng, lay, count, rng.random() < .85)) for _ in range(cams))
    struct.pack_into('<IIQ', r, 0x10, cams, 0, emu.new(data or bytes(16)))
    struct.pack_into('<Q', r, 0x5e8, rng.choice([0, emu.new(emu.rnd(0xb0))]))
    return r

def case(rng, out):
    emu.begin(rng)
    kind = rng.choice([1, 2, 2, 2, 3, 4, 4, 4])
    lay = layout(rng); count = rng.choice([1, 2, 2, 3, 0])
    if kind == 2 and count == 0: count = 0
    if kind == 1:
        r = view(rng, rng.choice([0, 1, 2]), lay, max(count, 2))
        envs = rng.choice([0, 1, 2]); e = b''
        for _ in range(envs):
            k = emu.rnd(0xc8); k[:0x88] = block(rng, lay, 2, 0x80, rng.random() < .8); e += bytes(k)
        struct.pack_into('<IIQ', r, 0x590, envs, 0, emu.new(e or bytes(16)))
        tabs = rng.choice([0, 1, 3]); struct.pack_into('<IIQ', r, 0x448, tabs, 0, emu.new(emu.rnd(0x18 * tabs) or bytes(16)))
        prims = emu.new(bytes(8) + q(*(rng.getrandbits(64) for _ in range(32))))
        emu.put(0x84ea1ba8, 'Q', prims)
        emu.run(out, 1, 0x80364ee0, (emu.new(r), rng.choice([0xffffffff, 0, 1, 1]), prims))
    elif kind == 2:
        r = emu.new(view(rng, rng.choice([0, 1, 1, 2, 3]), lay, count))
        emu.put(r + 0x5e0, 'I', rng.getrandbits(32))
        mode = rng.choice([0, 0, 1, 0x100]); emu.put(0x84e9f6c0, 'I', mode)
        emu.run(out, 2, 0x806dc520, (r, rng.choice([0, 0, 1, 2, 3]), mode))
    elif kind == 4:
        n = rng.choice([1, 2, 3])
        r = emu.new(view(rng, n, lay, max(count, 1)))
        emu.put(r + 0x5e0, 'I', rng.getrandbits(32))
        mode = rng.choice([0, 0, 1, 0x100]); emu.put(0x84e9f6c0, 'I', mode)
        c = camera(rng, lay, 1, 1)   # (another camera's matrices and frustum)
        index = rng.randrange(n + 1); cam = struct.unpack('<Q', bytes(emu.uc.mem_read(r + 0x18, 8)))[0] + 0x480 * (index if index < n else 0)
        c = emu.new(c) if rng.random() < .6 else cam
        emu.run(out, 4, 0x80354ac0, (r, index, c, c + 0x60 + 0x148, c + 0x60, rng.choice([0, 1, 1, 2]), rng.choice([0, 0, 1, 2]), mode))
    else:
        r = emu.new(view(rng, 1, lay, max(count, 1)))
        colors = rng.randbytes(64); emu.uc.mem_write(0x84ea2788, colors)
        emu.run(out, 3, 0x8007b3c0, (r, *(rng.getrandbits(32) for _ in range(4)), emu.new(fl(rng, 12)), emu.new(fl(rng, 2)), emu.new(colors)))

main(case, emu.report)
