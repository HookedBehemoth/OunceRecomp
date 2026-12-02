# A pre-actor type's loaded model, 0x83b06a60, under unicorn.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/resource_slot_unit/emu.py <cases.bin> [n] [seed]
import sys, struct
sys.path.insert(0, 'hr/port/tests')
from arena import *

READY = 0x83b06a60
emu = Emu(((READY, READY + 187 * 4),))
imgq = lambda a: struct.unpack_from('<Q', emu.img, a - B)[0]
emu.on(0x83c61cf0, lambda: emu.tls)
def case(rng, out):
    emu.begin(rng)
    low, high = rng.choice(((10, 20), (0, 0), (15, 15), (20, 30)))
    emu.tls = rng.choice((0, 9, 10, 15, 20, 21, 99))
    block = emu.new(bytes(0x250)); emu.put(0x84cb4890, 'Q', emu.new(q(block)))
    tls = emu.new(bytes(0xb0)); emu.put(tls + 0x98, 'QQ', low, high)
    emu.put(0x84ca34c0, 'Q', emu.new(q(tls)))
    good = rng.random() < .6     # (mostly ready: else nearly every case is null)
    r = lambda v, *other: v if good and rng.random() < .9 else rng.choice((v,) + other)
    def state():
        s = emu.rnd(0x168)
        s[4] = rng.choice((0, 0, 0x10, 0x80, 0x90)); s[0xe] = rng.choice((0, 0x80)); s[0xdb] = r(rng.choice((0, 1, 6)), 2, 5, 7)
        s[0x163] = r(rng.choice((0, 1, 6)), 2, 9)
        struct.pack_into('<I', s, 0x10, r(0xe, 7, 8, 8, 1)); struct.pack_into('<Q', s, 0x30, r(5, 0))
        return emu.new(s) if rng.random() < .95 else 0
    deps = b''
    for _ in range(n := rng.choice((0, 0, 1, 3))):
        deps += struct.pack('<B7xQI4xQ8x', r(0xa, 2, 8, 0), state(), rng.choice((0, 1)), r(0, 3))
    handle = struct.pack('<QB7xQI4xQ8xi4xQ', emu.alloc(16), r(0xa, 2, 8, 0), state(), rng.choice((0, 1)), r(0, 3), n, emu.new(deps or bytes(8)))
    slots = b''
    count = rng.choice((1, 2, 4))
    for _ in range(4):
        owner = bytearray(0xa8); struct.pack_into('<Q', owner, 0xa0, emu.new(bytes([r(1, 0)])))
        slots += struct.pack('<QQ44xI', r(emu.new(owner), 0), r(emu.new(handle), 0), r(0x10000, 0xfffeffff, 0xffffffff))
    types = bytearray(0xc0); struct.pack_into('<IIQ', types, 0xb0, count, 0, emu.new(slots))
    emu.run(out, 0, READY, (emu.new(types), rng.choice((0, 1, 2, 3, 9)), low, high, emu.tls))
main(case, emu.report, 4000)
