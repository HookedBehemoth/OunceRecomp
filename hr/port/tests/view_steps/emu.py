# Writes the cases for host_libs.cpp (what is tested and what is stubbed: its head comment).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/view_steps/emu.py <cases.bin> [n] [seed]
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import struct
from arena import Emu, main

SUN, GRID, CULL = 0x8034f8c0, 0x80351bb0, 0x80350610
e = Emu([(SUN, 0x8034fc70), (GRID, 0x80351d94), (CULL, 0x8035083c)])
INF, NAN = float('inf'), float('nan')

def frustum(rng):
    f = bytearray(struct.pack('<156f', *(rng.uniform(-8, 8) for _ in range(156))))
    struct.pack_into('<8f', f, 0x1c8, .1, rng.choice([100.0, 1000.0, 25000.0]), .8, rng.choice([1.5, 16 / 9, rng.uniform(.2, 4)]), 1, rng.uniform(.2, .9), 1, 1)
    if rng.random() < .1: struct.pack_into('<4f', f, 0x178, 0, 0, 0, 0)
    return e.new(f)

def direction(rng):
    k = rng.random()
    if k < .08: return [0.0, 0.0, 0.0]
    if k < .16: return [rng.uniform(-1, 1) * 1e30 for _ in range(3)]
    if k < .24: return [rng.choice([-1, 1]) * 10 ** rng.uniform(-13.8, -12.4), 0.0, 0.0]
    if k < .28: return [NAN, 1.0, 0.0]
    return [rng.uniform(-1, 1) for _ in range(3)]

def case(rng, out):
    e.begin(rng)
    kind = rng.randrange(3)
    count = rng.choice([1, 2, 3])
    if kind == 0:
        views = e.new(e.rnd(0x118 * count))
        for i in range(count): e.uc.mem_write(views + 0x118 * i + 0x90, bytes(e.block(0x10)))
        sun = e.new(e.rnd(0x38)); e.put(sun + 8, 'IIQ', count, 0, views)
        d = direction(rng)
        e.put(sun + 0x34, 'f', rng.choice([0.0, 0.0, rng.uniform(-1, 1), INF]) if max(map(abs, d)) > 1e-3 else 0.0)
        e.run(out, 0, SUN, [sun, rng.randrange(4), frustum(rng), e.new(struct.pack('<3f', *d))])
    elif kind == 1:
        views = e.new(e.rnd(0xa0 * count))
        for i in range(count):
            b = bytearray(e.block(0x90)); struct.pack_into('<Q', b, 0x18, e.new(e.rnd(0x100)))   # (the current copy)
            e.uc.mem_write(views + 0xa0 * i + 0x10, bytes(b))
        grid = e.new(e.rnd(0x128)); e.put(grid + 0x30, 'IIQ', count, 0, views); e.put(grid + 0x124, 'I', rng.choice([0, 1, 160, rng.randrange(4096)]))
        e.run(out, 1, GRID, [grid, rng.randrange(4), frustum(rng)])
    else:
        cull = e.new(e.rnd(0x328)); e.uc.mem_write(cull + 0x2a0, bytes(e.block(0x80)))
        mode = rng.choice([0, 1, 2, 3]); e.put(e.u64(0x84ca5858), 'I', mode)
        camera = e.new(e.rnd(0x20)); view = e.new(bytes(0x60) + bytes(e.uc.mem_read(frustum(rng), 0x270))); e.put(camera + 0x18, 'Q', view)
        e.run(out, 2, CULL, [cull, camera, mode, view + 0x60])

main(case, e.report)
