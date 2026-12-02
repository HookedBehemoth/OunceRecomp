# The pre-actor instance's fade 0x83b09ff0 (with the opacity's write 0x800ac330 from the image) and the placement's random
# number 0x83b71360 (with the digits' 0x805d2170 from the image) under unicorn.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/preactor_fade/emu.py <cases.bin> [n] [seed]
import io, sys, struct
sys.path.insert(0, 'hr/port/tests')
from arena import *

FADE, OPACITY, RANDOM = 0x83b09ff0, 0x800ac330, 0x83b71360
emu = Emu(((FADE, FADE + 229 * 4), (OPACITY, OPACITY + 167 * 4), (RANDOM, RANDOM + 390 * 4)), code=((0x805d2170, 0x805d2500),))
G = lambda a: struct.unpack_from('<Q', emu.img, a - B)[0]
CHAIN = 0x10180000   # (above a case's objects, zeroed by begin)
def put_got(a, v): emu.uc.mem_write(a, q(v))
S_FADE = emu.stub(lambda: emu.set_s(0, emu.fade))
def case(rng, out):
    emu.begin(rng)
    if rng.random() < .4:
        bits = rng.randint(0, 64)
        v = rng.choice((rng.getrandbits(bits) if bits else 0, 10 ** rng.randint(0, 19), 10 ** rng.randint(0, 19) - 1, 2 ** 32, 2 ** 32 - 1, 2 ** 64 - 1))
        emu.run(io.BytesIO(), 1, RANDOM, (v,))   # (the result is a float: run once more with it in the log)
        emu.log(50, emu.s(0))
        emu.run(out, 1, RANDOM, (v,))
        return
    # the members' table, the opacity's object
    member = rng.choice((0x40, 0x8c, 0x90))
    emu.put(CHAIN + 0x100, 'Q', CHAIN + 0x200); emu.put(CHAIN + 0x200, 'Q', 0)
    tab = CHAIN + 0x400
    emu.put(CHAIN, 'Q', CHAIN + 0x200)                # [g] -> object
    emu.put(CHAIN + 0x2a0, 'Q', CHAIN + 0x300)        # [object + 0xa0]
    emu.put(CHAIN + 0x300, 'Q', tab); emu.put(tab + 0x70, 'I', member)
    put_got(0x84cb5a08, CHAIN)
    custom = rng.random() < .4
    emu.fade = fb(rng.choice((0.0, .25, .5, 1.0, 1.5, rng.uniform(0, 1.2))))
    emu.put(CHAIN + 0x600, 'Q', CHAIN + 0x610); emu.put(CHAIN + 0x610, 'Q', CHAIN + 0x620)
    emu.put(CHAIN + 0x620, 'Q', CHAIN + 0x700); emu.put(CHAIN + 0x750, 'Q', S_FADE if custom else G(0x84ca44b8))
    put_got(0x84c9f3e0, CHAIN + 0x600)
    blk = emu.block(0xa0)
    b = emu.new(blk)
    emu.put(b + 0x18, 'Q', emu.alloc(0x100000 // 8, 64))
    inst = emu.rnd(0x98)
    slot = emu.rnd(0xa8)
    struct.pack_into('<Q', slot, 0x58, rng.choice((0, 0x1234, 0x1234, 0x1234)))
    f = rng.getrandbits(32) & ~0x800f83
    struct.pack_into('<I', slot, 0x98, f | rng.choice((0x800,) * 6 + (0, 0x801, 0x800000 | 0x800)))
    slot[0x9e] = rng.choice((0, 1, 100, 254, 255))
    sa = emu.new(slot) if rng.random() < .95 else 0
    struct.pack_into('<QQ', inst, 0x10, b, sa)
    struct.pack_into('<H', inst, 0x84, rng.randint(0, 7))
    copies = rng.choice((1, 2, 2, 3))
    struct.pack_into('<H', inst, 0x88, rng.getrandbits(12) << 4 | copies << 2 | rng.randrange(copies))
    ia = emu.new(inst)
    emu.run(out, 0, FADE, (0, ia, member, 1 if custom else 0), (emu.fade,))

main(case, emu.report, 4000)
