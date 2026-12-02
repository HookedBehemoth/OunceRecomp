# Runs the engine's sky_atmosphere_update 0x80499fc0 (with sky_dims_block_write 0x808462f0 and sky_atmosphere_block_write
# 0x8049a0c0) under unicorn. Cases without an inverse of the view matrix: the engine's camera height is a left-over
# register (the host sets them apart).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/sky_atmosphere/emu.py <cases.bin> [n] [seed]
import sys, math, struct
sys.path.insert(0, 'hr/port/tests')
from arena import *
emu = Emu(((0x80499fc0, 0x8049a0b4), (0x8049a0c0, 0x8049a728), (0x808462f0, 0x808465f8)))
emu.on(0x83c61d40, lambda: emu.set_s(0, fb(math.sqrt(bf(emu.s(0))) if bf(emu.s(0)) >= 0 else math.nan)))

def case(rng, out):
    emu.begin(rng)
    recs = bytearray()
    for _ in range(3):
        r = emu.rnd(0xb78); r[0] = rng.choice([1] * 9 + [0, 2])
        r[0x480:0x508] = emu.block(0xf0); struct.pack_into('<I', r, 0x508, rng.choice([0, 1])); recs += r
    s = emu.rnd(0xc00)
    for off in (0x1d8, 0x1dc, 0x1e0, 0x1e4, 0x1e8, 0x1ec, 0x1f0, 0x1f4, 0x1f8, 0x1fc, 0x200, 0x204):
        struct.pack_into('<I', s, off, rng.choice([8, 16, 32, 64, 256, rng.randrange(3, 4096)]))
    struct.pack_into('<IIQ', s, 0x520, rng.choice([1, 2, 3]), 0, emu.new(recs))
    for off in list(range(0x5f0, 0x718, 4)) + [0x718] + list(range(0x760, 0x870, 4)) + list(range(0xa48, 0xa58, 4)):
        struct.pack_into('<f', s, off, f32(rng.uniform(-1.5, 1.5)))
    k = rng.random()
    scale = 1.0 if k < 0.8 else 1e-15 if k < 0.9 else 1e25
    struct.pack_into('<3f', s, 0x6c0, *(f32(rng.uniform(-1, 1) * scale) for _ in range(3)))
    if rng.random() < 0.05: s[0x6c0:0x6cc] = bytes(12)
    rg = f32(rng.choice([6360.0, rng.uniform(100, 7000)])); rt = f32(rg + rng.choice([60.0, rng.uniform(1, 100)]))
    struct.pack_into('<f', s, 0xa70, rg); struct.pack_into('<f', s, 0xa90, rt)
    struct.pack_into('<f', s, 0xab0, f32(rng.choice([0.0, 500.0, rng.uniform(-1000, 100000)])))
    s[0xb18:0xba0] = emu.block(0x88)
    sky = emu.new(s)
    b = emu.alloc(0x400)   # (the dimensions block's current copy)
    emu.put(sky + 0xb30, 'Q', b)
    q4 = [rng.gauss(0, 1) for _ in range(4)]; n = math.sqrt(sum(v * v for v in q4)); w, x, y, z = (v / n for v in q4)
    rot = [[1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)], [2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)],
           [2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)]]
    reach = rng.choice([100, 1000, 80000])
    m = [v for r in rot for v in r + [rng.uniform(-reach, reach)]]
    if rng.random() < 0.02: m[8:11] = [0, 0, 0]
    # sometimes exactly at the ground or above the top
    cam = emu.new(struct.pack('<12f', *m))
    if rng.random() < 0.15: m = [1, 0, 0, 0, 0, 1, 0, rng.choice([0.0, 1e6, -1e6]), 0, 0, 1, 0]; emu.uc.mem_write(cam, struct.pack('<12f', *m))
    emu.put(DATA + 16, 'I', int(m[8] == m[9] == m[10] == 0))
    emu.run(out, 0, 0x80499fc0, [sky, rng.randrange(4), cam], [fb(rng.uniform(0.05, 1)), fb(rng.uniform(100, 10000))])
main(case, emu.report, 2000)
