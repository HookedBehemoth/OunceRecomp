# Writes the cases for host_libs.cpp (what is tested and what is stubbed: its head comment).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/dof_settings/emu.py <cases.bin> [n] [seed]
import ctypes, math, os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import struct
from arena import Emu, main, q, fb, bf

UPDATE, VIEW, LENS = 0x80351da0, 0x8034c1b0, 0x8034c620
e = Emu([(UPDATE, 0x80352060), (VIEW, 0x8034c618), (LENS, 0x8034c854)],
        [(0x83551330, 0x83551340), (0x83551340, 0x83551350), (0x83551350, 0x83551360), (0x83551360, 0x83551380),
         (0x80d03260, 0x80d03270), (0x83b48db0, 0x83b48db4)])
T_PROGRAMS, T_INDIRECT = 1, 2
# (the host's math library, which libs uses too)
m = ctypes.CDLL('libm.so.6')
def libm(name, count):
    f = getattr(m, name); f.restype = ctypes.c_float; f.argtypes = [ctypes.c_float] * count
    return lambda: e.set_s(0, fb(f(*(bf(e.s(i)) for i in range(count)))))
e.on(0x83c61dd0, libm('tanf', 1)); e.on(0x83c61d10, libm('powf', 2)); e.on(0x83c61db0, libm('logf', 1))
e.on(0x8034c860, lambda: e.log(T_PROGRAMS, e.x(0))); e.on(0x80d02f30, lambda: e.log(T_INDIRECT, e.x(0)))

NAN, INF = float('nan'), float('inf')
def byte(rng): return rng.choice([0, 0, 1, 1, 2, 3, 0xff])
def slot(rng): return rng.choice([0, 1, 2, 3, 4, 5, 200])
def level(rng): return rng.choice([0.0, -0.0, -1.0, 15.0, 16.0, rng.uniform(0, 15), rng.uniform(0, 1), NAN])

def views(rng, count):
    a = e.new(e.rnd(0x2e0 * max(count, 1)))
    for v in range(count):
        o = a + 0x2e0 * v
        for mask, limit in ((0xb4, 32), (0x1d4, 32), (0x290, 32)):
            e.put(o + mask, 'I', rng.choice([0, 1 << rng.randrange(5), rng.randrange(limit), rng.getrandbits(32), 1 << rng.randrange(32)]))
        e.put(o + 0xb8, 'B', slot(rng)); e.put(o + 0x1d8, 'B', slot(rng)); e.put(o + 0x294, 'B', slot(rng))
        for s in range(5):
            f = o + 0x24 * s
            e.put(f, '5f', rng.choice([rng.uniform(1, 22), 2.8, 0.0]), rng.choice([rng.uniform(.1, 50), rng.uniform(.1, 2), 0.0, NAN]),
                  level(rng), rng.uniform(0, 30), level(rng))
            e.put(f + 0x14, '8B', *(byte(rng) for _ in range(8))); e.put(f + 0x15, 'B', rng.choice([0, 1, 3, 0xff])); e.put(f + 0x20, 'i', rng.choice([0, 0, 0, 1, 2]))
            g = o + 0xbc + 0x38 * s
            e.put(g, '4f', *(rng.choice([0.0, 0.5, 1.0, NAN, rng.random()]) for _ in range(4)))
            if rng.random() < .5: e.put(g, '4f', 0.5, 0.5, 0.5, 0.5)
            e.put(g + 0x28, 'f', rng.choice([0.0, 0.5, NAN])); e.put(g + 0x30, 'i', rng.choice([0, 1])); e.put(g + 0x34, '3B', byte(rng), byte(rng), byte(rng))
            h = o + 0x1dc + 0x24 * s
            e.put(h, '9f', rng.choice([0.0, -0.0, 5e-5, 1.0, -1.0, NAN, rng.random()]), level(rng), *(rng.uniform(-2, 2) for _ in range(5)), rng.uniform(0, 50), rng.uniform(0, 99))
        e.put(o + 0x2d0, 'f', rng.choice([0.0, rng.uniform(0, 30), NAN])); e.put(o + 0x2d8, 'Q', rng.choice([0, o]))
        e.put(o + 0x298, '4f', *(rng.choice([0.0, 0.5, 1.0]) for _ in range(4)))
        e.put(o + 0x2c0, 'fii3B', rng.choice([0.0, 0.5]), rng.randrange(3), rng.choice([0, 1]), byte(rng), byte(rng), byte(rng))
    return a

def context(rng):
    c = e.new(e.rnd(0x588))
    for at in (0x18, 0x38, 0x58, 0x78, 0x98, 0x118, 0x138, 0x178, 0x580): e.put(c + at, 'B', byte(rng))
    for at in (0x238, 0x258): e.put(c + at, 'f', rng.choice([0.0, 15.0, NAN, rng.uniform(0, 15)]))
    e.put(c + 0x1b8, 'f', rng.uniform(0, 99)); e.put(c + 0x1d8, 'f', rng.uniform(0, 99))
    e.put(c + 0x3a0, '4f', *(rng.choice([0.0, 0.5, 1.0, NAN]) for _ in range(4)))
    e.put(c + 0x360, 'f', rng.choice([0.0, 0.5, NAN])); e.put(c + 0x380, 'i', rng.choice([0, 1])); e.put(c + 0x584, 'I', rng.choice([0, 1, 2]))
    if rng.random() < .5: e.put(c + 0x3a0, '4f', 0.5, 0.5, 0.5, 0.5)
    return c

def settings(rng, count):
    a = e.new(e.rnd(0x28))
    e.put(a + 8, 'iiQ', count, 0, views(rng, count))
    e.put(a + 0x20, 'i3B', rng.choice([0, 0, 0, 0, 1, 2]), byte(rng), byte(rng), byte(rng))
    return a

def case(rng, out):
    e.begin(rng)
    kind = rng.randrange(4)
    if kind == 0:
        a = settings(rng, rng.randrange(4))
        stage = e.new(bytes(0x1300)); e.put(a + 0x18, 'Q', stage)
        e.put(stage + 0x1288, 'Q', e.new(e.rnd(0x578))); e.put(stage + 0x12c8, 'I', rng.choice([0, 2, 3, 3]))
        gsys = e.alloc(0xf2f0); e.put(gsys + 0x30c, 'I', rng.choice([0, 1, 1, 0, 7, 0xffffffff])); e.put(gsys + 0xf2d0, '24B', *e.rnd(24))
        e.put(e.u64(0x84c9e870), 'Q', gsys)
        e.run(out, 0, UPDATE, [a, gsys])
    elif kind == 1:
        lens = [rng.choice([rng.uniform(.05, 80), rng.uniform(.01, .5), 0.0, NAN]), rng.choice([rng.uniform(.1, 2.5), rng.uniform(.1, 2.5), 0.0, -1.0, 1e-8, 5e-5, 1e-4, NAN]),
                rng.choice([rng.uniform(.7, 22), 0.0]), rng.choice([1.0, 1.0, 1.0, 0.01, 1e-10])]   # (the last: divisors just above 0)
        if rng.random() < .3 and .1 <= lens[1]:   # a distance just under the hyperfocal one: the far limits
            focal = 17.5 / math.tan(lens[1] / 2); lens[2] = max(lens[2], 1.0)
            lens[0] = (focal + focal * focal / (lens[2] * 0.026)) / (1000 * lens[3]) * rng.choice([.5, .9, .97, .99, .999])
        e.run(out, 1, LENS, [context(rng), e.new(struct.pack('<4f', *lens))])
    else:
        count = rng.randrange(1, 4)
        a = settings(rng, count)
        stage = e.new(bytes(0x1300)); e.put(a + 0x18, 'Q', stage)
        contexts = [rng.choice([0, context(rng), context(rng), context(rng)]) for _ in range(rng.choice([1, 2, 2]))]
        e.put(stage + 0x18, 'I', rng.choice([0, 1, 0xffffffff])); e.put(stage + 0x5c8, 'I', len(contexts)); e.put(stage + 0x5d0, 'Q', e.new(q(*contexts)))
        e.run(out, 2, VIEW, [a, rng.randrange(4)], [fb(rng.choice([0.8, rng.uniform(.2, 2), 0.0]))])

main(case, e.report)
