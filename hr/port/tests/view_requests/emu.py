# Writes the cases for host_libs.cpp (what is tested and what is stubbed: its head comment).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/view_requests/emu.py <cases.bin> [n] [seed]
import ctypes, os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import struct
from arena import Emu, main, q, fb, bf

FN = 0x80353810
e = Emu([(FN, 0x80353bb0)])
T_LOCK, T_UNLOCK, T_PROJECTION = 1, 2, 3
tanf = ctypes.CDLL('libm.so.6').tanf; tanf.restype = ctypes.c_float; tanf.argtypes = [ctypes.c_float]   # (libs uses it too)
e.on(0x83c61dd0, lambda: e.set_s(0, fb(tanf(bf(e.s(0))))))
e.on(0x83c62460, lambda: e.log(T_LOCK, e.x(0))); e.on(0x83c62470, lambda: e.log(T_UNLOCK, e.x(0)))
def projection():
    p = e.x(0)
    assert bytes(e.uc.mem_read(p + 0xb, 1)) == b'\x02' and bytes(e.uc.mem_read(p + 0xf0, 1)) == b'\x01'   # (global mode, not up to date)
    near, far, fovy, aspect = (e.rng.uniform(.1, 2) for _ in range(4))
    e.log(T_PROJECTION, *struct.unpack('<16I', e.uc.mem_read(p + 0x98, 64)), *map(fb, (near, far, fovy, aspect)))
    e.put(p + 0xd8, '4f', near, far, fovy, aspect)
e.on(0x80353bc0, projection)

def view_matrix(rng):   # (binary fractions, the determinant a power of two or 0: nothing is rounded)
    m = [[0.0] * 3 for _ in range(3)]
    for i, j in enumerate(rng.sample(range(3), 3)): m[i][j] = rng.choice([1.0, -1.0, 0.5, 2.0])
    for _ in range(3):
        i, j = rng.sample(range(3), 2); f = rng.choice([1, -1, 0.5, 2])
        m[i] = [a + f * b for a, b in zip(m[i], m[j])]
    if rng.random() < .1: m[rng.randrange(3)] = [0.0] * 3
    return [v for row in m for v in (*row, rng.randint(-800, 800) / 8)]

def ring_list(head, nodes):
    ring = [head] + nodes
    for i, a in enumerate(ring): e.put(a, 'QQ', ring[i - 1], ring[(i + 1) % len(ring)])

def case(rng, out):
    e.begin(rng)
    count = rng.choice([1, 2, 3])
    s, views = e.new(e.rnd(0x48)), e.new(e.rnd(0x158 * count))
    e.put(s + 8, 'IIQ', count, 0, views)
    ring = rng.choice([0, 1, 4, 8]); e.put(s + 0x20, 'I', ring)
    for v in range(count):
        o = views + 0x158 * v
        size = rng.choice([ring, max(ring - 1, 1)]) or 8
        def request(linked):
            a = e.new(e.rnd(0x40)); e.put(a + 0x18, 'QQ', 0, 0)
            e.put(a + 0x28, 'I', rng.choice([0, 1, 0x100, rng.getrandbits(32)])); e.put(a + 0x37, 'B', rng.choice([0, 1, 9, 255]))
            return a
        listed = [request(1) for _ in range(rng.choice([0, 1, 3, 5]))]
        ring_list(o + 0x120, [a + 0x18 for a in listed])
        new = [rng.choice([request(0), request(0), request(0), request(0), 0, *listed[:1]]) for _ in range(size)]
        e.put(o + 0x110, 'IIQ', size, 0, e.new(q(*new)))
        capacity = rng.choice([0, 1, 4, 32])
        e.put(o + 0x130, '4iQ', len(listed), 0x18, rng.randrange(99), capacity, e.new(bytes(8 * capacity + 8)))
        begin = rng.choice([0, 1, 3, 0xfffffffe]) if ring in (1, 4, 8) else rng.choice([0, 2])
        e.put(o + 0x14c, 'II', (begin + rng.choice([0, 1, 2, 4])) & 0xffffffff, begin)
        e.put(o + 0x155, 'B', rng.choice([0, 1, 2, 255]))
    e.run(out, 0, FN, [s, e.new(struct.pack('<12f', *view_matrix(rng))), e.new(struct.pack('<16f', *(rng.uniform(-2, 2) for _ in range(16)))), rng.randrange(4)])

main(case, e.report)
