# Runs the engine's volume_fog_area_set_fill 0x80df8aa0 with its three getters under unicorn. The casts of the $parent walk are
# stubbed (the result is [object+8]).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/volume_fog_area/emu.py <cases.bin> [n] [seed]
import struct, sys
sys.path.insert(0, 'hr/port/tests')
from arena import *
emu = Emu(((0x80df8aa0, 0x80df963c), (0x80df9640, 0x80df969c), (0x80df96a0, 0x80df96fc), (0x80df8a40, 0x80df8a9c)), code=((0x80df9700, 0x80df97b0),))
imgq = lambda a: struct.unpack_from('<Q', emu.img, a - B)[0]
emu.uc.mem_write(imgq(0x84ca0440), b'\x01')
S_CAST = emu.stub(lambda: emu.u64(emu.x(0) + 8))

def case(rng, out):
    emu.begin(rng); vt = emu.vtable(v0=S_CAST)
    made = []
    for _ in range(rng.choice([1, 2, 3, 4])):
        b = emu.rnd(0xb0)
        struct.pack_into('<QQQQ', b, 0, vt, rng.choice([1] * 6 + [0]), 0, 0)
        if made and rng.random() < 0.9:
            gen = rng.getrandbits(32)
            obj = emu.new(q(vt, rng.choice(made + made + [0])))
            link = emu.new(struct.pack('<QII', rng.choice([obj] * 5 + [0]), 0, gen if rng.random() < 0.9 else gen ^ 1))
            struct.pack_into('<QQI', b, 0x10, rng.choice([1, 1, 1, 0]), rng.choice([link] * 5 + [0]), gen)
        struct.pack_into('<23f', b, 0x38, *(rng.choice([rng.uniform(0, 1), rng.uniform(-300, 300)]) for _ in range(23)))
        b[0x94] = rng.choice([0, 1, 1, 1, 2]); b[0x95] = rng.choice([0, 1, 2, 3])
        for o in range(0x96, 0xa6): b[o] = rng.choice([0, 1, 2, 3])
        made.append(emu.new(b))
    area = emu.rnd(0x60); struct.pack_into('<f', area, 0x4c, rng.uniform(-200, 200))
    emu.run(out, 0, 0x80df8aa0, [emu.new(area), emu.new(emu.rnd(0x74)), made[-1]])
main(case, emu.report, 4000)
