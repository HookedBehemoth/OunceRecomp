# Runs the noise textures' engine functions under unicorn (kinds): 0 the cellular, 1 the caustics, 2 the gradient noise's
# constructor (0x80cff070, 0x80cfee50, 0x80cfe290 with the base's 0x80cfe3d0 and the parameters' 0x80cfa8f0, 0x80cfcd20),
# 3 the cellular noise's creation 0x809e6050 (with noise_tex3d_create 0x809e60a0), 4 its draw 0x80653810, 5 the compressed
# volume 0x809eb720, 6 all three 0x809eb4a0, 7 the sampler's swizzle 0x809e62e0. The sampler's constructor and texture copy,
# the texture info, GPU memory, texture creation, heap and draw calls are stubs that log.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/noise_texture/emu.py <cases.bin> [n] [seed]
import sys, struct, math, zlib
sys.path.insert(0, 'hr/port/tests')
from arena import *

emu = Emu(((0x80cff070, 0x80cff100), (0x80cfee50, 0x80cff064), (0x80cfe290, 0x80cfe3c4), (0x80cfe3d0, 0x80cfe534), (0x80cfa8f0, 0x80cfa948),
           (0x80cfcd20, 0x80cfcd78), (0x809e6050, 0x809e6094), (0x809e60a0, 0x809e6214), (0x80653810, 0x80653904), (0x80653a40, 0x80653a54),
           (0x809eb720, 0x809eb8ac), (0x809eb4a0, 0x809eb71c), (0x809e62e0, 0x809e6354), (0x809e6220, 0x809e62a4), (0x80ec9ec0, 0x80eca074),
           (0x809ebf10, 0x809ebf28), (0x806546a0, 0x806546d0), (0x80cf9b80, 0x80cf9ba0)), code=((0x809eb440, 0x809eb4a0),))
G = lambda a: struct.unpack_from('<Q', emu.img, a - B)[0]
st = {}
def name(a):
    b = b''
    while (c := bytes(emu.uc.mem_read(a + len(b), 1))) != b'\0': b += c
    return zlib.crc32(b)
def sampler():
    emu.log(1, emu.x(0)); emu.uc.mem_write(emu.x(0), bytes(0xf8)); emu.put(emu.x(0) + 0x68, 'i', -1)
def info():
    sp = emu.uc.reg_read(UC_ARM64_REG_SP)
    emu.log(2, emu.x(0), *[emu.x(i) & 0xffffffff for i in (1, 2)], *[emu.x(i) & 0xffff for i in (3, 4, 5)], emu.x(6) & 0xffffffff, emu.x(7) & 0xff, emu.u32(sp) & 0xff, emu.u32(sp + 8) & 0xff)
    size, al, mip = st['info']; emu.put(emu.x(0) + 0x50, 'QiI', size, al, mip)
def memory():
    d = emu.x(0); emu.log(3, emu.u64(d), emu.u64(d + 8), emu.u64(d + 0x10), emu.u64(d + 0x18), name(emu.u64(d + 0x20)), emu.u32(d + 0x28), *st['mem'])
    emu.put(emu.uc.reg_read(UC_ARM64_REG_X8), 'QIIQQ', st['mem'][0], st['mem'][1], 0, *st['mem'][2:])
def make():
    a = emu.x(1); emu.log(4, emu.x(0), emu.u64(a), emu.u32(a + 8), emu.u64(a + 0x10), emu.u64(a + 0x18), emu.x(2) & 0xffffffff)
def new(tag, size, heap):
    def f():
        a = st['new'].pop(0); emu.log(tag, emu.x(size), emu.x(heap), emu.x(2) & 0xffffffff, a); return a
    return f
emu.on(0x80ec8de0, sampler); emu.on(0x809e9140, info); emu.on(0x805221a0, memory); emu.on(0x80065b10, make)
emu.on(0x809e8270, lambda: emu.log(5, emu.x(0), emu.x(1)))
emu.on(0x83c61db0, lambda: emu.set_s(0, fb(f32(math.log(bf(emu.s(0)))))))
emu.on(0x8005ebe0, new(6, 0, 1)); emu.on(0x8005ea70, new(7, 1, 0))   # (size, heap) and (heap, size)
emu.on(0x80a0a100, lambda: emu.put(emu.x(0), 'QI', DATA + 0x40, 1))
emu.on(0x802a1760, lambda: emu.log(8, emu.x(0), emu.x(1)))
def resolve():
    emu.log(9, emu.x(1), name(emu.u64(emu.x(0) + 8)), st['loc']); emu.put(emu.x(0), 'I', st['loc'])
emu.on(0x80655ea0, resolve)
def ring():
    emu.log(10, emu.u32(emu.x(1)), emu.x(2), st['blk']); emu.put(emu.x(0), 'Q', st['blk'])
emu.on(0x802a8fc0, ring)
emu.on(0x8029f590, lambda: emu.log(11, emu.x(0), emu.x(1), emu.u32(emu.x(2)), emu.x(3) & 0xffffffff))
emu.on(0x80653a60, lambda: emu.log(12, emu.x(0), emu.x(1), emu.x(2)))
for a, t in ((G(0x84c1f870 + 0x60), 13), (G(0x84c1f9a8 + 0x60), 14)):
    emu.on(a, lambda t=t: emu.log(t, emu.x(0), *[emu.x(i) & 0xffffffff for i in (1, 2, 3)], emu.x(4), emu.x(5) & 1))
dims = lambda rng: rng.choice([1, 2, 5, 64, 512])
def fresh(rng):
    emu.begin(rng); st['info'] = rng.getrandbits(34) >> rng.choice([0, 20]), rng.choice([1, 0x40, 0x200, 0x1000, 0x300]), rng.getrandbits(16)
    st['mem'] = [rng.getrandbits(40), rng.getrandbits(32), rng.getrandbits(40), rng.getrandbits(40)]
def texture(rng, o, at):
    struct.pack_into('<HHHHBBH', o, at + 0x40, rng.choice([0, 1, 64]), rng.choice([0, 1, 64]), rng.choice([0, 1, 64]), 0, 0, rng.choice([0, 1, 2, 7]), rng.randrange(11))

def case(rng, out):
    k = rng.randrange(8); fresh(rng)
    if k < 3:
        emu.run(out, k, (0x80cff070, 0x80cfee50, 0x80cfe290)[k], (emu.new(emu.rnd(0x330)),))
    elif k == 3:
        o = emu.rnd(0x290); struct.pack_into('<i', o, 0x1f0, rng.randrange(-1, 6))
        emu.run(out, k, 0x809e6050, (emu.new(o), dims(rng), dims(rng), dims(rng), rng.getrandbits(40), rng.randrange(2)))
    elif k == 4:
        o = emu.rnd(0x290); texture(rng, o, 0x38); n = rng.randrange(1, 4)
        progs, opt = emu.alloc(0x170 * n), bytearray(emu.rnd(0x28)); struct.pack_into('<H', opt, 0x20, rng.choice([0, 1, 2, n, n + 1]))
        var = emu.rnd(0x40); struct.pack_into('<QIIQIIQ', var, 0x10, emu.alloc(0x170), n, 0, progs, rng.choice([1, 2]), 0, emu.new(opt))
        prog = emu.rnd(0x170); struct.pack_into('<Q', prog, 8, emu.new(var)); prog = emu.new(prog)
        table = emu.rnd(0x700); struct.pack_into('<Q', table, 0x6f8, prog); man = emu.new(q(0, 0, emu.new(table))); glob = emu.new(q(man))
        emu.put(0x84caa4a8, 'Q', glob); st.update(loc=rng.getrandbits(32), blk=rng.getrandbits(40))
        emu.run(out, k, 0x80653810, (emu.new(o), rng.getrandbits(40), prog))
    elif k == 5:
        o = emu.rnd(0x1e0); n = emu.rnd(0x270); texture(rng, n, 0x38); struct.pack_into('<Q', o, 0, emu.new(n)); ctx = emu.new(q(rng.getrandbits(40)))
        emu.run(out, k, 0x809eb720, (ctx, emu.new(o), emu.u64(ctx)))
    elif k == 6:
        s = emu.rnd(0x18)
        if rng.random() < .3:   # no memory: an older buffer stays
            c = rng.choice([1, 2, 3]); struct.pack_into('<IIQ', s, 8, c, 0, emu.new(emu.rnd(0x1e0 * 3))); arr = 0
        else: arr = emu.new(emu.rnd(0x5a0))
        # (the slots' textures come from the stub: their sizes are what the noise's info has)
        st['new'] = [arr] + [emu.new(emu.rnd(0x330)) for _ in range(3)]
        emu.run(out, k, 0x809eb4a0, (emu.new(s), rng.getrandbits(40)))
    else:
        emu.run(out, k, 0x809e62e0, (emu.new(emu.rnd(0xf8)), rng.randrange(-2, 8) & 0xffffffff))
main(case, emu.report)
