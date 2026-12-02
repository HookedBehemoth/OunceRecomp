# Runs the engine's f_80b02db0 under unicorn. The casts of the $parent walk are stubbed (the result is [object+8]).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/volume_light/emu.py <cases.bin> [n] [seed]
import struct, sys
sys.path.insert(0, 'hr/port/tests')
from arena import *
emu = Emu(((0x80b02db0, 0x80b03794),))
imgq = lambda a: struct.unpack_from('<Q', emu.img, a - B)[0]
emu.uc.mem_write(imgq(0x84cab958), b'\x01')
S_CAST = emu.stub(lambda: emu.u64(emu.x(0) + 8))

def case(rng, out):
    emu.begin(rng); vt = emu.vtable(v0=S_CAST)
    made = []
    for _ in range(rng.choice([1, 2, 3, 4])):
        b = emu.rnd(0x80)
        struct.pack_into('<QQQQ', b, 0, vt, rng.choice([1] * 6 + [0]), 0, 0)
        if made and rng.random() < 0.9:
            gen = rng.getrandbits(32)
            obj = emu.new(q(vt, rng.choice(made + made + [0])))
            link = emu.new(struct.pack('<QII', rng.choice([obj] * 5 + [0]), 0, gen if rng.random() < 0.9 else gen ^ 1))
            struct.pack_into('<QQI', b, 0x10, rng.choice([1, 1, 1, 0]), rng.choice([link] * 5 + [0]), gen)
        struct.pack_into('<3f', b, 0x38, rng.choice([0.0, 1.0, -0.1, 1.1, float('nan'), rng.random(), rng.random()]),
                         rng.choice([rng.uniform(0, 90), rng.uniform(-500, 900), 45.0]), rng.choice([rng.uniform(0, 180), rng.uniform(-500, 900), 45.0]))
        struct.pack_into('<8f', b, 0x44, *(rng.uniform(-100, 100) for _ in range(8)))
        for o in (0x65, *range(0x67, 0x73)): b[o] = rng.choice([0, 1, 2, 3])
        made.append(emu.new(b))
    emu.run(out, 0, 0x80b02db0, [emu.new(emu.rnd(0x48)), made[-1]])
main(case, emu.report, 4000)
