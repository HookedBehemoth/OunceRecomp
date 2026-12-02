# Runs the first depth of field's draw 0x80280270 (pass_dof) under unicorn but for its passes: the gate, the temporary
# textures and their samplers, their release and the vignetting's gate, in place. The passes (0x80280608 up to the release
# at 0x80281578) and the vignetting's draw (0x80282d50) are one log each. The dynamic textures' allocation and release, the
# locks and the texture view's registration are stubs that log.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/dof_final/emu.py <cases.bin> [n] [seed]
import sys, struct
sys.path.insert(0, 'hr/port/tests')
from arena import *

emu = Emu(((0x80280270, 0x802851c0),))
G = lambda a: struct.unpack_from('<Q', emu.img, a - B)[0]
st = {}
L = lambda i: emu.x(i) & 0xffffffff
def text(a): return struct.unpack('<3Q', bytes(emu.uc.mem_read(a, 24)).split(b'\0')[0].ljust(24, b'\0'))
def dta():
    w = struct.unpack('<Q10I', emu.uc.mem_read(emu.x(2), 0x30)); u30 = emu.u32(emu.x(2) + 0x30)
    a = st['tex'].pop(); emu.log(1, emu.x(1), *text(w[0]), *w[1:9], u30, L(3), a); return a
def view():
    emu.log(12, *struct.unpack('<QI', emu.uc.mem_read(emu.x(1), 12)), *struct.unpack('<QQ', emu.uc.mem_read(emu.x(1) + 16, 16)), emu.x(2), emu.x(3), L(5), st['id']); return st['id']
def passes():
    emu.log(3); emu.uc.reg_write(UC_ARM64_REG_LR, 0x80281578)
def vignetting():
    emu.log(4); emu.uc.reg_write(UC_ARM64_REG_LR, 0x802815c8)
on = emu.on
on(0x8005ed00, dta); on(0x802737a0, lambda: emu.log(2, emu.x(1)))
on(0x80280608, passes); on(0x80282d50, vignetting)
on(0x83c62460, lambda: emu.log(10, emu.x(0))); on(0x83c62470, lambda: emu.log(11, emu.x(0))); on(0x834bf750, view)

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
    flag = lambda p=.7: rng.random() < p
    count = rng.choice([0, 1, 2, 3]); params = b''
    for _ in range(max(count, 1)):
        p = emu.rnd(0x758)
        for o in (0x360, 0x460, 0x560):
            struct.pack_into('<Q', p, o, rng.choice([0, source()])); struct.pack_into('<I', p, o + 8 + 0x68, vid())
        params += bytes(p)
    contexts = []
    for _ in range(3):
        c = emu.rnd(0x588)
        for o in (0x18, 0x38, 0x58, 0x78, 0x98, 0x118, 0x198, 0x580): c[o] = flag(.75 if o != 0x198 else .4)
        struct.pack_into('<f', c, 0x238, rng.choice([0.0, 0.0, -0.0, -0.5, -1.0, 0.3, 0.9, 1.0, 1.5, 2.0, 2.7, 4.0, 6.0]))
        struct.pack_into('<f', c, 0x258, rng.choice([0.0, 0.0, 0.4, 1.0, 1.2, 2.0, 3.5, -0.5]))
        struct.pack_into('<3f', c, 0x538, rng.choice([.5, 1.0, .25]), rng.choice([.5, 1.0, .33]), rng.choice([.5, 1.0, .7]))
        struct.pack_into('<Q', c, 0x548, rng.choice([0, emu.new(b'\0' * 8), DATA])); contexts.append(emu.new(c))
    o = emu.rnd(0x7e0); o[0x188] = flag(.5)
    struct.pack_into('<I', o, 0x18, rng.choice([0, 1, 3, 0xffffffff])); struct.pack_into('<IIQ', o, 0x5b8, count, rng.getrandbits(32), emu.new(params))
    struct.pack_into('<IIQ', o, 0x5c8, rng.choice([0, 1, 2, 3]), 0, emu.new(struct.pack('<3Q', *contexts)))
    stage = emu.new(o)
    t = emu.rnd(0xe0); struct.pack_into('<HH', t, 0x48, *size()); struct.pack_into('<H', t, 0x52, rng.choice([0, 1, 3])); t[0xc0] = rng.choice([0x1a, 0x1a, 1, 0x23, 0x2c])
    b = emu.rnd(0x68); struct.pack_into('<Q', b, 0x20, emu.new(t))
    d = emu.rnd(0x38); struct.pack_into('<I', d, 0, rng.choice([0, 1, 2, 5])); struct.pack_into('<Q', d, 0x18, emu.new(b))
    st['tex'] = [source() for _ in range(3)]
    emu.run(out, 0, 0x80280270, (stage, emu.new(emu.rnd(0x180)), emu.new(d)))
main(case, emu.report, 3000)
