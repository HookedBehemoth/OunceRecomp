# Runs shader_program_texture_bind 0x802a67c0 (kind 1), f_80298a70 (kind 2: a texture at a location), f_80654cc0 (kind 3:
# a program's update) and f_834c1070 (kind 4: a sampler's update) under unicorn. The NVN calls, the registrations, the
# location update f_80654d70 and the sleep are stubs that log; another thread's update ends during the second sleep.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/texture_bind/emu.py <cases.bin> [n] [seed]
import sys, struct
sys.path.insert(0, 'hr/port/tests')
from arena import *

emu = Emu(((0x802a67c0, 0x802a6cc0), (0x80298a70, 0x80298d10), (0x80654cc0, 0x80654d6c), (0x834c1070, 0x834c1234)))
G = lambda a: struct.unpack_from('<Q', emu.img, a - B)[0]
L = lambda i: emu.x(i) & 0xffffffff
st = {}
def pfn(got, fn): emu.put(G(got), 'Q', emu.stub(fn))
pfn(0x84cadb48, lambda: L(1) | L(2) << 32)
pfn(0x84cadb50, lambda: emu.log(2, emu.x(0), L(1), L(2), emu.x(3)))
pfn(0x84cada10, lambda: emu.uc.mem_write(emu.x(0), bytes(8)))
pfn(0x84cae208, lambda: emu.uc.mem_write(emu.x(0), bytes(emu.x(i) & 255 for i in range(1, 5)) + b'\1'))
emu.on(0x80654d70, lambda: emu.log(3, emu.x(0)))
def register():
    assert emu.x(2) == 0
    emu.log(4, emu.x(0), emu.x(1) - 0xc0, st['id']); return st['id']
emu.on(0x802a6e80, register)
emu.on(0x802a6cc0, lambda: emu.log(5, emu.x(0)))
def reregister():
    assert emu.x(2) == 0
    s = 1 << 63
    if emu.x(1):
        b = bytes(emu.uc.mem_read(emu.x(1), 5)); assert b[4] == 1; s = struct.unpack('<I', b[:4])[0]
    emu.log(6, emu.x(0), s); emu.put(emu.x(0) + 0x68, 'i', st['tex'])
emu.on(0x800634b0, reregister)
emu.on(0x83c623e0, lambda: emu.log(7, emu.x(0)))
def sleep():
    st['sleeps'] += 1; emu.log(8)
    if st['sleeps'] % 2 == 0:
        for a in st['words']: emu.put(a, 'I', emu.u32(a) & 0x7fffffff)
emu.on(0x83c62de0, sleep)
emu.on(0x80e5a5c0, lambda: 19200000); emu.on(0x80e5a620, lambda: 19200000)
emu.on(0x83c61ca0, lambda: st['guard']); emu.on(0x83c61cb0, lambda: None)

def word(rng): return rng.choice([0, 0, 1, 2, 4, 8, 0x21, 0x3e, 0x3f, 0x80000000, 0x80000001, rng.getrandbits(31)])
def location(rng):
    b = lambda: rng.choice([0xff, 0, 3, 31, 0x7f, 0x80])
    return rng.choice([0xffffffff, 0xffffff00 | b()]) if rng.random() < .15 else rng.choice([0xff, 0xfe, 0xfd, 0xfc, 0xfb, 0xfa, 0]) << 24 | b() << 16 | b() << 8 | b()
def case(rng, out):
    emu.begin(rng)
    st.update(sleeps=0, id=rng.choice([5, -1, 0x7fff, rng.getrandbits(16)]), tex=rng.choice([-1, 9, rng.getrandbits(31)]), guard=rng.randrange(2))
    emu.put(G(0x84ca2d28), 'Q', rng.choice([0, 1])); emu.put(G(0x84ca2d20), 'Q', 19200000)
    g = emu.alloc(0x200); emu.put(G(0x84cacc98), 'Q', g)
    mgr = emu.alloc(16); emu.put(G(0x84ca2d60), 'Q', mgr)
    holder = emu.rnd(0x170); struct.pack_into('<Q', holder, 0xd8, emu.alloc(16)); holder = emu.new(holder)
    sampler = emu.rnd(0xf8)
    struct.pack_into('<i', sampler, 0x68, rng.choice([-1, 0, 7, rng.getrandbits(31)]))
    struct.pack_into('<I', sampler, 0xec, word(rng)); struct.pack_into('<h', sampler, 0xf2, rng.choice([-1, 0, 3, -2, 0x7fff]))
    sampler = emu.new(sampler)
    n = rng.choice([1, 2, 5])
    prog = emu.rnd(0x170); struct.pack_into('<I', prog, 0x14, word(rng))
    struct.pack_into('<IIQ', prog, 0x68, n, 0, emu.new(b''.join(struct.pack('<IIQ', location(rng), 0, 0) for _ in range(n))))
    prog = emu.new(prog)
    kind = rng.choice([1, 1, 2, 3, 4])
    st['words'] = (prog + 0x14, sampler + 0xec)
    # (arguments 4..6: what the stubs answer)
    extra = (mgr, st['id'] & 0xffffffff, st['tex'] & 0xffffffff)
    if kind == 1: emu.run(out, 1, 0x802a67c0, (prog, holder, rng.choice([0, 1, 4, n, rng.getrandbits(32)]), sampler, *extra))
    elif kind == 2:
        loc = location(rng)
        while loc == 0xffffffff: loc = location(rng)
        emu.run(out, 2, 0x80298a70, (holder, loc, sampler + 0x68, sampler + 0xf2, *extra))
    elif kind == 3: emu.run(out, 3, 0x80654cc0, (prog + 0x14, prog, 0, sampler, *extra))
    else: emu.run(out, 4, 0x834c1070, (sampler + 0xec, sampler, 0, prog, *extra))
main(case, emu.report)
