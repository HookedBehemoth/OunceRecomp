# Runs the first depth of field's set-up 0x8027fc80 (kind 0) and the other version's draw 0x83515de0 (kind 1) under
# unicorn, with the functions they are made of (0x809ebf10, the tiled cache's 0x834bff30 and 0x834bffb0) as they are. The
# locks, the texture view's registration, the dynamic textures' allocation and release and the other version's five passes
# are stubs that log; the first pass also switches the map's current texture.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/dof_stage/emu.py <cases.bin> [n] [seed]
import sys, struct
sys.path.insert(0, 'hr/port/tests')
from arena import *

emu = Emu(((0x8027fc80, 0x802800c0), (0x83515de0, 0x835163e8), (0x809ebf10, 0x809ebf28), (0x834bff30, 0x834bffb0), (0x834bffb0, 0x834bffd8)))
G = lambda a: struct.unpack_from('<Q', emu.img, a - B)[0]
st = {}
L = lambda i: emu.x(i) & 0xffffffff
def text(a): return struct.unpack('<2Q', bytes(emu.uc.mem_read(a, 16)).split(b'\0')[0].ljust(16, b'\0'))
def tex():
    r = bytearray(emu.rnd(0x98)); struct.pack_into('<HH', r, 0x40, *st['size']()); struct.pack_into('<H', r, 0x4a, st['rng'].choice([0, 1, 3]))
    return emu.new(r)
def dta():
    w = struct.unpack('<Q10I', emu.uc.mem_read(emu.x(2), 0x30)); u30 = emu.u32(emu.x(2) + 0x30)
    a = st['tex'].pop()
    emu.log(1, emu.x(1), *text(w[0]), *w[1:], u30, L(3), a); return a
def pair(i): a = emu.x(i); return [emu.u64(a + 8), emu.u64(a + 16), emu.u32(a + 24)]
def coc():
    emu.log(3, emu.x(0), emu.x(1), L(2), emu.x(3), *pair(4), *pair(5), *pair(6), emu.s(0), emu.s(1))
    emu.put(emu.x(6) + 24, 'I', st['cur'])
def view():
    emu.log(12, *struct.unpack('<QIIQQ', emu.uc.mem_read(emu.x(1), 0x20))[:2], *struct.unpack('<QQ', emu.uc.mem_read(emu.x(1) + 16, 16)), emu.x(2), emu.x(3), L(5), st['id']); return st['id']
on = emu.on
on(0x8005ed00, dta); on(0x802737a0, lambda: emu.log(2, emu.x(1))); on(0x835163f0, coc)
on(0x83516ab0, lambda: emu.log(4, emu.x(0), emu.x(1), L(2), emu.x(3), emu.x(4)))
on(0x83516de0, lambda: emu.log(5, emu.x(0), emu.x(1), L(2), emu.x(3), emu.x(4), emu.s(0), emu.s(1)))
on(0x83517120, lambda: emu.log(6, emu.x(0), emu.x(1), L(2), *pair(3), *pair(4), *pair(5), emu.x(6), L(7), emu.uc.mem_read(emu.uc.reg_read(UC_ARM64_REG_SP), 1)[0]))
on(0x83517890, lambda: emu.log(7, emu.x(0), emu.x(1), L(2), emu.x(3), *pair(4), *pair(5), emu.s(0), emu.s(1)))
on(0x83c62460, lambda: emu.log(10, emu.x(0))); on(0x83c62470, lambda: emu.log(11, emu.x(0))); on(0x834bf750, view)
emu.put(0x84d67e48, 'Q', emu.stub(lambda: emu.log(8, emu.x(0), L(1)))); emu.put(0x84d67e50, 'Q', emu.stub(lambda: emu.log(9, emu.x(0), L(1), L(2))))

def case(rng, out):
    emu.begin(rng)
    st['rng'] = rng; st['id'] = rng.getrandbits(32)
    st['size'] = lambda: (rng.choice([0, 1, 2, 3, 5, 17, 640, 1920]), rng.choice([0, 1, 2, 3, 7, 33, 360, 1080]))
    # the texture view manager
    base, cnt = rng.choice([0, 3, 100]), rng.choice([0, 1, 4, 8])
    m = emu.rnd(0xa70); slots = emu.new(b''.join(struct.pack('<i', rng.choice([0, 1, 1, 2, 5, -1])) + bytes(0x24) for _ in range(8)))
    struct.pack_into('<IIQ', m, 0x9f0, cnt, 0, slots)
    for k in range(2):
        c = rng.choice([0, 1, 3, 7, 8]); struct.pack_into('<iiQ', m, 0xa00 + 16 * k, c, rng.choice([0, c, c + 1, 8]), emu.alloc(0x40 + 8))
    m[0xa60] = rng.choice([0, 1, 2, 0xff]); struct.pack_into('<H', m, 0xa62, base)
    man = emu.new(m); emu.put(G(0x84ca2d60), 'Q', man)
    vid = lambda: rng.choice([-1, -1, base, base + 1, base + 3, base + 7, base + 9, rng.getrandbits(31)]) & 0xffffffff
    def source(pad=0):
        s = bytearray(emu.rnd(pad + 0xc0)); struct.pack_into('<HH', s, pad + 0x40, *st['size']()); struct.pack_into('<H', s, pad + 0x4a, rng.choice([0, 1, 3]))
        struct.pack_into('<I', s, pad + 0x68, vid()); return emu.new(s)
    dt = source(8); buf = bytearray(emu.rnd(0x28)); struct.pack_into('<Q', buf, 0x20, dt); buf = emu.new(buf)
    t = [rng.uniform(-100, 100) for _ in range(2)]; fl = [rng.randrange(2) for _ in range(3)]
    tiled = emu.rnd(0x18); struct.pack_into('<I', tiled, 8, rng.choice([0, 0, 4, 1, 2, 5])); tiled = emu.new(tiled); emu.put(G(0x84ca3178), 'Q', tiled); emu.put(DATA + 0x48, 'QQ', man, tiled)
    if rng.random() < .5:
        p = emu.rnd(0x758); struct.pack_into('<I', p, 0x68, vid()); struct.pack_into('<I', p, 0x160, vid()); param = emu.new(p)
        draw = emu.new(emu.rnd(0x38)); texture = source()
        emu.put(STK + 0x80000, 'B', fl[2]); emu.put(DATA + 0x40, 'B', fl[2])
        emu.run(out, 0, 0x8027fc80, (draw, rng.getrandbits(32), param, rng.getrandbits(40), buf, texture, fl[0], fl[1]), [fb(v) for v in t])
    else:
        o = emu.rnd(0xa0); o[0x78] = rng.choice([0, 1, 1, 2]); o[0x9c] = rng.choice([0, 1, 1, 2, 3])
        struct.pack_into('<I', o, 0x50, rng.randrange(4)); struct.pack_into('<f', o, 0x8c, rng.choice([0.5, .25, 1.0, 0.33])); struct.pack_into('<i', o, 0x94, rng.choice([-1, 0, 1, 2, 3]))
        other = emu.new(o); holder = emu.rnd(0x180); holder = emu.new(holder)
        st['cur'] = rng.randrange(2); emu.put(DATA + 0x44, 'I', st['cur']); st['tex'] = [0 if k in (13, 12, 10, 9) and rng.random() < .1 else tex() for k in range(14)]
        emu.run(out, 1, 0x83515de0, (other, holder, rng.randrange(8), buf, fl[0] | rng.getrandbits(8) << 1), [fb(v) for v in t])
main(case, emu.report, 3000)
