# Runs the engine's small objects of the environment update under unicorn (kinds): 0 scene_env_procedural_lights
# 0x80493480 (with math_vec4_scale and f_831f5b80), 1 f_831b0320, 2 f_80499dd0, 3 f_80493950 (exp2f computed here).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/env_objects/emu.py <cases.bin> [n] [seed]
import sys, math, struct
sys.path.insert(0, 'hr/port/tests')
from arena import *

emu = Emu(((0x80493480, 0x8049394c), (0x831b0320, 0x831b0378), (0x80499dd0, 0x80499fb8), (0x80493950, 0x80493d84)),
          code=((0x831f5b80, 0x831f5c14), (0x834a5280, 0x834a52a0)))
def exp2():
    try: r = f32(2.0 ** bf(emu.s(0)))
    except OverflowError: r = math.inf
    emu.set_s(0, fb(r))
emu.on(PLT_EXP2F, exp2)
MODE = 0x84e5e258
def flt(rng, s=2.0):
    k = rng.random()
    return 0.0 if k < 0.05 else float(rng.randint(-2, 2)) if k < 0.15 else f32(rng.uniform(-s, s))

def lights(rng, out):
    def light():
        if rng.random() < 0.2: return 0
        b = emu.rnd(0x1d8)
        b[0x60] = rng.choice([1, 1, 1, 0, 2])
        struct.pack_into('<4f', b, 0x128, *(f32(rng.uniform(0, 5)) for _ in range(4)))
        struct.pack_into('<f', b, 0x178, f32(rng.uniform(0, 20)))
        dirs = b''.join(struct.pack('<3f', *(flt(rng) * big for _ in range(3))) for big in (1, 1, rng.choice([1, 1e-15, 1e25])))
        if rng.random() < 0.05: dirs = bytes(36)
        struct.pack_into('<IIQ', b, 0x1c8, rng.choice([1, 2, 3, 3]), 0, emu.new(dirs))
        return emu.new(b)
    slots = [light() for _ in range(9)]
    while not slots[0]: slots[0] = light()
    scene = emu.alloc(0x1600)
    emu.uc.mem_write(scene, bytes(emu.rnd(0x1600)))
    emu.uc.mem_write(scene + 0x9a8, q(*slots))
    emu.put(scene + 0x1530, 'f', f32(rng.choice([0, 1, rng.random()])))
    emu.put(scene + 0x1548, 'fff', *(flt(rng) * rng.choice([1, 1, 1e-16, 1e25]) for _ in range(3)))
    emu.put(scene + 0x1554, 'B', rng.choice([0, 0, 1, 2]))
    g = emu.new(emu.rnd(0x2f0)); emu.put(g + 0x2e5, 'B', rng.choice([0, 0, 2, 4, 1, 6]))
    emu.put(MODE, 'Q', g)
    item = emu.new(emu.rnd(0x8d0))
    emu.put(DATA + 8, 'Q', g)
    emu.run(out, 0, 0x80493480, [scene, scene + 0x9a8, item + 0x20, rng.choice([0, 1, 2, 3, 4])])

def ef8(rng, out):
    recs = bytearray()
    for _ in range(2):
        r = emu.rnd(0x320); struct.pack_into('<IIQ', r, 0, rng.choice([0, 1, 2, 3]), 0, emu.new(emu.rnd(0x8b8 * 3))); recs += r
    o = emu.rnd(0x190); struct.pack_into('<IIQ', o, 0x180, rng.choice([1, 2]), 0, emu.new(recs))
    emu.run(out, 1, 0x831b0320, [emu.new(o), 0, emu.new(bytes(16)), emu.new(bytes([0] * 8 + [rng.randrange(5)] + [0] * 7))])

def c10(rng, out):
    o = emu.rnd(0xe0)
    o[0x23] = rng.randrange(5)
    struct.pack_into('<IIQ', o, 0x38, rng.choice([1, 2, 4]), 0, emu.new(emu.rnd(0x100)))
    o[0x58:0xe0] = emu.block(0x44)
    emu.run(out, 2, 0x80499dd0, [emu.new(o), rng.choice([0, 0, 0, 1])])

def ca8(rng, out):
    recs = bytearray()
    for _ in range(2):
        r = emu.rnd(0x388); r[:0x88] = emu.block(4); r[0x88:0x110] = emu.block(0x38)
        struct.pack_into('<f', r, 0x380, f32(rng.uniform(-20, 20))); recs += r
    o = emu.rnd(0x350)
    struct.pack_into('<IIQ', o, 0x1c0, rng.choice([1, 2]), 0, emu.new(recs))
    o[0x1e8] = rng.choice([1] * 6 + [0, 3])
    for off in (0x208, 0x228, 0x248, 0x268, 0x288, 0x2a8, 0x2c8, 0x2cc): struct.pack_into('<f', o, off, flt(rng))
    struct.pack_into('<f', o, 0x328, f32(rng.uniform(0.01, 1)))
    struct.pack_into('<I', o, 0x348, rng.randrange(1, 64))
    emu.run(out, 3, 0x80493950, [emu.new(o), rng.randrange(3)])

def case(rng, out):
    emu.begin(rng)
    rng.choice([lights, lights, ef8, c10, ca8])(rng, out)
main(case, emu.report, 2000)
