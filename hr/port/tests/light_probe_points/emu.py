# Runs cull_gpu_dispatch 0x80364080 (the light probes' interpolation) under unicorn; f_80296b40 (the shading analysis
# block's bind) and the barrier 0x834bc040 run as they are. The mutexes, the program's bind and update, the block binds, the frame's uniform memory, the
# environment block's write, the texture binds, the NVN calls are stubs that log. Each block bind sets the
# program's update word to the next of a list. One case in 20 has more than 2000 points, so that the limit is reached.
# Not reached: alignment getters other than the storage block's, read twice from one vtable.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/light_probe_points/emu.py <cases.bin> [n] [seed]
import sys, struct
sys.path.insert(0, 'hr/port/tests')
from arena import *

emu = Emu(((0x80364080, 0x80364aa4),), code=((0x80296b40, 0x80296c30), (0x834bc040, 0x834bc084)))
G = lambda a: struct.unpack_from('<Q', emu.img, a - B)[0]
L = lambda i: emu.x(i) & 0xffffffff
SSB_ALIGN = G(0x84cb4fa8)
st = {}
def nextword():
    k = st['k']; st['k'] += 1; emu.put(st['prog'] + 0x14, 'I', emu.u32(st['words'] + 4 * (k % 16)))
emu.on(0x83c62460, lambda: emu.log(1, emu.x(0)) if st['locks'] else None)
emu.on(0x83c62470, lambda: emu.log(2, emu.x(0)) if st['locks'] else None)
def activate(): st['prog'] = emu.x(0); emu.log(3, emu.x(0), emu.x(1))
emu.on(0x802a1760, activate)
def frame_block(): emu.log(4, emu.u64(emu.x(1)), emu.x(2), st['ring']); emu.put(emu.x(0), 'Q', st['ring'])
emu.on(0x802a8fc0, frame_block)
def uniform(): emu.log(5, emu.x(0), emu.x(1), emu.u32(emu.x(2)), L(3)); nextword()
def storage(): emu.log(5, emu.x(0), emu.x(1), L(2), L(3)); nextword()
emu.on(0x8029f590, uniform); emu.on(0x80296c30, storage)
def env(): emu.log(6, emu.x(0), L(1)); nextword()
ENV = None
emu.on(0x80654d70, lambda: emu.log(7, emu.x(0)))
emu.on(0x802a67c0, lambda: emu.log(8, emu.x(0), emu.x(1), L(2), emu.x(3)))
emu.put(G(0x84cad910), 'Q', emu.stub(lambda: emu.log(9, emu.x(0), L(1), L(2), L(3))))
emu.put(0x84d67fd8, 'Q', emu.stub(lambda: emu.log(10, emu.x(0), L(1))))
emu.put(0x84d67398, 'Q', emu.stub(lambda: emu.log(11, emu.x(0), emu.x(1), emu.x(2))))
emu.on(0x83c623e0, lambda: None)
def sleep():
    st['sleeps'] += 1; emu.log(12)
    if st['sleeps'] % 2 == 0: emu.put(st['prog'] + 0x14, 'I', emu.u32(st['prog'] + 0x14) & 0x7fffffff)
emu.on(0x83c62de0, sleep); emu.on(0x80e5a5c0, lambda: 19200000)
def find_env_write():
    # (the branch target at 0x803647a8)
    w = struct.unpack_from('<I', emu.img, 0x803647a8 - B)[0]
    d = w & 0x3ffffff
    return 0x803647a8 + 4 * (d - (1 << 26) if d >> 25 else d)
emu.on(find_env_write(), env)

def ssb(rng, size):
    b = emu.block(size) + emu.rnd(8)
    struct.pack_into('<Q', b, 0, emu.vtable(v28=SSB_ALIGN if rng.random() < .5 else emu.s_align, v58=0x834bc040))
    struct.pack_into('<I', b, 0x88, emu.align)
    return b

def case(rng, out):
    emu.begin(rng)
    big = rng.random() < .05
    slots = rng.choice([2010, 2100, 2300]) if big else rng.choice([0, 1, 2, 5, 12, 40, 0xffffffff])
    n = slots if slots < 10000 else 0
    st.update(k=0, sleeps=0, locks=not big, prog=0)
    frame = rng.getrandbits(40)
    recs = bytearray(emu.rnd(0x38 * n))
    live = .99 if big else rng.choice([.7, .7, 0])
    for i in range(n):
        struct.pack_into('<ffffQ', recs, 0x38 * i + 0x20, *(rng.uniform(-9, 9) for _ in range(3)), 0.0, frame if rng.random() < .3 * (1 - big * .9) else rng.choice([frame - 1, frame + 1, frame ^ 1 << 40]))
        struct.pack_into('<i', recs, 0x38 * i + 0x2c, rng.choice([1, 7, 0x7fffffff]) if rng.random() < live else rng.choice([0, -1, -5]))
    m = emu.rnd(0x32c)
    m[8:0x98] = ssb(rng, 0x80); m[0xf0:0x180] = ssb(rng, 16 * max(n, 1)); m[0x180:0x210] = ssb(rng, 0x80)
    struct.pack_into('<IIQQ', m, 0xd0, slots, 0, emu.new(recs or bytes(16)), frame)
    struct.pack_into('<i', m, 0xec, rng.randrange(max(n, 1)) if rng.random() < .9 else rng.randrange(0, 100))
    # the point block's copy: the address is set again from the memory block
    cnt = rng.choice([1, 2, 2]); m[0x13a] = cnt | rng.randrange(cnt) << 4
    # the program and its variations
    locs = lambda k: emu.new(b''.join(struct.pack('<IIQ', rng.getrandbits(32), 0, 0) for _ in range(max(k, 1))))
    def program():
        p = emu.rnd(0x170)
        struct.pack_into('<I', p, 0x14, rng.choice([0, 0, 1, 0x80000000, 0x80000003]))
        nu, ns = rng.choice([3, 3, 1, 2, 0]), rng.choice([5, 5, 1, 2, 3, 4, 0])
        struct.pack_into('<IIQIIQ', p, 0x48, nu, 0, locs(nu), ns, 0, locs(ns))
        return p
    count = rng.choice([1, 2, 4]); progs = emu.new(b''.join(bytes(program()) for _ in range(count)))
    nopt = rng.choice([4, 4, 1, 2, 3, 5, 0]); opts = b''
    for i in range(max(nopt, 4)):
        o = emu.rnd(0x28); struct.pack_into('<H', o, 0x20, rng.choice([0, 1, 2])); opts += bytes(o)
    var = emu.rnd(0x38); struct.pack_into('<QIIQIIQ', var, 0x10, emu.new(program()), count, 0, progs, nopt, 0, emu.new(opts)); var = emu.new(var)
    for i in range(4): m[0x218 + i] = rng.choice([0, 0, 1, 2, 255])
    struct.pack_into('<Q', m, 0x210, emu.new(struct.pack('<QQ', 0, var)))
    m[0x328] = rng.choice([1] * 9 + [0, 2])
    mgr = emu.new(m)
    words = emu.new(struct.pack('<16I', *(rng.choice([0, 1, 0, 5, 0x80000000, 0x80000001]) for _ in range(16)))); st['words'] = words
    ring = emu.alloc(0x88); st['ring'] = ring
    settings = emu.rnd(0xe24); struct.pack_into('<Q', settings, 0xc00, emu.alloc(0x150)); settings[0xe20] = rng.choice([2, 2, 2, 2, 3, 0xff, 1])
    settings = emu.new(settings) if rng.random() < .93 else 0
    emu.put(0x84e5e258, 'Q', emu.new(bytes(0x1e8) + q(settings)))
    probe = emu.alloc(0x90); emu.put(G(0x84ca0fa8), 'Q', probe)
    e = emu.rnd(0xc8); struct.pack_into('<I', e, 0xc0, rng.choice([0, 0, 1, 2, 3]))
    view = emu.rnd(0x5a0); struct.pack_into('<IIQ', view, 0x590, 1, 0, emu.new(e)); view = emu.new(view)
    arg = emu.new(q(emu.alloc(0xf8), emu.alloc(0xf8), view))
    holder = emu.rnd(0x170); struct.pack_into('<Q', holder, 0xd8, emu.alloc(16)); holder = emu.new(holder)
    emu.run(out, int(big), 0x80364080, (mgr, holder, arg, settings, probe, words, ring))
main(case, emu.report)
