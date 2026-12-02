# Runs the engine's f_80494020 under unicorn. Logged: the mutex calls, desc_register_view 0x834bf750 (a random id).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/shadow_view_sync/emu.py <cases.bin> [n] [seed]
import sys
sys.path.insert(0, 'hr/port/tests')
from arena import *
emu = Emu(((0x80494020, 0x80494238),))
emu.on(0x83c62460, lambda: emu.log(1, emu.x(0))); emu.on(0x83c62470, lambda: emu.log(2, emu.x(0)))
def register():
    assert emu.x(4) == 0x83d07e0a
    i = emu.rng.getrandbits(32); d = emu.x(1)
    emu.log(3, emu.x(0), emu.x(2), emu.x(3), emu.x(5) & 0xffffffff, emu.u64(d), emu.u32(d + 8), emu.u64(d + 0x10), emu.u64(d + 0x18), i); return i
emu.on(0x834bf750, register)
imgq = lambda a: struct.unpack_from('<Q', emu.img, a - B)[0]

def case(rng, out):
    emu.begin(rng)
    base, cnt = rng.choice([0, 3, 100]), rng.choice([0, 1, 4, 8])
    vid = lambda: rng.choice([-1, -1, base, base + 1, base + 3, base + 7, base + 9, rng.getrandbits(31)]) & 0xffffffff
    src, dst = emu.rnd(0xf8), emu.rnd(0xf8)
    struct.pack_into('<I', src, 0x68, vid()); struct.pack_into('<I', dst, 0x68, vid())
    src, dst = emu.new(src), emu.new(dst)
    g = emu.alloc(0x100); emu.put(g + 0xf0, 'Q', src); emu.put(imgq(0x84ca2d50), 'Q', g); emu.put(DATA + 0x10, 'Q', src)
    m = emu.new(emu.rnd(0xa70)); slots = emu.new(emu.rnd(0x28 * 8)); items = emu.alloc(0x80)
    for k in range(8): emu.put(slots + 0x28 * k, 'i', rng.choice([0, 1, 1, 2, 5, -1]))
    emu.put(m + 0x9f0, 'IIQ', cnt, 0, slots)
    for k in range(2):
        c = rng.choice([0, 1, 3, 7]); emu.put(m + 0xa00 + 16 * k, 'iiQ', c, rng.choice([0, c, c + 1, 8]), items + 0x40 * k)
    emu.put(m + 0xa60, 'BBH', rng.choice([0, 1, 2, 255]), 0, base)
    emu.put(imgq(0x84ca2d60), 'Q', m); emu.put(DATA + 0x18, 'Q', m)
    t = emu.new(emu.rnd(0x760)); emu.put(t + 0x1d8, 'Q', rng.choice([dst, t + 0x1e8]))
    emu.run(out, 0, 0x80494020, [t])
main(case, emu.report, 2000)
