# Runs the first depth of field's draw 0x80280270 (pass_dof) under unicorn, in place. The draw calls, the dynamic textures'
# allocation and release, the locks and the texture view's registration are stubs that log.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/dof_final/emu.py <cases.bin> [n] [seed]
import math, sys, struct
sys.path.insert(0, 'hr/port/tests')
from arena import *

emu = Emu(((0x80280270, 0x802851c0), (0x83550ec0, 0x83550fb4)))
PATTERN = bytes((i * 37 + 11) & 0xff for i in range(0x74))
R = lambda a, f: struct.unpack('<' + f, emu.uc.mem_read(a, struct.calcsize('<' + f)))
G = lambda a: struct.unpack_from('<Q', emu.img, a - B)[0]
st = {}
L = lambda i: emu.x(i) & 0xffffffff
def text(a): return struct.unpack('<3Q', bytes(emu.uc.mem_read(a, 24)).split(b'\0')[0].ljust(24, b'\0'))
def dta():
    w = struct.unpack('<Q10I', emu.uc.mem_read(emu.x(2), 0x30)); u30 = emu.u32(emu.x(2) + 0x30)
    a = st['tex'].pop(); emu.log(1, emu.x(1), *text(w[0]), *w[1:9], u30, L(3), a); return a
def view():
    emu.log(12, *struct.unpack('<QI', emu.uc.mem_read(emu.x(1), 12)), *struct.unpack('<QQ', emu.uc.mem_read(emu.x(1) + 16, 16)), emu.x(2) if DATA <= emu.x(2) < DATA + (1 << 24) else 1, emu.x(3), L(5), st['id']); return st['id']
def release():
    # (the second target's place keeps a pointer into the stack: marked; then the replaced instruction)
    draw = emu.uc.reg_read(UC_ARM64_REG_X20); o = emu.u64(draw + 8) + 0x218; a = emu.u64(o)
    if a and not mine(a): emu.put(o, 'Q', 1)
    emu.uc.reg_write(UC_ARM64_REG_X8, emu.u32(draw)); emu.uc.reg_write(UC_ARM64_REG_LR, 0x8028157c)
mine = lambda a: DATA <= a < DATA + (1 << 24)
on = emu.on
on(0x8005ed00, dta); on(0x802737a0, lambda: emu.log(2, emu.x(1)))
on(0x80281578, release)
on(0x83c62460, lambda: emu.log(10, emu.x(0))); on(0x83c62470, lambda: emu.log(11, emu.x(0))); on(0x834bf750, view)

def targets(b):
    r = []
    for a in R(b + 0x20, '9Q'):
        r.append(0 if not a else a if DATA <= a < DATA + (1 << 24) else 1)
    second = emu.u64(b + 0x28) if emu.u32(st['draw'] + 4) < 3 else 0   # (later its stack place holds something else)
    return r[0], r[1], (emu.uc.mem_read(second + 0xde, 1)[0] | emu.u32(second + 0xd8) << 8) if second else 0, sum(1 << i for i in range(2, 9) if r[i])
def begin():
    b = emu.x(0); emu.log(20, b, emu.x(1), *R(b + 8, '6I'), L(2), *targets(b))
def bind_sampler():
    p, sam = emu.x(0), emu.x(3); emu.log(7, p + 0x14, p)
    n, t = emu.u32(p + 0x68), emu.u64(p + 0x70); loc = emu.u32(t + 16 * (L(2) if L(2) < n else 0))
    if loc != 0xffffffff:
        emu.log(8, sam, *R(sam + 0xd0, '3I4B')); emu.log(9, emu.x(1), loc, sam + 0x68, sam + 0xf2)
END = emu.stub(lambda: emu.log(17, emu.x(0), emu.x(1)))
UPDATE = emu.stub(lambda: emu.log(19, emu.x(0) if DATA <= emu.x(0) < DATA + (1 << 24) else 1))
on(0x802a2bf0, lambda: emu.uc.mem_write(emu.x(0), PATTERN)); on(0x802a2fc0, lambda: emu.log(4 + 20, emu.x(1), *R(emu.x(0), '29I')))
on(0x802a1760, lambda: emu.log(5, emu.x(0), emu.x(1))); on(0x802a67c0, bind_sampler)
on(0x802aa8f0, lambda: None); on(0x80265760, begin)
on(0x802a46e0, lambda: emu.log(21, *R(emu.x(0) + 8, '7I'), emu.x(1), emu.x(2)))
def draw_words(a): return [a if mine(a) else 1, *R(a, '12I3B')]
on(0x802851c0, lambda: emu.log(22, emu.x(0), emu.x(1), *draw_words(emu.x(2))))
for address, tag in ((0x805c0d50, 28), (0x834a5670, 29), (0x834a5500, 30)):
    on(address, lambda tag=tag: emu.log(tag, emu.x(1), *R(emu.x(0), '29I')))
on(0x83550fc0, lambda: emu.log(31, emu.x(0), emu.x(1))); on(0x83551120, lambda: emu.log(32, emu.x(0), *draw_words(emu.x(1)), emu.x(2)))
on(0x802801f0, lambda: emu.log(17, emu.x(0), emu.x(1)))
def m1(f):
    def run(): emu.set_s(0, fb(f(bf(emu.s(0)))))
    return run
on(0x83c61d60, m1(math.cos)); on(0x83c61d50, m1(math.sin)); on(0x83c61de0, m1(lambda x: 2.0 ** x))
def uniform_call():
    n, t = emu.u32(emu.x(0) + 0x38), emu.u64(emu.x(0) + 0x40); loc = emu.u32(t + 16 * (L(2) if L(2) < n else 0))
    if loc != 0xffffffff: emu.log(25, emu.u64(emu.x(1) + 0xd8), loc, *R(emu.x(3), '4I'))
on(0x809f11e0, uniform_call)
emu.put(0x84d67fd8, 'Q', emu.stub(lambda: emu.log(23, emu.x(0), L(1))))
UNIFORM = emu.stub(lambda: emu.log(25, emu.x(0), emu.x(3) & 0xffffffff, *R(emu.x(5), '4I')))

emu.put(G(0x84ca9c78) + 0x20, 'Q', UPDATE)
def copy():
    emu.log(26, emu.x(0), emu.x(1), *R(emu.x(2), '3I'))
on(0x809f0790, copy); on(0x809ebaf0, lambda: emu.log(20, emu.x(0), emu.x(1), *R(emu.x(0) + 8, '6I'), L(3), *targets(emu.x(0))))
on(0x809ebc00, lambda: emu.log(18, emu.x(0), emu.x(1), emu.u64(emu.x(2))))
on(0x80c73380, lambda: emu.log(27, emu.x(0), emu.x(1), emu.x(2)))

def case(rng, out):
    emu.begin(rng)
    st['id'] = rng.getrandbits(32)
    size = lambda: (rng.choice([0, 1, 2, 3, 5, 17, 640, 1920]), rng.choice([0, 1, 2, 3, 7, 33, 360, 1080]))
    base, cnt = rng.choice([0, 3, 100]), rng.choice([0, 1, 4, 8])
    m = emu.rnd(0xa70); slots = emu.new(b''.join(struct.pack('<i', rng.choice([0, 1, 1, 2, 5, -1])) + bytes(0x24) for _ in range(8)))
    struct.pack_into('<IIQ', m, 0x9f0, cnt, 0, slots)
    for k in range(2):
        c = rng.choice([0, 1, 3, 7, 8]); struct.pack_into('<iiQ', m, 0xa00 + 16 * k, c, rng.choice([0, c, c + 1, 8]), emu.alloc(0x40 + 8))
    m[0xa60] = rng.choice([0, 1, 2, 0xff]); struct.pack_into('<H', m, 0xa62, base)
    man = emu.new(m); emu.put(G(0x84ca2d60), 'Q', man); emu.put(DATA + 0x48, 'Q', man)
    vid = lambda: rng.choice([-1, -1, base, base + 1, base + 3, base + 7, base + 9, rng.getrandbits(31)]) & 0xffffffff
    def source():
        s = bytearray(emu.rnd(0xc0)); struct.pack_into('<HH', s, 0x40, *size()); struct.pack_into('<I', s, 0x68, vid()); return emu.new(s)
    def program():
        p = emu.rnd(0x170); struct.pack_into('<I', p, 0x14, 0)
        locations = lambda n: emu.new(b''.join(struct.pack('<iIII', -1 if rng.random() < .15 else rng.getrandbits(30), 0, 0, 0) for _ in range(n)))
        struct.pack_into('<I', p, 0x38, rng.choice([1, 7, 8, 9, 16])); struct.pack_into('<Q', p, 0x40, locations(16))
        struct.pack_into('<I', p, 0x68, rng.choice([1, 2, 4, 8])); struct.pack_into('<Q', p, 0x70, locations(8)); return emu.new(p)
    flag = lambda p=.7: rng.random() < p
    vt = emu.new(struct.pack('<8Q', 0, 0, UPDATE, 0, 0, END, 0, 0))
    count = rng.choice([0, 1, 2, 3]); params = b''
    nview = max(count, 1)
    for _ in range(nview):
        p = emu.rnd(0x758)
        for o in (0x360, 0x460, 0x560):
            struct.pack_into('<Q', p, o, rng.choice([0, source()])); struct.pack_into('<I', p, o + 8 + 0x68, vid())
        struct.pack_into('<I', p, 0x660 + 0x68, vid())
        struct.pack_into('<Q', p, 0x218, 0); struct.pack_into('<Q', p, 0x1f0, vt); struct.pack_into('<Q', p, 0x258, vt); struct.pack_into('<i', p, 0x258 + 0x70, -1)
        struct.pack_into('<I', p, 0x258 + 0xd8, rng.getrandbits(31)); struct.pack_into('<HB', p, 0x258 + 0xdc, rng.choice([0, 0, 2]), rng.choice([0, 0, 3]))
        params += bytes(p)
    contexts = []
    for _ in range(3):
        c = emu.rnd(0x588)
        for o in (0x18, 0x38, 0x58, 0x78, 0x98, 0xb8, 0xd8, 0xf8, 0x118, 0x198, 0x580): c[o] = flag(.75 if o != 0x198 else .4)
        struct.pack_into('<f', c, 0x238, rng.choice([0.0, 0.0, -0.0, -0.5, -1.0, 0.3, 0.9, 1.0, 1.5, 2.0, 2.7, 4.0, 6.0]))
        struct.pack_into('<f', c, 0x258, rng.choice([0.0, 0.0, 0.4, 1.0, 1.2, 2.0, 3.5, -0.5]))
        struct.pack_into('<3f', c, 0x538, rng.choice([.5, 1.0, .25]), rng.choice([.5, 1.0, .33]), rng.choice([.5, 1.0, .7]))
        struct.pack_into('<Q', c, 0x548, rng.choice([0, emu.new(b'\0' * 8), DATA]))
        for o in (0x1b8, 0x1d8, 0x1f8, 0x218): struct.pack_into('<f', c, o, rng.choice([0.0, 0.05, 1.0, 120.0, rng.uniform(0, 2000)]))
        for o in range(0x4d8, 0x538, 8): struct.pack_into('<Q', c, o, program())
        for o in (0x278, 0x298, 0x2b8, 0x2bc, 0x2c0, 0x2c4, 0x340): struct.pack_into('<f', c, o, rng.choice([0.0, 0.3, 1.0, rng.uniform(0, 5000)]))
        for o in [*range(0x4c8, 0x4d8, 4), *range(0x560, 0x580, 4)]: struct.pack_into('<f', c, o, rng.uniform(-2, 2))
        struct.pack_into('<i', c, 0x380, rng.choice([0, 0, 1, 2, 3, 4, -1]))
        contexts.append(emu.new(c))
    o = emu.rnd(0x8e0); o[0x188] = flag(.5); struct.pack_into('<f', o, 0x8cc, rng.choice([1.0, 0.7, 2.0]))
    o[0x68] = flag(.7); o[0x148] = flag(.7); struct.pack_into('<Q', o, 0x578, rng.choice([0, DATA])); struct.pack_into('<I', o, 0x5b4, rng.choice([0, 0, 1]))
    struct.pack_into('<i3f', o, 0x8c8, rng.choice([0, 0, 1, 1, 2, 3]), rng.choice([1.0, 0.7, 2.0]), rng.choice([0.5, 1.0, 1.5]), rng.choice([0.0, 30.0, 45.0, 200.0]))
    struct.pack_into('<f', o, 0x8d8, rng.uniform(-2, 2))
    parray = emu.new(params); mask = rng.choice([0, 1, 3, 0xffffffff]); struct.pack_into('<I', o, 0x18, mask); struct.pack_into('<IIQ', o, 0x5b8, count, rng.getrandbits(32), parray)
    ncontext = rng.choice([0, 1, 2, 3]); struct.pack_into('<IIQ', o, 0x5c8, ncontext, 0, emu.new(struct.pack('<3Q', *contexts)))
    stage = emu.new(o)
    t = emu.rnd(0xe0); struct.pack_into('<HH', t, 0x48, *size()); struct.pack_into('<H', t, 0x52, rng.choice([0, 1, 3])); t[0xc0] = rng.choice([0x1a, 0x1a, 1, 0x23, 0x2c])
    b = bytearray(0x68); struct.pack_into('<Q', b, 0, vt); struct.pack_into('<6f', b, 8, *[rng.choice([0.0, 1.0, 640.0, 1080.0]) for _ in range(6)]); struct.pack_into('<Q', b, 0x20, emu.new(t))
    d = emu.rnd(0x38); view = rng.choice([0, 1, 2, 5]); struct.pack_into('<I', d, 0, view)
    struct.pack_into('<QQ', d, 8, parray + 0x758 * (view if view < count else 0), contexts[view & mask if view & mask < ncontext else 0])
    n = rng.choice([0.1, 1.0, 5.0]); struct.pack_into('<2f', d, 0x20, n, n * rng.choice([2.0, 100.0, 5000.0])); d[0x30:0x33] = bytes([flag(.5), flag(.5), flag(.5)])
    variations = emu.rnd(0x30); struct.pack_into('<Q', variations, 0x10, program()); struct.pack_into('<IIQ', variations, 0x18, 1, 0, program())
    base = emu.rnd(0x170); struct.pack_into('<Q', base, 8, emu.new(variations)); base = emu.new(base)
    table = emu.new(struct.pack('<Q', base) * 100); manager = bytearray(0x18); struct.pack_into('<Q', manager, 0x10, table)
    emu.put(G(0x84caa4a8), 'Q', emu.new(manager)); vmode = rng.choice([0, 1, 2, 3, 5, 6]); depth = rng.randrange(3)
    emu.put(G(0x84cb4c38), 'I', vmode); emu.put(G(0x84ca5858), 'I', depth); emu.put(G(0x84cadae8), 'Q', UNIFORM)
    emu.put(G(0x84ca2dd8), 'I', 0); emu.put(G(0x84cb4fd0), 'Q', emu.new(bytes(0x80))); emu.put(DATA + 0x50, 'QII', table, vmode, depth)
    struct.pack_into('<Q', d, 0x18, emu.new(b))
    # (the command buffer: its byte +0x10, written by each uniform update, starts set)
    cmd = emu.rnd(0x20); cmd[0x10] = 1; holder = emu.rnd(0x180); struct.pack_into('<Q', holder, 0xd8, emu.new(cmd))
    st['tex'] = [source() for _ in range(3)]
    if rng.random() < .6:   # a draw as large as the blur's texture
        w, h = struct.unpack('<HH', emu.uc.mem_read(st['tex'][-1] + 0x40, 4)); struct.pack_into('<2i', d, 0x28, max(w, 1), rng.choice([max(h, 1), max(h, 1), h + 1]))
    else: struct.pack_into('<2i', d, 0x28, rng.choice([1, 640, 1920]), rng.choice([1, 360, 1080]))
    draw = st['draw'] = emu.new(d)
    emu.run(out, 0, 0x80280270, (stage, emu.new(holder), draw))
main(case, emu.report, 1200)
