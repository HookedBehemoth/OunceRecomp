# Runs the engine's env_light_gather 0x80366e00 under unicorn, with its callbacks, env_light_gather_one 0x80366a20 and the
# clusters' 0x834bc700 from the image. A list of lights is a loop in machine code that calls the callback.
# Stubbed: the lights' virtual functions and their update 0x80368f80 (logged).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/env_light_gather/emu.py <cases.bin> [n] [seed]
import struct, sys
sys.path.insert(0, 'hr/port/tests')
from arena import *
emu = Emu(((0x80366a20, 0x80367290),), code=((0x831eb080, 0x831eb120), (0x831eb6a0, 0x831eb730), (0x831b02f0, 0x831b0310), (0x834bc700, 0x834bcb00)))
T_SELECT, T_UPDATE, T_GATHERED, T_DATA = 1, 2, 3, 4
LOOP = STUB + 0x800
emu.uc.mem_write(LOOP, struct.pack('<17I',
    0xa9bd7bfd, 0xa90153f3, 0xf90013f5,   # stp x29, x30, [sp, #-0x30]!; stp x19, x20, [sp, #0x10]; str x21, [sp, #0x20]
    0xaa0103f5, 0xb9400813, 0xf9400814,   # mov x21, x1; ldr w19, [x0, #8]; ldr x20, [x0, #0x10]
    0x34000113,                           # loop: cbz w19, end
    0xf8408681, 0xaa1503e0, 0xf94002a8,   # ldr x1, [x20], #8; mov x0, x21; ldr x8, [x21]
    0xf9400108, 0xd63f0100,               # ldr x8, [x8]; blr x8
    0x51000673, 0x17fffff9,               # sub w19, w19, #1; b loop
    0xf94013f5, 0xa94153f3, 0xa8c37bfd) + struct.pack('<I', RET))
emu.light = lambda: emu.lights[emu.x(0)]
def gathered(): emu.log(T_GATHERED, emu.x(0), emu.light()[0]); return emu.light()[0]
def data():
    n, element, bounds = emu.light()[1:]
    p = emu.x(1)
    if element: emu.put(p, 'Q', element)
    if bounds: emu.put(p + 8, 'Q', bounds)
    emu.log(T_DATA, emu.x(0), element, bounds, n & 0xffffffff); return n
S_SELECT = emu.stub(lambda: emu.log(T_SELECT, emu.x(0), emu.x(1) & 0xffffffff))
S_GATHERED, S_DATA, S_READ = emu.stub(gathered), emu.stub(data), emu.stub(lambda: None)
emu.on(0x80368f80, lambda: emu.log(T_UPDATE, emu.x(0), emu.x(1)))
KNOWN = [struct.unpack_from('<Q', emu.img, 0x84ca9e10 - B)[0], 0x831ee330, 0x831ebf80]
def sphere(rng): return struct.pack('<4f', *[f32(rng.uniform(-12, 12)) for _ in range(3)], rng.choice([0, 1e-8, rng.uniform(0, 3), rng.uniform(0, 20), -1]))
def cluster(rng):
    c = emu.rnd(0x600); struct.pack_into('<I', c, 0, rng.choice([7, 7, 0xffffffff, 3, 5]))
    struct.pack_into('<II', c, 0x44, rng.choice([0, 0xffffffff, 5000, 20000]), rng.choice([0, 0xffffffff, 5000]))
    for i in range(4): struct.pack_into('<4f', c, 0x78 + 16 * i, *[rng.uniform(-1, 1) for _ in range(3)], rng.uniform(-2, 6) + (20 if emu.busy and rng.random() < 0.7 else 0))
    for i in range(16): struct.pack_into('<f', c, 0x178 + 4 * i, rng.uniform(-1, 1) if i < 12 else rng.uniform(-9, 9))
    near, far = (-90, 90) if emu.busy and rng.random() < 0.6 else (rng.uniform(-2, 1), rng.uniform(1, 15))
    struct.pack_into('<ff', c, 0x238, near, far)
    struct.pack_into('<IIQ', c, 0x5d8, 2, 0, emu.new(struct.pack('<2I', rng.randrange(6), rng.randrange(6))))
    struct.pack_into('<Q', c, 0x4b8, emu.vtable(v28=emu.s_align, v40=S_READ))
    struct.pack_into('<QQ', c, 0x4c8, emu.new(q(emu.new(struct.pack('<IIII', 1, rng.choice([0, 0x10]), 0, 0)))), emu.alloc(0x400))
    return emu.new(c)
def light(rng):
    b, often = emu.rnd(0x150), emu.busy and rng.random() < 0.8
    struct.pack_into('<Q', b, 0, emu.vtable(v60=S_DATA, v90=S_SELECT, va8=rng.choice(KNOWN + [S_GATHERED] * 3)))
    struct.pack_into('<Q', b, 0xf0, rng.choice([0, 0x10000100, 0x10000100, 0x10000100]))
    struct.pack_into('<I', b, 0x108, rng.choice([0, 1, 2, 15, 16, 31, 33]))
    if often: struct.pack_into('<Q', b, 0xf0, 0x10000100); struct.pack_into('<I', b, 0x108, rng.choice([0, 1, 2, 15]))
    b[0x131], b[0x132], b[0x148] = (1, rng.choice([1, 1, 0x81]), 1) if often else (rng.choice([0, 1, 3, 255]), rng.choice([1, 0x81, 0x41, 0xff, 0]), rng.choice([0, 1, 1, 255]))
    a = emu.new(b)
    bounds = emu.rnd(0x50); bounds[0x10:0x20] = sphere(rng)
    emu.lights[a] = (1, rng.choice([1, 1, 2]), emu.new(emu.rnd(0x60)), emu.new(bounds)) if often else (rng.choice([0, 1, 1]), rng.choice([0, 1, 1, 1, 2, -1]), rng.choice([0, emu.new(emu.rnd(0x60))]), rng.choice([0] + [emu.new(bounds)] * 4))
    return a
def block(rng, size):
    b = emu.block(size) + emu.rnd(8)
    vt = struct.unpack_from('<Q', b, 0)[0]; emu.put(vt + 0x40, 'Q', S_READ); return b
def case(rng, out):
    emu.begin(rng); emu.lights = {}; emu.busy = rng.random() < 0.6
    s = bytearray(0x1c950)
    s[0x30:0x80] = emu.rnd(0x50)
    struct.pack_into('<I', s, 0x30, rng.choice([0, 0, 0x20000, 0xfffdffff, 0xffffffff])); struct.pack_into('<I', s, 0x3c, rng.choice([0, 1, 5, 31, 31, 0xffffffff]))
    if emu.busy: struct.pack_into('<I', s, 0x30, 0); struct.pack_into('<I', s, 0x3c, 31)
    struct.pack_into('<H', s, 0x50, 0xffff if emu.busy else rng.choice([0, 1, 3, 0x8007, 0xffff, 0xffff])); s[0x54] = 31 if emu.busy else rng.choice([0, 1, 31, 31, 255, 10])
    shared = [light(rng) for _ in range(3)]
    for i in range(5):
        ls = [rng.choice(shared + [light(rng)]) for _ in range(rng.choice([0, 1, 2, 4]))]
        struct.pack_into('<Q', s, 0x58 + 8 * i, emu.new(struct.pack('<QIIQ', emu.vtable(v20=LOOP), len(ls), 0, emu.new(q(*ls)) if ls else 0)))
    struct.pack_into('<i', s, 0x1c0, rng.choice([0, 1]))
    views = emu.rnd(0x88 * 2)
    for i in range(2): struct.pack_into('<QQ', views, 0x88 * i, rng.choice([1] * 12 + [0]), rng.choice([1] * 12 + [0]))
    struct.pack_into('<IIQ', s, 0xd0d0, rng.choice([0, 1, 2]), 0, emu.new(views))
    cl = [cluster(rng) for _ in range(rng.randrange(4))]
    struct.pack_into('<iiQ', s, 0x1c780, len(cl), len(cl), emu.new(q(*cl)) if cl else 0)
    struct.pack_into('<Q', s, 0x1c810, cluster(rng)); struct.pack_into('<i', s, 0x1c828, rng.randrange(9))
    for o, size in ((0x1c830, 0x10 + 0x60 * 20), (0x1c8c0, 0x50 * 20)): s[o:o + 0x90] = block(rng, size)
    # each copy's capacity, at both members' offsets
    mem = emu.u64(emu.u64(struct.unpack_from('<Q', s, 0x1c830 + 0x38)[0] + 0x10) + 0x100)
    for at in range(0, 0x3000, 4): emu.put(mem + at, 'i', rng.choice([0, 2, 8, 8, 20]))
    emu.run(out, 0, 0x80366e00, [emu.new(s), rng.choice([0] * 20 + [1])])
main(case, emu.report, 800)
