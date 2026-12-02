# Runs the other depth of field's five passes under unicorn: the map 0x835163f0 (kind 0), the tile reduction 0x83516ab0 (1),
# the tiles' blur 0x83516de0 (2), the blur 0x83517120 (3), the composite 0x83517890 (4). Their helpers run as they are
# (the target set-up, the kernel, the viewport, the variation search). The draw calls are stubs that log.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/dof_passes/emu.py <cases.bin> [n] [seed]
import math, sys, struct
sys.path.insert(0, 'hr/port/tests')
from arena import *

emu = Emu(((0x835163f0, 0x83516dd8), (0x83516de0, 0x8351711c), (0x83517120, 0x83517888), (0x83517890, 0x83517e38), (0x83517e40, 0x83518228),
           (0x807d4410, 0x807d45d8)), code=((0x809ebf10, 0x809ebf28), (0x809ec020, 0x809ec0d8)))
G = lambda a: struct.unpack_from('<Q', emu.img, a - B)[0]
L = lambda i: emu.x(i) & 0xffffffff
R = lambda a, f: struct.unpack('<' + f, emu.uc.mem_read(a, struct.calcsize('<' + f)))
PATTERN = bytes((i * 37 + 11) & 0xff for i in range(0x74))
on, st = emu.on, {}
def begin():
    b = emu.x(0); emu.log(2, *R(b + 8, '6I'), sum(1 << i for i in range(8) if emu.u64(b + 0x20 + 8 * i)), L(3))
def uniform():
    n = L(2); emu.log(12, n, st['block'], *R(emu.x(1), '%dI' % (n // 4))); emu.put(emu.x(0), 'Q', st['block'])
def m1(f):
    def run(): emu.set_s(0, fb(f(bf(emu.s(0)))))
    return run
def powf(): emu.set_s(0, fb(math.pow(bf(emu.s(0)), bf(emu.s(1)))))
on(0x809ec680, lambda: emu.log(1, emu.x(1), L(2), L(3))); on(0x809ebaf0, begin)
on(0x802a46e0, lambda: emu.log(3, *R(emu.x(0) + 8, '7I'), emu.x(1)))
on(0x802a2bf0, lambda: emu.uc.mem_write(emu.x(0), PATTERN)); on(0x802a2fc0, lambda: emu.log(4, emu.x(1), *R(emu.x(0), '29I')))
on(0x802a1760, lambda: emu.log(5, emu.x(0), emu.x(1))); on(0x809e8270, lambda: emu.log(6, emu.x(0), emu.x(1)))
on(0x80654cc0, lambda: emu.log(7, emu.x(0), emu.x(1))); on(0x834c1070, lambda: emu.log(8, emu.x(1)))
on(0x80298a70, lambda: emu.log(9, emu.x(0), L(1), emu.x(2), emu.x(3))); on(0x802a8fc0, uniform)
on(0x8029f590, lambda: emu.log(13, emu.x(0), emu.x(1), emu.u32(emu.x(2)), L(3)))
on(0x809f1180, lambda: emu.log(14, emu.x(0), emu.x(1))); on(0x809f0a20, lambda: emu.log(15, emu.x(0), emu.x(1)))
on(0x809f0900, lambda: emu.log(16, emu.x(0), emu.x(1), L(2), L(3))); on(0x802801f0, lambda: emu.log(17, emu.x(1)))
on(0x809ebc00, lambda: emu.log(18, emu.x(1), emu.u32(emu.x(2)))); on(0x809f03f0, lambda: emu.log(19, emu.x(1), emu.u64(emu.x(2))))
on(0x8093c5d0, lambda: None); on(0x80654690, lambda: None)
on(0x83c61d60, m1(math.cos)); on(0x83c61d50, m1(math.sin)); on(0x83c61d10, powf)
END = emu.stub(lambda: emu.log(17, emu.x(1)))

NAMES = {0: ['ENABLE_NEAR_COC'], 3: ['FLOOD_FILL', 'ENABLE_NEAR_COC'], 4: ['ENABLE_NEAR_COC', 'VISUALIZE'], 1: [], 2: []}
def text(s): return emu.new(s.encode() + b'\0')
def case(rng, out):
    emu.begin(rng)
    kind = rng.randrange(5)
    size = lambda: (rng.choice([0, 1, 2, 3, 5, 17, 640, 1920]), rng.choice([0, 1, 2, 3, 7, 33, 360, 1080]))
    def tex():
        r = emu.rnd(0x98); struct.pack_into('<HH', r, 0x40, *size()); struct.pack_into('<H', r, 0x4a, rng.choice([0, 1, 3])); return emu.new(r)
    def target():
        r = emu.rnd(0xe0); struct.pack_into('<HH', r, 0x48, *size()); struct.pack_into('<H', r, 0x52, rng.choice([0, 1, 3])); return emu.new(r)
    def locations(n, none): return emu.new(b''.join(struct.pack('<iIII', -1 if rng.random() < none else rng.getrandbits(30), 0, 0, 0) for _ in range(n)))
    def program(variations, variation):
        p = emu.rnd(0x170); struct.pack_into('<Q', p, 8, variations); struct.pack_into('<h', p, 0x22, variation)
        struct.pack_into('<IIQ', p, 0x48, 1, 0, locations(1, 0)); struct.pack_into('<IIQ', p, 0x68, rng.choice([0, 1, 2, 3, 4]), 0, locations(4, .15)); return p
    names = list(NAMES[kind]); others = [n for n in ('FLOOD_FILL', 'OTHER') if n not in names]
    opts = [n for n in names if rng.random() < .9] + [n for n in others if rng.random() < .5]; rng.shuffle(opts)
    stride, total, rows = 1, 1, b''
    for n in reversed(opts):
        vals = [v for v in ('0', '1', '2', '3')[:rng.choice([2, 4])] if rng.random() < .95]
        arr = emu.new(q(*[text(v) for v in vals]) or q(0))
        if stride < 60: stride_, total = stride, stride * max(1, len(vals)); stride = total
        rows = struct.pack('<QQIIQHHI', text(n), 0, len(vals), 0, arr, rng.choice([stride_, stride_, 0]) if n == 'OTHER' else stride_, 0, 0) + rows
    progs = emu.new(b''.join(bytes(program(0, 0)) for _ in range(6)))
    variations = emu.rnd(0x38); struct.pack_into('<QIIQIIQ', variations, 0x10, emu.new(program(0, 0)), rng.choice([0, 1, 3, 6]), 0, progs, len(opts), 0, emu.new(rows or b'\0'))
    variations = emu.new(variations)
    base = emu.new(program(variations, rng.choice([-1, 0, 0, rng.randrange(64)])))
    table = emu.new(q(*[base] * 100)); emu.put(G(0x84caa4a8), 'Q', emu.new(q(0, 0, table)))
    vertices, meshes = emu.alloc(0x1500), emu.alloc(0x500); emu.put(meshes + 0x4b4, 'I', rng.getrandbits(16))
    emu.put(G(0x84ca9c38), 'Q', vertices); emu.put(G(0x84ca9c30), 'Q', meshes)
    mode = rng.choice([0, 0, 1, 2, 3, 4, 5]); emu.put(G(0x84cb4c38), 'i', mode)
    st['block'] = emu.alloc(0x90)
    nv = rng.randrange(1, 4); o = emu.rnd(0xa4); vp = emu.rnd(0x578 * nv)
    for v in range(nv):
        for a, b in ((0x4f0, rng.uniform(.5, 16)), (0x510, rng.uniform(1, 100)), (0x530, rng.choice([0., rng.uniform(.1, 50)])), (0x550, rng.uniform(-5, 5)), (0x570, rng.uniform(-5, 5))):
            struct.pack_into('<f', vp, 0x578 * v + a, b)
    struct.pack_into('<IIQ', o, 8, nv, 0, emu.new(vp)); o[0x30] = rng.randrange(2); o[0x78] = rng.choice([0, 1, 1]); struct.pack_into('<ffiff', o, 0x80, rng.uniform(.1, 5), rng.uniform(.1, 5), rng.randrange(3, 9), .5, rng.uniform(.001, 2))
    struct.pack_into('<f', o, 0x98, rng.uniform(-3, 3)); struct.pack_into('<i', o, 0xa0, rng.randrange(4))
    other = emu.new(o); holder = emu.new(emu.rnd(0x180)); view = rng.randrange(5)
    def pair(): return emu.new(struct.pack('<QQQi', rng.getrandbits(40), tex(), tex(), rng.randrange(2)))
    buf = emu.rnd(0x68); struct.pack_into('<Q', buf, 0, emu.vtable(v28=END)); struct.pack_into('<8Q', buf, 0x20, target(), *(rng.choice([0, 1]) * target() for _ in range(7)))
    struct.pack_into('<Q', buf, 0x60, target()); struct.pack_into('<6f', buf, 8, rng.uniform(-10, 2000), rng.uniform(-10, 2000), 0, 0, 1, 1); buf = emu.new(buf)
    emu.put(DATA + 0x40, 'QQQi', table, vertices, meshes, mode)
    z = [fb(rng.uniform(.1, 100)) for _ in range(2)]; n, f, m = pair(), pair(), pair()
    fill, ksize = rng.randrange(2), rng.choice([0, 1, 2, 3, 4, 7, 10, 11]); emu.put(DATA + 0x60, 'i', fill); emu.put(STK + 0x80000, 'B', fill)
    a, b = tex(), tex()
    if kind == 0: emu.run(out, 0, 0x835163f0, (other, holder, view, buf, n, f, m), z)
    elif kind == 1: emu.run(out, 1, 0x83516ab0, (other, holder, view, a, b))
    elif kind == 2: emu.run(out, 2, 0x83516de0, (other, holder, view, a, b), [fb(rng.choice([0., 1., 2.5])) for _ in range(2)])
    elif kind == 3: emu.run(out, 3, 0x83517120, (other, holder, view, n, f, m, a, ksize))
    else: emu.run(out, 4, 0x83517890, (other, holder, view, buf, n, f), z)
main(case, emu.report, 4000)
