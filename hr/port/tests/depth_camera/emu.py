# The occlusion depth buffer's camera 0x804e61f0 (with the change 0x804e63e0 and the grid camera 0x80355650 from the image;
# atan2f in Python) and its frame's start 0x80099050 under unicorn. Dyadic matrices: fused and plain sums are equal.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/depth_camera/emu.py <cases.bin> [n] [seed]
import math, sys, struct
sys.path.insert(0, 'hr/port/tests')
from arena import *

SET, BEGIN = 0x804e61f0, 0x80099050
emu = Emu(((SET, SET + 123 * 4), (0x804e63e0, 0x804e6580), (0x80355650, 0x80355650 + 208 * 4), (BEGIN, BEGIN + 87 * 4)))
import re
asm = __import__('subprocess').run(['tools/re/re', '--game', 'oot', 'asm', '0x804e63e0', '104', '--lines', '200'], capture_output=True, text=True).stdout
ATAN = int(re.search(r'bl #(0x[0-9a-f]+)', asm).group(1), 16)
emu.on(ATAN, lambda: emu.set_s(0, fb(math.atan2(bf(emu.s(0)), bf(emu.s(1))))))

def view(rng):
    r = rng.choice(([1, 0, 0, 0, 1, 0, 0, 0, 1], [0, 1, 0, 0, 0, 1, 1, 0, 0], [-1, 0, 0, 0, 1, 0, 0, 0, -1], [rng.randint(-8, 8) / 8 for _ in range(9)]))
    t = [rng.randint(-800, 800) / 8 for _ in range(3)]
    return [v for k in range(3) for v in (*r[3 * k:3 * k + 3], t[k])]
def frustum(rng, vw):
    f = bytearray(struct.pack('<156f', *(rng.randint(-64, 64) / 16 for _ in range(156))))
    struct.pack_into('<12f', f, 0xa8, *vw)
    n = rng.choice((.25, .5, 1, 0, 2)); fa = rng.choice((n, 100, 1000, 4096, 0))
    struct.pack_into('<8f', f, 0x1c8, n, fa, rng.choice((.75, .8125, 1)), rng.choice((1.5, 1.75)), 1, rng.choice((.5, .625, .75)), 1, 1)
    f[0x268], f[0x269], f[0x26a:0x270] = rng.getrandbits(2), rng.choice((0, 0, 1, 2)), bytes(6)
    return f
def case(rng, out):
    emu.begin(rng)
    emu.align = 0x100; emu.put(DATA, 'I', 0x100)   # (the block is a member: the compiler calls its own alignment)
    d = bytearray(struct.pack('<%df' % (0x3840 // 4), *(rng.randint(-64, 64) / 16 for _ in range(0x3840 // 4))))
    v0 = view(rng)
    d[0x2f50:0x2f50 + 0x270] = frustum(rng, v0)
    struct.pack_into('<IBB', d, 8, rng.getrandbits(32), rng.choice((0, 0, 0, 4, 8, 0xf0)), rng.getrandbits(8))
    struct.pack_into('<HBBB', d, 0x10, rng.getrandbits(16), 0, (c := rng.getrandbits(1)), 1 - c)
    struct.pack_into('<3f', d, 0x3460, rng.choice((0, 1, 8, 1000)), rng.choice((0, .5, 2, 4)), rng.choice((0, .125, .5)))
    if rng.random() < .6:
        b = emu.block(0x240); b[0x4a] = rng.choice((2, 0x12)); d[0x2a98:0x2a98 + 0x88] = b
        if rng.random() < .05: struct.pack_into('<Q', d, 0x2a98 + 0x38, 0)
        p = emu.new(d)
        emu.run(out, 1, BEGIN, (p, emu.new(struct.pack('<12f', *view(rng))), emu.new(struct.pack('<16f', *(rng.random() for _ in range(16))))))
        return
    p = emu.new(d)
    v1 = v0 if rng.random() < .3 else view(rng)
    emu.run(out, 0, SET, (p, emu.new(frustum(rng, v1))), (fb(rng.choice((.5, 1, 2))),))

main(case, emu.report, 3000)
