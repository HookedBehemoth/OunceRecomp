# Runs the engine's f_80492e10 (the shadow boxes' four pass keys and their jobs) under unicorn.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/shadow_boxes/emu.py <cases.bin> [n] [seed]
import sys, struct
sys.path.insert(0, 'hr/port/tests')
from arena import *
emu = Emu(((0x80492e10, 0x80493478),))
def case(rng, out):
    emu.begin(rng)
    # the pass config: two entries, floats at the scissor and the viewport
    ents = bytearray()
    for _ in range(2):
        e = emu.rnd(0x53d8)
        struct.pack_into('<4f', e, 0x4350, *(f32(v) for v in (rng.uniform(-5, 50), rng.uniform(-5, 50), rng.choice([rng.uniform(0, 2000), 5e9]), rng.uniform(0, 1200))))
        struct.pack_into('<4fi2f', e, 0x47c0, *(f32(rng.uniform(0, 2000)) for _ in range(4)), rng.randrange(4), 0.0, 1.0)
        ents += e
    conf = emu.rnd(0x48); struct.pack_into('<IIQ', conf, 8, rng.choice([1, 2]), 0, emu.new(ents)); conf = emu.new(conf)
    # the keys, the list
    keys = bytearray()
    for _ in range(4):
        k = emu.rnd(0xc0); struct.pack_into('<I', k, 0, rng.choice([1, 3, 4])); struct.pack_into('<I', k, 0xbc, rng.randrange(5)); keys += k
    lst = emu.rnd(0xf0); struct.pack_into('<IIQ', lst, 0x78, rng.choice([1, 2, 3, 4, 4]), 0, emu.new(keys)); lst = emu.new(lst)
    qu = emu.rnd(0x130); struct.pack_into('<I', qu, 0x10, rng.choice([1, 3, 7, 7])); struct.pack_into('<i', qu, 0x2c, rng.choice([0, 1, 7, 100, 1001])); qu = emu.new(qu)
    view = bytearray(0x5600); view[8] = rng.choice([0, 1, 2]); struct.pack_into('<Q', view, 0x600, qu); view = emu.new(view)
    p = bytearray(0x3d00)
    struct.pack_into('<Q', p, 0x1b70, conf); p[0x3b19] = rng.choice([2, 2, 3, 2, 0])
    struct.pack_into('<Q', p, 0x3c08, rng.choice([1, 1, 1, 0]))
    struct.pack_into('<IIQ', p, 0x3c10, rng.choice([2, 40, 40]), 0, emu.new(bytes(0x28 * 40)))
    struct.pack_into('<I', p, 0x3c20, rng.choice([0, 3])); struct.pack_into('<ii', p, 0x3c28, rng.choice([0, 2]), rng.choice([3, 40]))
    struct.pack_into('<Q', p, 0x3c30, emu.new(bytes(8 * 40)))
    struct.pack_into('<Ii', p, 0x3c38, rng.choice([1, 10, 64, 0]), rng.choice([0, 1, 3, 6]))
    emu.run(out, 0, 0x80492e10, [lst, emu.new(p), view])
main(case, emu.report, 1500)
