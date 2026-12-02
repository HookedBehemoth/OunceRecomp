# Runs the engine's 0x803dfcd0 (kind 0), 0x803f2130 (kind 1) and 0x83434840 (kind 2) with their getters, under unicorn.
# Stubbed: the casts (the result is [object+8]).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/env_settings_flags/emu.py <cases.bin> [n] [seed]
import struct, sys
sys.path.insert(0, 'hr/port/tests')
from arena import *
GETTERS = (0x83434fe0, 0x834350d0, 0x834351c0, 0x834352b0, 0x83435670, 0x83435760, 0x83435850, 0x83435ee0, 0x83435fd0)
emu = Emu(((0x803dfcd0, 0x803dfcd0 + 4 * 1651), (0x803f2130, 0x803f2130 + 4 * 313), (0x83434840, 0x83434840 + 4 * 252), (0x83431490, 0x834315d0),
           (0x83431670, 0x83431760), (0x834318f0, 0x83431990)), code=[(a, a + 0xf0) for a in GETTERS])
imgq = lambda a: struct.unpack_from('<Q', emu.img, a - B)[0]
emu.uc.mem_write(imgq(0x84cace08), b'\x01')
S_CAST = emu.stub(lambda: emu.u64(emu.x(0) + 8))
TRAMP = STUB + 0x800   # calls x6, then stores s0..s3 at x7
emu.uc.mem_write(TRAMP, struct.pack('<7I', 0xaa1e03f4, 0xaa0703f3, 0xd63f00c0, 0x2d000660, 0x2d010e62, 0xaa1403fe, RET))

def header(b, parents):
    rng = emu.rng
    struct.pack_into('<QQ', b, 0, emu.vt, rng.choice([1] * 6 + [0]))
    struct.pack_into('<QQ', b, 0x10, 0, 0)
    if not parents or rng.random() < 0.1: return
    gen = rng.getrandbits(32)
    obj = emu.new(q(emu.vt, rng.choice(parents + parents + [0])))
    blk = emu.new(struct.pack('<QII', rng.choice([obj, obj, obj, 0]), 0, gen if rng.random() < 0.9 else gen ^ 1))
    struct.pack_into('<QQI', b, 0x10, rng.choice([1, 1, 1, 0]), blk, gen)
def chain():
    made = []
    for _ in range(emu.rng.choice([1, 2, 3])):
        b = emu.rnd(0x258); header(b, made)
        for i in range(0x1c0, 0x1e6): b[i] = emu.rng.getrandbits(1)   # (the settings' bytes are bools)
        made.append(emu.new(b))
    return made[-1]
def settings():
    rng = emu.rng
    b = emu.rnd(0x130)
    r = emu.rnd(0x158); struct.pack_into('<Q', r, 0x150, chain() if rng.random() < 0.9 else 0)
    struct.pack_into('<QQ', b, 0, emu.new(emu.rnd(0x188)) if rng.random() < 0.3 else 0, emu.new(r) if rng.random() < 0.9 else 0)
    return emu.new(b)
FLAGS = [0, 2, 4, 6, 8, 10, 12, 13, 0x14, 0x1c, 0x24, 0x25, 0x26, 0x2c, 0x2d, 0x2e, 0x33, 0x34, 0x35, 0x37, 0x39, 0x3b, 0x3f, 0x43, 0x45, 0x47,
         0x4a, 0x4f, 0x52, 0x53, 0x54, 0x5d, 0x5f, 0x63, 0x67]
def case(rng, out):
    emu.begin(rng)
    emu.vt = emu.vtable(v0=S_CAST)
    p, kind = settings(), rng.choice([0, 0, 0, 1, 2])
    if kind == 0:
        emu.run(out, 0, 0x803dfcd0, [p, rng.choice(FLAGS * 6 + list(range(0x6a)) + [0x1000])])
        return
    func, indices = ((0x803f2130, [0x28, 0x30, 0x3a, 0x5b, 0x66]), (0x83434840, [0x38, 0x44, 0x50, 0x51]))[kind - 1]
    emu.run(out, kind, TRAMP, [p, rng.choice(indices * 4 + [0x29, 0x31, 0x39, 0x3b, 0x5a, 0x67, 0x45, 0x52, 0]), 0, 0, 0, 0, func, emu.alloc(16)])
main(case, emu.report, 6000)
