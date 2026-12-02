# Writes the cases for host_libs.cpp (what is tested and what is stubbed: its head comment).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/ssao_view/emu.py <cases.bin> [n] [seed]
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import struct
from arena import Emu, main

FN = 0x80355990
e = Emu([(FN, 0x80355d1c)], [(0x80355650, 0x80355990)])

def case(rng, out):
    e.begin(rng)
    f = bytearray(struct.pack('<156f', *(rng.uniform(-8, 8) for _ in range(156))))
    struct.pack_into('<8f', f, 0x1c8, rng.choice([.1, 1.0, 0.0]), rng.choice([100.0, 1000.0, .1, 0.0]), .8, rng.choice([1.5, 16 / 9]), 1, rng.uniform(.2, .9), 1, 1)
    f[0x268], f[0x269] = rng.getrandbits(2), rng.choice([0, 1, 2])
    ssao = e.new(e.rnd(0x510))
    count = rng.choice([1, 1, 2, 3])
    views = e.new(e.rnd(0x368 * count))
    for i in range(count): e.uc.mem_write(views + 0x368 * i + 0x100, bytes(e.block(0x290)))
    e.put(ssao + 0x1c0, 'IIQ', count, 0, views)
    e.put(ssao + 0x1e8, 'B', rng.choice([1, 1, 1, 1, 1, 1, 0, 2]))
    for at in (0x228, 0x248, 0x268, 0x288, 0x2a8, 0x2c8, 0x3e8): e.put(ssao + at, 'f', rng.uniform(.1, 9))
    e.put(ssao + 0x2e8, 'I', rng.choice([0, 17, 0xffffffff, *range(1, 17)])); e.put(ssao + 0x388, 'I', rng.getrandbits(32)); e.put(ssao + 0x3a8, 'I', rng.choice([0, 3, rng.getrandbits(32)]))
    e.run(out, 0, FN, [ssao, e.new(f), rng.randrange(4)])

main(case, e.report)
