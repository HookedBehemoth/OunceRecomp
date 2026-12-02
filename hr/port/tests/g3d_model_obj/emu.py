# Runs nn::g3d's model object under unicorn: its size and the size of its parts (0x8051bd80, skeleton 0x814ff8f0, shape
# 0x814e6fe0 with the blended buffers 0x814ea360, material 0x80450a40) and its making (0x8051e0a0, skeleton 0x814ff970,
# shape 0x814e74a0 with 0x814e7740, material 0x811fb5a0 with 0x814f13b0), with the file's pose (0x811c43c0). The two
# visibility callbacks are stubs that log.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/g3d_model_obj/emu.py <cases.bin> [n] [seed]
import sys, struct
sys.path.insert(0, 'hr/port/tests')
from arena import *

SIZE, INIT, SHAPE_SIZE, SHAPE_INIT, MAT_INIT, SKEL_INIT = 0x8051bd80, 0x8051e0a0, 0x814e6fe0, 0x814e74a0, 0x811fb5a0, 0x814ff970
MAT_SIZE, SKEL_SIZE = 0x80450a40, 0x814ff8f0
emu = Emu(((0x8051bd80, 0x8051c164), (0x8051e0a0, 0x8051e668), (0x814ff8f0, 0x814ff968), (0x814ff970, 0x814ffa5c),
           (0x814e6fe0, 0x814e7494), (0x814ea360, 0x814ea4e0 + 0x24), (0x80450a40, 0x80450a40 + 85 * 4), (0x814e74a0, 0x814e7730),
           (0x814e7740, 0x814e7740 + 73 * 4), (0x811fb5a0, 0x811fb5a0 + 163 * 4), (0x814f13b0, 0x814f13b0 + 19 * 4),
           (0x80c4c3b0, 0x80c4c3c8), (0x811c43c0, 0x811c43c0 + 271 * 4)))
bone_cb = emu.stub(lambda: emu.log(2, emu.x(0), emu.x(1) & 0xffffffff))
mat_cb = emu.stub(lambda: emu.log(3, emu.x(0), emu.x(1) & 0xffffffff))

def put(b, at, fmt, *v): struct.pack_into('<' + fmt, b, at, *v)
def skeleton(rng):
    n = rng.choice([0, 1, 2, 5, 33, 70])
    bones = bytearray()
    for _ in range(n or 1):
        b = emu.rnd(0x58)
        put(b, 0x2e, 'H', (rng.getrandbits(16) & ~7) | rng.choice([0, 0, 0, rng.randrange(8)]))
        big = rng.choice([1, 1, 3.2, 10, 60])
        put(b, 0x30, '10f', *[rng.choice([0, 1, -1, rng.uniform(-big, big)]) for _ in range(10)]); bones += b
    s = emu.rnd(0x40)
    put(s, 4, 'I', rng.getrandbits(32) & ~0x3000 | rng.choice([0, 0x1000, 0x2000]))
    put(s, 0x10, 'Q', emu.new(bones)); put(s, 0x38, 'H', n)
    return emu.new(s), n
def vertex(rng):
    n, bufs, blend = rng.randrange(0, 11), rng.randrange(0, 9), rng.choice([0, 0.1, 0.5])
    attrs = bytearray()
    for _ in range(n or 1):
        a = emu.rnd(0x10)
        a[0xe] = rng.randrange(max(bufs, 1)) if rng.random() < 0.97 else rng.getrandbits(8)
        a[0xf] = (a[0xf] & 0xfe) | (rng.random() < blend); attrs += a
    v = emu.rnd(0x58)
    put(v, 8, 'Q', emu.new(attrs)); put(v, 0x4c, 'BB', n, bufs)
    return emu.new(v)
def shape(rng, bones):
    lods = rng.choice([0, 1, 2, 3, 8, 11, 17])
    meshes = bytearray()
    for _ in range(lods or 1):
        m = emu.rnd(0x38); put(m, 0x34, 'H', rng.choice([0, 1, 2, 7, rng.randrange(40)])); meshes += m
    s = emu.rnd(0x60)
    put(s, 0x10, 'QQ', vertex(rng), emu.new(meshes)); put(s, 0x40, 'Q', emu.new(emu.rnd(0x20)))
    put(s, 0x54, 'H', rng.randrange(bones or 1)); put(s, 0x5a, 'BBB', rng.choice([0, 0, 1, 4]), lods, rng.choice([0, 0, 1, 5, 8, 13, 40]))
    return s
def material(rng):
    tex, params = rng.choice([0, 1, 3, 4, 6, 9]), rng.choice([0, 1, 31, 32, 33, 70])
    t = emu.rnd(0x50); put(t, 0x4a, 'HH', params, rng.choice([0, 1, 8, 60]))
    mode = rng.random()
    m = emu.rnd(0xb0)
    put(m, 0x10, 'QQ', 0 if mode < 0.1 else emu.new(q(0 if mode < 0.2 else emu.new(t))), emu.new(emu.rnd(8 * tex + 8)))
    put(m, 0x58, 'Q', emu.new(emu.rnd(0x80))); put(m, 0x98, 'Q', emu.new(emu.rnd(8 * tex + 8))); m[0xa3] = tex
    return m
def call(fn, *xs):
    for i, v in enumerate(xs): emu.uc.reg_write(XREG[i], v & 0xffffffffffffffff)
    emu.uc.reg_write(UC_ARM64_REG_SP, STK + 0x80000); emu.uc.reg_write(UC_ARM64_REG_LR, STOP)
    emu.uc.emu_start(fn, STOP, count=3000000)

def case(rng, out):
    emu.begin(rng)
    kind = rng.choice([0, 1, 1, 1, 2, 3, 4])
    skel, bones = skeleton(rng)
    copies = lambda: rng.choice([0, 1, 1, 2, 2, 3])
    if kind >= 2:     # a part by itself: its size, then its making in any memory
        if kind == 2:
            arg = emu.rnd(0x80); put(arg, 0, 'Qi', skel, copies()); fns, n = (SKEL_SIZE, SKEL_INIT), 0x78
        elif kind == 3:
            arg = emu.rnd(0x130); put(arg, 0, 'Qii', emu.new(shape(rng, bones)), copies(), copies()); arg[0x10], arg[0x11] = rng.randrange(2), rng.randrange(2)
            put(arg, 0x18, 'Q', rng.choice([0, 0, 1, 8, 0x13])); fns, n = (SHAPE_SIZE, SHAPE_INIT), 0x70
        else:
            arg = emu.rnd(0xc0); put(arg, 0, 'Qi', emu.new(material(rng)), copies()); fns, n = (MAT_SIZE, MAT_INIT), 0x80
        arg = emu.new(arg)
        if rng.random() < 0.3: return emu.run(out, kind, fns[0], (arg,))
        call(fns[0], arg)
        at = {2: 0x10, 3: 0x20, 4: 0x10}[kind]
        size = emu.u64(arg + at)
        obj = emu.new(emu.rnd(n))
        mem = emu.new(emu.rnd(size + 0x10), 0x40)
        if rng.random() < 0.05: emu.put(arg + at + 8, 'Q', 0)
        if rng.random() < 0.05 and size: size -= 1
        emu.put(DATA + 0x40, 'Q', 1)
        return emu.run(out, kind, fns[1], (obj, arg, mem, size))
    shapes, mats = rng.randrange(0, 4), rng.choice([0, 1, 2, 3, 3, 35])
    sb, mb = bytearray(), bytearray()
    for _ in range(shapes): sb += shape(rng, bones)
    for _ in range(mats): mb += material(rng)
    res = emu.rnd(0x78)
    put(res, 0x18, 'Q', skel); put(res, 0x28, 'Q', emu.new(sb)); put(res, 0x38, 'Q', emu.new(mb)); put(res, 0x6a, 'HH', shapes, mats)
    res = emu.new(res)
    arg = emu.rnd(0x188)
    own = 0
    if rng.random() < 0.2:
        o = emu.rnd(0x78); put(o, 0x10, 'Q', emu.u64(skel + 0x10)); put(o, 0x48, 'H', bones); own = emu.new(o)
    put(arg, 0, 'QQiiiii', res, own, copies(), copies(), copies(), copies(), rng.randrange(1, 9))
    put(arg, 0x28, 'Q', rng.choice([0, 0, 0, 8, 0x13])); arg[0x30], arg[0x31] = rng.randrange(2), rng.randrange(2)
    arg = emu.new(arg)
    if kind == 0: return emu.run(out, 0, SIZE, (arg,))
    call(SIZE, arg)
    size = emu.u64(arg + 0x38)
    obj = emu.rnd(0x80)
    put(obj, 0x68, 'QQ', rng.choice([0, bone_cb]), rng.choice([0, mat_cb]))
    obj = emu.new(obj)
    mem = emu.new(emu.rnd(size + 0x10), 0x40)
    if rng.random() < 0.05: emu.put(arg + 0x40, 'Q', 0)
    if rng.random() < 0.05 and size: size -= 1
    emu.run(out, 1, INIT, (obj, arg, mem, size))
main(case, emu.report, 2000)
