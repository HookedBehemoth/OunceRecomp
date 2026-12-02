# Runs the engine's exposure_light_readback 0x80357060 under unicorn, with its three getters and math_vec4_scale from the
# image. The casts of the $parent walk are stubbed (the result is [object+8]); the invalidated ranges and a block's read
# call, where it has one of its own, are logged.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/scene_shading_analyzer/emu.py <cases.bin> [n] [seed]
import struct, sys
sys.path.insert(0, 'hr/port/tests')
from arena import *
emu = Emu(((0x80357060, 0x80357e98), (0x831cd830, 0x831cd884), (0x831cdb60, 0x831cdbb4), (0x831cdcb0, 0x831cdd04)),
          code=((0x831cde80, 0x831cdf40), (0x834a5280, 0x834a52a0)))
imgq = lambda a: struct.unpack_from('<Q', emu.img, a - B)[0]
emu.uc.mem_write(imgq(0x84ca9a50), b'\x01')
G_PLAYER, NO_READ = 0x84e5e258, imgq(0x84cb4fb0)
T_INVALIDATE, T_READ = 1, 2
S_CAST = emu.stub(lambda: emu.u64(emu.x(0) + 8))
S_INVALIDATE = emu.stub(lambda: emu.log(T_INVALIDATE, emu.x(0), emu.x(1), emu.x(2)))
S_READ = emu.stub(lambda: emu.log(T_READ, emu.x(0), emu.x(1) & 0xffffffff))
emu.uc.mem_write(0x84d67398, q(S_INVALIDATE))

def param(made):
    rng, b = emu.rng, emu.rnd(0xc0)
    struct.pack_into('<QQQQ', b, 0, emu.vt, rng.choice([1] * 6 + [0]), 0, 0)
    if made and rng.random() < 0.9:
        gen = rng.getrandbits(32)
        obj = emu.new(q(emu.vt, rng.choice(made + made + [0])))
        link = emu.new(struct.pack('<QII', rng.choice([obj] * 5 + [0]), 0, gen if rng.random() < 0.9 else gen ^ 1))
        struct.pack_into('<QQI', b, 0x10, rng.choice([1, 1, 1, 0]), rng.choice([link] * 5 + [0]), gen)
    for o in (0x5c, 0x7c, 0x98): struct.pack_into('<i', b, o, rng.choice([0, 1, 4, 8, 16, 16, 300, -1]))
    for o in (0xb4, 0xb9, 0xbe): b[o] = rng.choice([0, 1, 2, 3])
    return emu.new(b)
def block(size, storage=True):
    rng, b = emu.rng, emu.block(size)
    v40 = rng.choice([NO_READ, NO_READ, S_READ])
    struct.pack_into('<Q', b, 0, emu.vtable(v28=emu.s_align, v40=v40))
    data = struct.pack('<%df' % (size // 4 + 8), *(rng.choice([rng.uniform(0, 600), float('nan') if rng.random() < 0.05 else 256.0]) for _ in range(size // 4 + 8)))
    struct.pack_into('<Q', b, 0x18, emu.new(data))
    return bytes(b) + (bytes(8) if storage else b'')
def average():
    rng = emu.rng
    capacity = rng.choice([1, 4, 16, 16])
    values = emu.new(struct.pack('<16f', *(rng.uniform(0, 3) for _ in range(16))))
    return struct.pack('<IIQffBB6x', capacity, 0, values, rng.uniform(0, 20), rng.uniform(0, 2), rng.choice([0, 1, 3, 15, 15, 20, 255]), rng.choice([0, 1, 4, 8, 15, 16, 255]))
def case(rng, out):
    emu.begin(rng); emu.vt = emu.vtable(v0=S_CAST)
    made = []
    for _ in range(rng.choice([1, 2, 3])): made.append(param(made))
    resource = emu.rnd(0x158); struct.pack_into('<Q', resource, 0x150, made[-1])
    sky = emu.rnd(0xb00)
    r = rng.choice([1.0, 1.0, 1.0, 1e-15, 3e19, 0.0])
    struct.pack_into('<3f', sky, 0x6c0, *(rng.uniform(-r, r) for _ in range(3)))
    for o in (0x960, 0x980, 0x9a0, 0xaf0): struct.pack_into('<f', sky, o, rng.uniform(-1, 2))
    struct.pack_into('<4f', sky, 0x9c0, *(rng.uniform(-1, 3) for _ in range(4)))
    scene = emu.rnd(0xdb8); struct.pack_into('<Q', scene, 0xc98, emu.new(sky)); struct.pack_into('<ff', scene, 0xdac, rng.choice([0, 1.5, 0.3, 2]), rng.uniform(0, 4))
    player = emu.rnd(0x1f0); struct.pack_into('<Q', player, 0x1e8, emu.new(scene)); player = emu.new(player); emu.put(G_PLAYER, 'Q', player)
    emu.uc.mem_write(DATA + 8, q(player))
    a = emu.rnd(0x3c0)
    a[0x30:0xc0] = block(0x1010); a[0xc0:0x150] = block(0x90); a[0x150:0x1d8] = block(0x40, False); a[0x1d8:0x268] = block(0x1010); a[0x268:0x2f8] = block(0x1010)
    low = rng.uniform(0, 1.5); struct.pack_into('<fff', a, 0x308, low, rng.choice([low, low - 1, low + 1, low + 0.2]), rng.uniform(0, 2))
    for o in (0x318, 0x338, 0x358): a[o:o + 0x20] = average()
    struct.pack_into('<4f', a, 0x37c, *(rng.uniform(0, 2) for _ in range(4)))
    struct.pack_into('<QI', a, 0x390, emu.new(resource), rng.choice([0, 0, 0, 0, 1, 2]))
    a[0x3a0:0x3a4] = bytes((rng.choice([0, 0, 0xc7, 8, 0x10, 0x20, 0x38, 0xff]), 0, 0, 0))
    struct.pack_into('<I', a, 0x3a4, rng.choice([0, 0, 0, 1, 2, 3, 4]))
    struct.pack_into('<4f', a, 0x3a8, *(rng.uniform(0, 2) for _ in range(4)))
    a[0x3b8:0x3bc] = bytes((0, rng.choice([0] * 12 + [1, 2]), 0, 0))
    emu.run(out, 0, 0x80357060, [emu.new(a), rng.choice([1] * 12 + [0, 2, 3])])
main(case, emu.report, 2000)
