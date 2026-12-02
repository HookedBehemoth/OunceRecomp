# The bake words: an instance's 0x83b0dcd0 (written) and 0x83b0d8c0 (reset), an entry's 0x83b0e200, under unicorn.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/bake_words/emu.py <cases.bin> [n] [seed]
import sys, struct
sys.path.insert(0, 'hr/port/tests')
from arena import *

SET, RESET, BUILD = 0x83b0dcd0, 0x83b0d8c0, 0x83b0e200
emu = Emu(((SET, SET + 222 * 4), (RESET, RESET + 211 * 4), (BUILD, BUILD + 145 * 4)))
G = lambda a: struct.unpack_from('<Q', emu.img, a - B)[0]
CHAIN = 0x10180000   # (above a case's objects, zeroed by begin)
def check():
    v = emu.fits.pop(0); emu.log(1, emu.x(0), emu.x(1), emu.x(2), v); return v
emu.on(0x80431090, check)
def case(rng, out):
    emu.begin(rng)
    if rng.random() < .4:
        e = emu.rnd(0x40)
        struct.pack_into('<Q', e, 0, rng.choice((0, emu.alloc(16), emu.alloc(16), emu.alloc(16))))
        for o in (0x24, 0x34): e[o] = rng.choice((0, 3, 15, 16, 0x7f, 0x80, 0xff))
        for o in (0x38, 0x3c): struct.pack_into('<I', e, o, rng.getrandbits(32) & ~0x800004 | rng.choice((0, 0, 0, 4, 0x800000, 0x800004)))
        file, strict = rng.randint(0, 1), rng.randint(0, 1)
        emu.fits = [rng.randint(0, 1), rng.randint(0, 1)]
        emu.put(0x84eb1958, 'I', file)
        o = emu.new(emu.rnd(16))
        emu.run(out, 1, BUILD, (emu.new(e), o, rng.choice((0, emu.alloc(16))), strict, file))
        return
    row, rows = rng.randrange(8), rng.choice((0x40, 0x90, 0x100))
    tab = CHAIN + 0x400
    emu.put(CHAIN, 'Q', CHAIN + 0x200)                # [g] -> object
    emu.put(CHAIN + 0x2a0, 'Q', CHAIN + 0x300)        # [object + 0xa0]
    emu.put(CHAIN + 0x300, 'Q', tab); emu.put(tab + 14 * 12 + 4, 'I', rows)
    emu.put(0x84cb5a08, 'Q', CHAIN)
    emu.put(CHAIN + 0x600, 'Q', CHAIN + 0x610); emu.put(CHAIN + 0x610 + 0x120, 'I', row)
    emu.put(0x84ca75f0, 'Q', CHAIN + 0x600)
    blk = emu.block(0x200)
    b = emu.new(blk); emu.put(b + 0x18, 'Q', emu.alloc(0x10000, 64))
    inst = emu.rnd(0x98)
    copies = rng.choice((1, 2, 2, 3))
    struct.pack_into('<Q', inst, 0x10, b)
    struct.pack_into('<H', inst, 0x84, rng.randint(0, 7))
    struct.pack_into('<H', inst, 0x88, rng.getrandbits(12) << 4 | copies << 2 | rng.randrange(copies))
    ia = emu.new(inst)
    if rng.random() < .5: emu.run(out, 2, SET, (ia, emu.new(emu.rnd(8)), row, rows))
    else: emu.run(out, 3, RESET, (ia, 0, row, rows))

main(case, emu.report, 4000)
