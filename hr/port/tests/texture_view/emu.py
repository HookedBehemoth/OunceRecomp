# Runs the engine's desc_register_view 0x834bf750 with its handle's release 0x834bf030 under unicorn. Logged: the mutex
# calls, taking a handle, the builder's set-up, the NVN calls, the registration, the pool's invalidate and flush.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/texture_view/emu.py <cases.bin> [n] [seed]
import struct, sys
sys.path.insert(0, 'hr/port/tests')
from arena import *
emu = Emu(((0x834bf750, 0x834bf9a8), (0x834bf030, 0x834bf0c0)))
imgq = lambda a: struct.unpack_from('<Q', emu.img, a - B)[0]
emu.on(0x83c62460, lambda: emu.log(1, emu.x(0))); emu.on(0x83c62470, lambda: emu.log(2, emu.x(0)))
def take():
    emu.log(3, emu.x(0), emu.u32(emu.x(1)), emu.handle); return emu.handle
emu.on(0x800656b0, take)
def setup():
    emu.builder = emu.x(1); emu.log(4, emu.x(0))
emu.on(0x80065880, setup)
def storage():
    assert emu.x(0) == emu.builder; emu.log(5, emu.x(1), emu.x(2))
def size():
    assert emu.x(0) == emu.builder; emu.log(6); return 0x100
def init():
    assert emu.x(1) == emu.builder; t = emu.x(0)
    emu.log(7, t, *struct.unpack('<16Q', emu.uc.mem_read(t, 0x80)))
for got, fn in ((0x84cad8a0, storage), (0x84cae120, size), (0x84cad8b0, init)): emu.put(imgq(got), 'Q', emu.stub(fn))
emu.put(0x84d676c0, 'Q', emu.stub(lambda: emu.log(8, emu.x(0))))
def register():
    emu.log(9, emu.x(0), emu.x(1), emu.x(2), emu.x(3), emu.x(4) & 0xffffffff, emu.id & 0xffffffff); return emu.id & 0xffffffff
emu.on(0x80064920, register)
emu.put(0x84d67398, 'Q', emu.stub(lambda: emu.log(10, emu.x(0), emu.x(1), emu.x(2))))

def case(rng, out):
    emu.begin(rng)
    system = emu.new(emu.rnd(0xd30)); emu.put(0x84e9fca8, 'Q', system)
    base, count = rng.choice([0, 3, 100]), rng.choice([0, 1, 4, 8])
    slots = bytearray(emu.rnd(0x28 * max(count, 1)))
    for i in range(max(count, 1)): struct.pack_into('<I', slots, 0x28 * i + 4, rng.choice([0, 1, 1, rng.getrandbits(32)]))
    heap = emu.rnd(0x180); storage_at = emu.alloc(0x4000, 64); struct.pack_into('<Q', heap, 0x18, storage_at); heap = emu.new(heap)
    pool = emu.rnd(0x118); mapped = emu.new(emu.rnd(0x4000), 64)
    struct.pack_into('<QIIQ', pool, 0x100, mapped, rng.choice([0, 4, rng.getrandbits(32)]), 0, rng.choice([heap, heap, 0])); pool = emu.new(pool)
    m = bytearray(rng.randbytes(0xd00))
    struct.pack_into('<IIQ', m, 0x9f0, count, 0, emu.new(slots))
    for o in (0xa30, 0xa50):
        cap = rng.choice([0, 1, 4]); struct.pack_into('<iiQ', m, o, rng.randrange(cap + 1), cap, emu.new(emu.rnd(8 * 5)))
    struct.pack_into('<H', m, 0xa62, base)
    struct.pack_into('<QQ', m, 0xca8, storage_at + rng.choice([0, 0x20, 0x100, 0x1230]), pool)
    t = emu.rnd(0x90); struct.pack_into('<iH', t, 0x80, rng.choice([1, 1, 2, 0, 5]), rng.choice([0, 1, 2, 3, 37, 127])); t = emu.new(t)
    emu.handle = emu.new(q(t)) if rng.random() < 0.95 else 0
    emu.id = rng.choice([-1, -1, base, base + 1, base + 3, base + 7, base + 20, rng.getrandbits(31)])
    d = emu.new(emu.rnd(0x20))
    emu.run(out, 0, 0x834bf750, [emu.new(m), d, emu.new(emu.rnd(0x28)), rng.getrandbits(40), emu.new(b'countup\0'), 0, system + 0xd20])
main(case, emu.report, 3000)
