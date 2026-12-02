# Runs a view's frame start, view_frame_blocks_write 0x803637c0, under unicorn. Stubs that log: the mutex,
# ubo_model_scene_view_write 0x80364ee0.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/view_frame/emu.py <cases.bin> [n] [seed]
import sys, struct
sys.path.insert(0, 'hr/port/tests')
from arena import *

emu = Emu(((0x803637c0, 0x80364074),))
G = lambda a: struct.unpack_from('<Q', emu.img, a - B)[0]
emu.on(0x83c62460, lambda: emu.log(1, emu.x(0))); emu.on(0x83c62470, lambda: emu.log(2, emu.x(0)))
emu.on(0x80364ee0, lambda: emu.log(3, emu.x(0), emu.x(1) & 0xffffffff))

def case(rng, out):
    emu.begin(rng)
    v = emu.alloc(0x5548); emu.uc.mem_write(v, bytes(emu.rnd(0x5548)))
    P = lambda o, f, *w: emu.put(v + o, f, *w)
    n, cap = rng.choice([0, 1, 2, 3, 4, 5, 7, 8, 16, 31, 40]), rng.choice([0, 1, 2, 5, 40, 64])
    wide = rng.random() < .5
    for k in range(2):
        m = n if k == 0 else rng.choice([0, 3, 9])
        e = emu.alloc(0x10 * 64); P(0x54e8 + 0x18 * k, 'IIQi', 64, 0, e, rng.choice([m, m, m, 0]))
        for i in range(64): emu.put(e + 16 * i, 'QQ', rng.getrandbits(64), rng.getrandbits(64) if wide else rng.randrange(6))
    P(0x54e1, 'B', rng.randrange(2)); P(0x5518, 'iiQ', rng.randrange(9), cap, emu.new(emu.rnd(8 * 64)))
    P(0x54dc, 'H', rng.getrandbits(16) | (0x600 if rng.random() < .7 else 0))
    c = emu.rnd(0x900); c[0x91] = rng.choice([0, 1, 1, 1, 7]); struct.pack_into('<Q', c, 0x228, rng.choice([0, 1]))
    cfg = emu.rnd(0x1e0); cfg[0x1d8] = rng.choice([0, 1, 1, 2]); struct.pack_into('<Q', c, 0x20, emu.new(cfg))
    struct.pack_into('<H', c, 0x88, rng.choice([0x8000, 0x8004, 4, 0, rng.getrandbits(16)]))
    P(0x5f0, 'Q', emu.new(c) if rng.random() < .93 else 0)
    cams = rng.choice([0, 1, 3, 6]); P(0x10, 'I', cams); P(0x18, 'Q', emu.new(emu.rnd(0x480 * 6)))
    frame = emu.new(emu.rnd(0x10)); emu.put(G(0x84ca6db8), 'Q', frame); emu.put(DATA + 8, 'I', emu.u32(frame + 0xc))
    emu.run(out, 0, 0x803637c0, (v, rng.getrandbits(1), rng.getrandbits(32), rng.getrandbits(32)))

n = int(sys.argv[2]) if len(sys.argv) > 2 else 600
rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
with open(sys.argv[1], 'wb') as out:
    out.write(struct.pack('<I', n))
    for i in range(n): case(rng, out)
emu.report()
