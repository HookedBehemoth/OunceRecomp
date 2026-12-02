# Runs model_autoplay_anim_bind 0x809bd550 under unicorn, whole, with the three animation objects' sizes (0x8050d7f0,
# 0x8050d8d0, 0x8050a2c0), making (0x8050d5a0, 0x809bca90, 0x809bc1c0) and files (0x80945d60, 0x809bcbe0, 0x809bc2a0), the
# frame control (0x814fbc60), PlayOnce 0x814fb980 and PlayLoop 0x814fb9a0. Stubs that log: the heap, the objects' own bind
# (not ported), the first step 0x809bde10 (test cull_shapes). Kind 1: one of the two play functions.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/model_auto_anims/emu.py <cases.bin> [n] [seed]
import sys, struct
sys.path.insert(0, 'hr/port/tests')
from arena import *

emu = Emu(((0x809bd550, 0x809bd550 + 560 * 4), (0x8050d7f0, 0x8050d7f0 + 56 * 4), (0x8050d8d0, 0x8050d8d0 + 69 * 4),
           (0x8050a2c0, 0x8050a2c0 + 42 * 4), (0x8050d5a0, 0x8050d5a0 + 60 * 4), (0x809bca90, 0x809bca90 + 82 * 4),
           (0x809bc1c0, 0x809bc1c0 + 52 * 4), (0x80945d60, 0x80945d60 + 45 * 4), (0x809bcbe0, 0x809bcbe0 + 129 * 4),
           (0x809bc2a0, 0x809bc2a0 + 45 * 4), (0x814fbc60, 0x814fbc60 + 13 * 4), (0x814fb980, 0x814fb994), (0x814fb9a0, 0x814fba0c)),
          code=((0x8005e700, 0x8005e700 + 48 * 4), (0x8005eb20, 0x8005eb20 + 45 * 4),
                (0x8005ebe0, 0x8005ebe0 + 45 * 4), (0x814fba10, 0x814fba24), (0x814fbc40, 0x814fbc54)))
X = emu.x
m32 = 0xffffffff
def allocate():
    n, align = X(1), X(2)
    if emu.lists and n == emu.lists[0]:
        emu.lists.pop(0); none = emu.rng.random() < 0.1
    else: none = False
    a = 0
    if not none:
        a = (emu.next + align - 1) & ~(align - 1); emu.next = a + n
        assert emu.next <= emu.end
    emu.log(1, X(0), n, align, a); return a
ALLOC = emu.stub(allocate)
for k, t in ((0, 0x8489a9a0), (1, 0x8489aa90), (2, 0x8489aa40)):
    emu.put(t + 0x28, 'Q', emu.stub(lambda k=k: emu.log(3, k, X(0), X(1))))
emu.on(0x809bde10, lambda: emu.log(2, X(0), X(1), emu.s(0)))
ONCE, LOOP = 0x814fb980, 0x814fb9a0

def put(b, at, fmt, *v): struct.pack_into('<' + fmt, b, at, *v)
def case(rng, out):
    emu.begin(rng)
    if rng.random() < 0.2:
        start, end = rng.choice([0, 0, 5, -3]), rng.choice([0, 0, 5, 30, 5000])
        v = rng.choice([start, end, 0, start - 0.5, end + 0.25, rng.uniform(-100, 100), rng.uniform(-1e4, 1e4)])
        loop = rng.randrange(2)
        return emu.run(out, 1 + loop, (ONCE, LOOP)[loop], (0,), (fb(v), fb(start), fb(end)), float_result=True)
    rng_state = emu.new(emu.rnd(16))
    emu.put(0x84e9f788, 'Q', rng_state); emu.put(0x84e9f498, 'Q', 8)
    skel = emu.rnd(0x40); put(skel, 0x38, 'H', rng.choice([0, 1, 3, 40]))
    res = emu.rnd(0x78); put(res, 0x18, 'Q', emu.new(skel)); put(res, 0x6c, 'H', rng.choice([0, 1, 4, 40]))
    unit = emu.rnd(0x300); put(unit, 0xd8, 'Q', emu.new(res)); unit = emu.new(unit)
    frames = lambda: rng.choice([0, 1, 30, 3599, 3600, 3601, 100000])
    def files(make, at, count):
        ps = []
        for _ in range(count): ps.append(emu.new(make()))
        put(anims, at, 'I', count); put(anims, at + 8, 'Q', emu.new(q(*ps) + bytes(8)))
    def skeletal():
        f = emu.rnd(0x60); put(f, 0x40, 'i', frames()); put(f, 0x44, 'i', rng.choice([0, 1, 5])); put(f, 0x4c, 'H', rng.choice([0, 1, 2, 9])); return f
    def material():
        f = emu.rnd(0x70); n = rng.choice([0, 1, 3, 4, 7])
        put(f, 0x30, 'Q', emu.new(emu.rnd(8 * n + 8))); put(f, 0x50, 'Q', emu.new(emu.rnd(8 * n + 8)))
        put(f, 0x58, 'i', frames()); put(f, 0x62, 'HHHH', rng.choice([0, 1, 2, 9]), rng.choice([0, 1, 5]), rng.randrange(4), rng.randrange(4)); put(f, 0x6c, 'H', n); return f
    def visibility():
        f = emu.rnd(0x60); put(f, 0x50, 'i', frames()); put(f, 0x58, 'HH', rng.choice([0, 1, 31, 32, 33]), rng.choice([0, 1, 5])); return f
    anims = emu.rnd(0x398)
    for i in range(0x60): anims[0x330 + i] = rng.choice([0, 1, 1, 2])
    many = rng.random() < 0.03
    counts = [rng.choice([0, 0, 1, 2, 3]) for _ in range(3)]
    if many: counts = [rng.choice([40, 100]), rng.choice([2, 60]), 2]
    files(skeletal, 0, counts[0]); files(material, 0x110, counts[1]); files(visibility, 0x220, counts[2])
    emu.lists = [8 * c for c in counts if c]
    controller = emu.rnd(0x48)
    for at in (0x10, 0x20, 0x30): put(controller, at, 'IIQ', 0, 0, 0)
    put(controller, 0x40, 'fB', 1.0, rng.choice([0x10, 0x10, 0x10, 0, 0x12, 0x14, 0x18]))
    heap = emu.new(q(emu.vtable(v30=ALLOC)))
    size = 0x1000 + sum(counts) * 0x700
    mem = emu.new(emu.rnd(size), 0x40); emu.next, emu.end = mem, mem + size
    emu.put(DATA + 0x40, 'QQ', rng_state, res and emu.u64(unit + 0xd8))
    emu.run(out, 0, 0x809bd550, (emu.new(controller), emu.new(anims), unit, heap))
main(case, emu.report, 1500)
