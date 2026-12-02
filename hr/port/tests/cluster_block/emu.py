# Runs ubo_view_small_block_write 0x80075d40 with view_frustum_cluster_header_write 0x800759b0 under unicorn. Their
# logf, powf and the vector copy 0x8353e530 run from the image. nvnMemoryPoolGetFlags answers the pool's word; the flush
# is logged. The blocks' alignments: 0x100 the uniform block's, the storage block's its own field's.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/cluster_block/emu.py <cases.bin> [n] [seed]
import struct, sys
sys.path.insert(0, 'hr/port/tests')
from arena import *

emu = Emu(((0x80075d40, 0x80076150), (0x800759b0, 0x80075bfc)), code=((0x8353e530, 0x8353e57c),))

s_uniform = emu.stub(lambda: 0x100)
s_storage = emu.stub(lambda: struct.unpack('<I', bytes(emu.uc.mem_read(emu.x(0) + 0x88, 4)))[0])

def block(rng, at, size, member):
    b = emu.rnd(0x88)
    storage = at == 0x4b8; align = emu.align if storage else 0x100
    stride = (size + align - 1) & -align
    mem = emu.new(rng.randbytes(4 * stride + 0x100))
    inner = emu.rnd(0x118); struct.pack_into('<QI', inner, 0x100, mem, rng.choice([0, 4, 0xfffffff])); inner = emu.new(inner)
    off, cur = rng.choice([0, 0x40]), rng.randrange(2)
    lay = emu.new(q(emu.new(member)))
    struct.pack_into('<Q', b, 0, emu.vtable(v28=s_storage if storage else s_uniform)); struct.pack_into('<QQQ', b, 0x10, lay, mem + off + cur * stride, off)
    struct.pack_into('<QQIIHB', b, 0x30, rng.choice([0, inner, inner]),
                     rng.choice([0, emu.new(q(0, 0, 0)), emu.new(q(0, 0, emu.new(bytes(0x110))))]) if storage and rng.random() < .05 else emu.new(q(0, 0, inner)),
                     size, 0, rng.choice([1, 1, 2]) if storage else 1, cur << 4 | 2)
    if rng.random() < .5: b[0x4b] |= 8
    else: b[0x4b] &= 0xf7
    return b

def case(rng, out):
    emu.begin(rng)
    r = emu.rnd(0x600)
    flags = rng.getrandbits(32) & ~9 | rng.choice([1, 1, 1, 1, 1, 1, 1, 0, 8, 9])
    types = rng.randrange(1, 17)
    struct.pack_into('<IiiiIIIi', r, 0, flags, 64, 64, rng.randrange(1, 40), rng.randrange(1, 40), rng.randrange(1, 40), rng.getrandbits(8), 0)
    r[0x24] = types
    near, far = rng.uniform(.05, 5), rng.uniform(50, 3000)
    struct.pack_into('<fff', r, 0x34, rng.choice([near, near * 3]), rng.choice([far, far / 4]), 1.0)
    struct.pack_into('<II', r, 0x44, rng.randrange(1, 30000), rng.randrange(30000, 4000000))
    struct.pack_into('<12f', r, 0x118, *(rng.uniform(-9, 9) for _ in range(12)))
    struct.pack_into('<16f', r, 0x1b8, *(rng.uniform(.2, 4) for _ in range(16)))
    struct.pack_into('<ff', r, 0x238, near, far); struct.pack_into('<f', r, 0x24c, rng.uniform(.1, 2))
    ty = lambda: rng.choice([8, 0xa, 1, 4, 2, 5, 9, 0xc])
    head = struct.pack('<IIHH', 1, 0, 0x24, 0x14) + struct.pack('<IIHH', 3, 0x90, 4, ty()) + struct.pack('<IIHH', 4, 0x1d0, 4, ty())
    r[0x430:0x4b8] = block(rng, 0x430, 0x400, head)
    r[0x4b8:0x540] = block(rng, 0x4b8, 0x240, bytes(12))
    struct.pack_into('<I', r, 0x540, emu.align)
    n = rng.choice([0, types, types, types])
    struct.pack_into('<IIQ', r, 0x5d8, n, 0, emu.new(struct.pack('<%dI' % n, *(rng.choice([0, 0, 0, 3, 9]) for _ in range(n))) or bytes(8)))
    emu.run(out, types, 0x80075d40, (emu.new(r), n))

main(case, emu.report)
