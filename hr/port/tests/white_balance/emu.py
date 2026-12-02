# Writes the cases for host_libs.cpp (what is tested and what is stubbed: its head comment).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/white_balance/emu.py <cases.bin> [n] [seed]
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import struct
from arena import Emu, main

FN, END = 0x80355d20, 0x8035652c
e = Emu([(FN, END)])

def case(rng, out):
    e.begin(rng)
    obj = e.new(e.rnd(0xc8))
    block = e.block(0x60)
    offsets = rng.sample([0, 0x10, 0x20, 0x30, 0x40, 0x50], 4)
    members = b''.join(struct.pack('<III', rng.getrandbits(8), o, rng.getrandbits(32)) for o in offsets)
    struct.pack_into('<Q', block, 0x10, e.new(struct.pack('<QHH', e.new(members), 4, 4)))
    e.uc.mem_write(obj + 0x10, bytes(block))
    kind = rng.randrange(8)
    temperature = rng.uniform(1000, 15000) if kind < 5 else rng.choice([4000.0, 3999.75, 4000.25, 6996.0, 6997.0, 7000.0, 6500.0])
    tint = rng.choice([0.0, rng.uniform(-1, 1), rng.uniform(-0.1, 0.1)])
    if kind == 6 and rng.random() < .5: tint = rng.uniform(-60, 60)   # (whites whose y is below the smallest)
    if kind == 7: temperature, tint = rng.choice([(float('inf'), 0.0), (float('nan'), 0.0), (6500.0, float('nan')), (0.0, 0.0), (-0.0, 1.0)])
    e.put(obj + 0xc0, 'ff', temperature, tint)
    e.run(out, 0, FN, [obj])

main(case, e.report)
