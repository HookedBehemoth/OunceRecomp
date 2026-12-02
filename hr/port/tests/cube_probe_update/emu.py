# Writes the cases for host_libs.cpp (what is tested and what is stubbed: its head comment).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/cube_probe_update/emu.py <cases.bin> [n] [seed]
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import struct
from arena import Emu, main

FN = 0x80354390
e = Emu([(FN, 0x803546ec)], [(0x8034d790, 0x8034d974)])
T_LOCK, T_UNLOCK, T_RELEASE = 1, 2, 3
e.on(0x83c62460, lambda: e.log(T_LOCK, e.x(0))); e.on(0x83c62470, lambda: e.log(T_UNLOCK, e.x(0)))
e.on(0x808a9970, lambda: e.log(T_RELEASE, e.x(0), e.x(1) & 1))
NODE, REQUEST = 0x40, 0x50   # (of a unit: inside bytes nobody reads)

def number(rng): return rng.choice([rng.uniform(-900, 900), rng.uniform(-1, 1), 0.0])

def case(rng, out):
    e.begin(rng)
    copy, manager, pool = e.new(e.rnd(0x50)), e.new(e.rnd(0x1300)), e.new(e.rnd(0x680))
    count = rng.choice([0, 1, 2, 2, 2, 3, 4, 5, 7])
    units = [e.new(e.rnd(0x2d80)) for _ in range(count)]
    ring = [pool + 0x228] + [a + NODE for a in units]
    for i, a in enumerate(ring): e.put(a, 'QQ', ring[i - 1], ring[(i + 1) % len(ring)])
    e.put(pool + 0x238, 'Ii', count, NODE)
    for a in units:
        for at in (0x180, 0x188, 0x190, 0x198, 0x2d70): e.put(a + at, 'Q', rng.choice([0, 0, a] if at > 0x188 else [0, a, a]))
        e.put(a + 0x278, '3f', *(number(rng) for _ in range(3))); e.put(a + 0x2d78, 'I', rng.getrandbits(32))
    linked = [a + REQUEST for a in units if rng.random() < .4]
    ring = [pool + 0x240] + linked
    for i, a in enumerate(ring): e.put(a, 'QQ', ring[i - 1], ring[(i + 1) % len(ring)])
    e.put(pool + 0x250, 'ii', len(linked), REQUEST)
    entries = rng.randrange(4)
    table = e.new(e.rnd(0x1c0 * max(entries, 1)))
    for i in range(entries): e.put(table + 0x1c0 * i + 0x160, 'Q', rng.choice([0, table]))
    e.put(manager + 0xee8, 'iiQ', entries, 0, table)
    flags = rng.getrandbits(32) & ~0x87 | rng.choice([1, 1, 1, 1, 1, 0]) | rng.choice([2, 2, 2, 0]) | rng.choice([0, 0, 4]) | rng.choice([0, 0, 0, 0x80])
    e.put(copy, 'QQ', manager, pool)
    e.put(copy + 0x18, '2f', rng.choice([0.0, 1.0, 1.5, 2.0, rng.random(), rng.random(), float('nan')]), rng.choice([0.0, 1.0, rng.random()]))
    e.put(copy + 0x20, '6f', *(number(rng) for _ in range(6)))
    e.put(copy + 0x3b, 'Bbb', rng.randrange(4 if count >= 4 else 2), rng.choice([0, 0, 1, 2, 5, -1, -3, -128, 127]), rng.choice([0, 0, 1, 2, -1]))
    e.put(copy + 0x40, 'I', flags)
    e.run(out, 0, FN, [copy, e.new(struct.pack('<3f', *(number(rng) for _ in range(3))))])

main(case, e.report)
