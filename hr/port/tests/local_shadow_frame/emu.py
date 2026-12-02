# Writes the cases for host_libs.cpp (what is tested and what is stubbed: its head comment).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/local_shadow_frame/emu.py <cases.bin> [n] [seed]
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import struct
from arena import Emu, main, q

FLIP, READ = 0x80364ac0, 0x80354060
e = Emu([(FLIP, 0x80364e18), (READ, 0x8035438c)],
        [(0x80364e20, 0x80364e7c), (0x80364e80, 0x80364edc), (0x804a0740, 0x804a079c), (0x80021a20, 0x80021a60),
         (0x831e6140, 0x831e6198), (0x831b8f40, 0x831b8fe0), (0x80a783a0, 0x80a783d0), (0x831b88e0, 0x831b8980),
         (0x80839630, 0x80839660)])
T_REMAKE, T_VIEW, T_LOCK, T_UNLOCK, T_READ, T_INVALIDATE = 1, 2, 3, 4, 5, 101
LOCK, UNLOCK = 0x83c62460, 0x83c62470
G = lambda a: e.u64(a)
e.on(0x80c4f3f0, lambda: e.log(T_REMAKE, e.x(0), e.x(1), e.x(2), e.x(3) & 0xffffffff))
e.on(0x80364ee0, lambda: e.log(T_VIEW, e.x(0), e.x(1) & 0xffffffff))
s_cast = e.stub(lambda: e.u64(e.x(0) + 8))
s_read = e.stub(lambda: e.log(T_READ, e.x(0), e.x(1) & 0xffffffff))
e.put(0x84d67398, 'Q', e.stub(lambda: e.log(T_INVALIDATE, e.x(0), e.x(1), e.x(2))))
for g in (0x84ca9850, 0x84ca9860): e.put(G(g), 'B', 1)
e.on(LOCK, lambda: e.log(T_LOCK, e.x(0))); e.on(UNLOCK, lambda: e.log(T_UNLOCK, e.x(0)))

def parameter(rng, size, fill, depth):
    """an object whose $parent chain has up to `depth` links"""
    a = e.new(e.rnd(size)); fill(a)
    e.put(a, 'Q', e.vtable(v00=s_cast)); e.put(a + 8, 'Q', a)
    e.put(a + 0x10, 'QQI', 0, 0, rng.getrandbits(4))
    if depth and rng.random() < .8:
        kind = rng.randrange(8)
        parent = parameter(rng, size, fill, depth - 1)
        if kind == 0: e.put(parent + 8, 'Q', 0)
        gen = e.u32(a + 0x20) + (kind == 1)
        e.put(a + 0x10, 'QQ', kind != 2, 0 if kind == 3 else e.new(struct.pack('<QII', 0 if kind == 4 else parent, 0, gen)))
    return a

def own(rng): return rng.choice([0, 1, 2, 3, 0xff])

def flip(rng, out):
    m = e.new(e.rnd(0xc88))
    def queue():
        return e.new(e.rnd(0x100))
    n = rng.randrange(4)
    passes = e.new(b''.join(q(e.new(e.rnd(16)), queue()) for _ in range(n)) + bytes(16))
    pipeline = e.new(bytes(0x3300))
    room = rng.randrange(6)
    e.put(pipeline + 0x32b0, 'iiQ', rng.randrange(3), room, e.new(e.rnd(8 * 6)))
    e.put(m + 0xbc4, 'i', rng.choice([0, 1]))
    e.put(m + 0xc00, 'B', rng.choice([0, 1, 1, 2]))
    def tree(depth):
        if not depth or rng.random() < .2: return 0
        a = e.alloc(16); e.put(a, 'QQ', tree(depth - 1), tree(depth - 1)); return a
    e.put(m + 0xc68, 'QQ', tree(4), rng.choice([0, e.alloc(16)]))
    e.put(m + 0xb10, 'I', n); e.put(m + 0xb18, 'QQQ', passes, e.new(e.rnd(16)), queue())
    lights = rng.choice([0, 1, 2, 7, 8, 9, 17])
    slots = []
    for _ in range(lights):
        light = e.new(e.rnd(0x870)); s = e.rnd(0x20); struct.pack_into('<Q', s, 0x10, light); slots.append(e.new(s))
    e.put(m + 0xaa8, 'iiQ', lights, lights, e.new(q(*slots) + bytes(8)))
    e.put(m + 0xc04, 'i', rng.choice([0, 0, 0, 1, 2, 3, -1]))
    e.put(m + 0xc0c, 'I', rng.getrandbits(32))
    sun = e.new(e.rnd(0x1a8))
    e.put(sun + 0x178, 'f', rng.choice([0.0, -0.0, 0.1, 0.09, 0.2, -1.0, 1e-45, float('nan'), rng.uniform(0, .3)]))
    def bias(a):
        e.put(a + 0x45, 'BB', own(rng), own(rng))
    def array(depth, count):
        base = array(depth - 1, rng.choice([0, 0, 1, 2])) if depth and rng.random() < .6 else (0, 0)
        params = [parameter(rng, 0x48, bias, 2) for _ in range(count)]
        a = e.new(e.rnd(0x20)); e.put(a + 8, 'iiQQ', count, 0, e.new(q(*params) + bytes(8)), base[0])
        return a, base[1] + count
    def config(a):
        while True:
            b, total = array(2, rng.choice([0, 1, 2]))
            if total >= 2: break
        e.uc.mem_write(a + 0x60, bytes(e.uc.mem_read(b, 0x20))); e.put(a + 0x9c, 'B', own(rng))
    env = e.new(e.rnd(0x158)); e.put(env + 0x150, 'Q', parameter(rng, 0xa0, config, 2))
    e.put(m + 0xc18, 'Q', env)
    e.run(out, 0, FLIP, [m, pipeline, sun])

def read(rng, out):
    m = e.new(e.rnd(0xc88))
    slots = []
    vt = e.vtable(v28=G(0x84cb4fa8) if rng.random() < .5 else e.s_align, v40=G(0x84cb4fb0) if rng.random() < .5 else s_read)
    for _ in range(rng.choice([0, 1, 2, 5])):
        light = e.new(e.rnd(0x870)); s = e.rnd(0x20); struct.pack_into('<Q', s, 0x10, light); slots.append(e.new(s))
        b = e.block(0x20)
        struct.pack_into('<Q', b, 0, vt)
        e.uc.mem_write(light + 0x720, bytes(b)); e.put(light + 0x7a8, 'I', e.align)
        data = e.new(e.rnd(0x40)); e.put(light + 0x738, 'Q', data)
        cells = rng.choice([0, 1, 4, 100, rng.getrandbits(20)])
        layout = e.u64(e.u64(light + 0x730))
        at = data + e.u32(layout + 4)
        e.put(at, 'f', rng.choice([0.0, -1.0, cells * 12.0, cells * 24.0, cells * 0.0002, rng.uniform(0, cells * 12.0 + 1), float('nan')]))
        e.put(light + 0x7f0, 'I', cells)
        e.put(light + 0x5f8, 'I', rng.getrandbits(32) | (0x4000 if rng.random() < .6 else 0))
    e.put(m + 0xaa8, 'iiQ', len(slots), len(slots), e.new(q(*slots) + bytes(8)))
    e.put(m + 0xc0c, 'I', rng.getrandbits(32) & (0xffffffff if rng.random() < .1 else ~2))
    e.run(out, 1, READ, [m])

def case(rng, out):
    e.begin(rng)
    (flip if rng.random() < .6 else read)(rng, out)

main(case, e.report)
