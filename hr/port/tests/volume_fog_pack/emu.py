# Runs the engine's volume_fog_record_pack 0x803b1910 (kind 0) and volume_fog_set_pack 0x803b1a20 (kind 1) under unicorn.
# powf is computed here.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/volume_fog_pack/emu.py <cases.bin> [n] [seed]
import math, struct, sys
sys.path.insert(0, 'hr/port/tests')
from arena import *
emu = Emu(((0x803b1910, 0x803b1a1c), (0x803b1a20, 0x803b1c10)))
def powf():
    try: v = f32(math.pow(bf(emu.s(0)), bf(emu.s(1))))
    except (ValueError, OverflowError): v = float('nan')
    emu.set_s(0, fb(v))
emu.on(0x83c61d10, powf)

def fog_set(rng):
    b = emu.rnd(0x74)
    for o in range(7): b[o] = rng.choice([0, 1, 1, 2, 3, 0x12, 0xff])
    struct.pack_into('<27f', b, 8, *(rng.choice([0.0, 1.0, rng.random(), rng.uniform(-3, 3)]) for _ in range(27)))
    if rng.random() < 0.03: struct.pack_into('<f', b, rng.choice([0x30, 0x3c, 0x40, 0x44]), float('nan'))
    return bytes(b)
def case(rng, out):
    emu.begin(rng)
    if rng.random() < 0.3:
        emu.run(out, 1, 0x803b1a20, [emu.new(fog_set(rng)), emu.new(emu.rnd(0x70))]); return
    b = emu.rnd(0xb8)
    struct.pack_into('<24f', b, 0, *(rng.uniform(-50, 50) for _ in range(24)))
    struct.pack_into('<f', b, 0x60, rng.choice([0.0, 1.0, -8.0, rng.uniform(0, 2000)]))
    for o in (0x70, 0x71, 0x72): b[o] = rng.choice([0, 0, 1, 2, 3])
    struct.pack_into('<17f', b, 0x74, *(rng.uniform(-9, 9) for _ in range(17)))
    emu.run(out, 0, 0x803b1910, [emu.new(bytes(b) + fog_set(rng) + fog_set(rng)), emu.new(emu.rnd(0x1a0))])
main(case, emu.report, 4000)
