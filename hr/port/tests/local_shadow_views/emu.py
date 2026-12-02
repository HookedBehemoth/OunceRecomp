# Writes the cases for host_libs.cpp (what is tested and what is stubbed: its head comment).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/local_shadow_views/emu.py <cases.bin> [n] [seed]
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
from arena import Emu, main, q

LIGHTS, CASTERS = 0x803546f0, 0x80352060
e = Emu([(LIGHTS, 0x80354ab4), (CASTERS, 0x803521cc)])
T_FRUSTUM, T_INVERSE, T_VIEW, T_POOL, T_SETUP, T_BOX, T_CAMERA = range(1, 8)
def bl(at):   # the function a bl at `at` calls
    w = e.u32(at); d = w & 0x3ffffff
    return at + 4 * (d - (1 << 26) if d >> 25 else d)
e.on(bl(0x803547d4), lambda: e.log(T_FRUSTUM, e.x(0), e.x(1), e.x(2)))
e.on(bl(0x80354a7c), lambda: e.log(T_INVERSE, e.x(0), e.x(1)))
e.on(bl(0x803520b0), lambda: e.log(T_VIEW, e.x(0), e.x(1) & 0xffffffff, e.x(2), e.x(3), e.x(4), e.u64(e.x(5))))
e.on(bl(0x803520d0), lambda: e.log(T_POOL, e.x(0), e.x(1) & 0xffffffff, e.x(2), e.x(3), e.x(4), e.x(5) & 1, e.x(6) & 1))
e.on(bl(0x80352114), lambda: e.log(T_SETUP, e.x(0), *(e.x(i) & 0xffffffff for i in range(1, 5)), *(e.u32(e.x(5) + 4 * i) for i in range(12)), e.u64(e.x(6))))
e.on(bl(0x8035211c), lambda: e.log(T_BOX, e.x(0), e.x(1)))
e.on(bl(0x803521b4), lambda: e.log(T_CAMERA, e.x(0)))

def numbers(rng, a, count):
    e.put(a, '%df' % count, *(rng.choice([0.0, -0.0, 1.0, rng.uniform(-9, 9)]) for _ in range(count)))

def view(rng, cameras):
    v, c = e.new(e.rnd(0x3600)), e.new(e.rnd(0x480 * cameras))
    for i in range(cameras):
        o = c + 0x480 * i
        numbers(rng, o, 24); numbers(rng, o + 0x60 + 0xa8, 24); numbers(rng, o + 0x60 + 0x1f0, 30)
        e.put(o + 0x468, 'H', rng.getrandbits(16))
    e.put(v + 0x10, 'IIQ', cameras, 0, c)
    return v, c

def lights(rng, out):
    m = e.new(e.rnd(0xc88)); table = rng.randrange(2)
    per = [0xfa, 0x10][table]; lists = rng.choice([1, 2, 3])
    views = [view(rng, rng.choice([1, 3, 16])) for _ in range(lists)]
    e.put(m + 0xb10, 'IIQ', lists, 0, e.new(b''.join(q(v, 0) for v, _ in views)))
    e.put(m + 0xc60, 'i', table)
    slots, used = [], set()
    for _ in range(rng.choice([0, 1, 2, 5])):
        light = e.new(e.rnd(0x870)); e.put(light + 0x5f8, 'I', rng.getrandbits(32) | rng.choice([0, 2, 2]))
        numbers(rng, light + 0x110, 12)
        index = rng.randrange(lists) * per + rng.randrange(8)
        if rng.random() < .15: index = index % per + per * rng.choice([lists, lists + 3])   # (a list past the count: the first)
        s = e.new(e.rnd(0x20)); e.put(s + 8, 'iiQ', index, 0, light); slots.append(s)
        v, c = views[index // per if index // per < lists else 0]
        n = e.u32(v + 0x10); slot = index % per if index % per < n else 0
        if rng.random() < .7:   # the view is the frustum's: its inverse is taken
            e.uc.mem_write(c + 0x480 * slot + 0x60 + 0xa8, bytes(e.uc.mem_read(light + 0x110, 48)))
            if rng.random() < .5: e.put(c + 0x480 * slot + 0x60 + 0xa8 + 4 * rng.randrange(12), 'f', 77.0)
    e.put(m + 0xc40, 'iiQ', len(slots), len(slots), e.new(q(*slots, 0)))
    e.put(m + 0xbfc, 'BB', rng.choice([0, 0, 0, 0, 2, 1]), rng.choice([0, 0, 0, 0, 2, 1]))
    e.run(out, 0, LIGHTS, [m, 0, 0, rng.choice([0, 0, 1, 2]), rng.choice([1, 1, 2, 3])])

def casters(rng, out):
    m = e.new(e.rnd(0xc88)); v, c = view(rng, rng.choice([1, 2]))
    e.put(m + 0xb20, 'Q', v); e.put(m + 0xbfc, 'BB', rng.choice([0, 0, 2, 1, 3]), rng.choice([0, 0, 2, 1]))
    sun = e.new(e.rnd(0x1a8)); a, b = e.alloc(0x1f0), e.alloc(0x9f0)
    e.put(b + 0x9e0, 'Q', sun); e.put(a + 0x1e8, 'Q', b)
    e.put(e.u64(0x84c9e740), 'Q', a)
    e.run(out, 1, CASTERS, [m, e.new(e.rnd(0x10)), rng.choice([0, 0, 1, 2]), sun + 0x198])

def case(rng, out):
    e.begin(rng)
    (lights if rng.random() < .6 else casters)(rng, out)

main(case, e.report)
