# The pre-actors' list, a part of actor_preactor_render_update 0x83b0a9e0 (0x83b0b66c..0x83b0bf40), under unicorn, with the
# matrix's 0x80828170 and the bake words from the image. Stubs: the loaded model, the random number, the fade, the baked
# lighting's update and end, the mutex calls.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/preactor_list/emu.py <cases.bin> [n] [seed]
import sys, struct
sys.path.insert(0, 'hr/port/tests')
from arena import *

LO, END = 0x83b0b66c, 0x83b0bf44
emu = Emu(((LO, 0x83b0b96c), (0x83b0bb9c, END)))
X = lambda i: UC_ARM64_REG_X19 + i - 19
def stop(): emu.uc.reg_write(UC_ARM64_REG_LR, STOP)
emu.on(END, stop)
emu.on(0x83c62460, lambda: emu.log(1, emu.x(0)))
emu.on(0x83c62470, lambda: emu.log(2, emu.x(0)))
def model():
    v = emu.models[emu.x(1) & 0xffffffff]; emu.log(3, emu.x(1) & 0xffffffff, v); return v
emu.on(0x83b06a60, model)
def random_number():
    w = fb(emu.rng.random()); emu.log(4, emu.x(0), w); emu.set_s(0, w)
emu.on(0x83b71360, random_number)
emu.on(0x83b09ff0, lambda: emu.log(5, emu.x(1), emu.u64(emu.x(1) + 0x18)))
emu.on(0x83b0ea10, lambda: emu.log(6, emu.x(0), emu.x(1) & 0xffffffff, emu.x(2), emu.x(3), emu.x(4)))
emu.on(0x83b0ef50, lambda: emu.log(7, emu.x(0)))
CHAIN = 0x10180000   # (above a case's objects, zeroed by begin)

def case(rng, out):
    emu.begin(rng)
    which, row = rng.randrange(2), rng.randrange(8)
    tab = CHAIN + 0x400
    emu.put(CHAIN, 'Q', CHAIN + 0x200); emu.put(CHAIN + 0x2a0, 'Q', CHAIN + 0x300); emu.put(CHAIN + 0x300, 'Q', tab)
    offsets = {0: 0x10, 2: 0x40, 5: 0x44, 7: 0x50, 14: 0x80}
    for m, o in offsets.items(): emu.put(tab + 12 * m + 4, 'I', o)
    emu.put(0x84cb5a08, 'Q', CHAIN); emu.put(0x84ea25f0, 'Q', CHAIN + 0x200)
    emu.put(0x84c9f3e8, 'Q', CHAIN + 0x700); emu.put(CHAIN + 0x700, 'Q', CHAIN + 0x800)    # (read, not used)
    system = emu.new(bytes(0x2b0)); emu.put(system + 0x120, 'i', row)
    emu.put(CHAIN + 0x600, 'Q', system); emu.put(0x84ca75f0, 'Q', CHAIN + 0x600)
    b = emu.new(emu.block(0x200)); emu.put(b + 0x18, 'Q', emu.alloc(0x200 * 64, 64))
    emu.put(b + 0x30, 'Q', 0)      # (no pool: no flushes)
    instances = []
    def instance_array(n):
        a = emu.alloc(0x98 * n)
        for i in range(n):
            v = emu.rnd(0x98)
            copies = rng.choice((1, 2, 2))
            struct.pack_into('<QQQQ', v, 0x10, b, 0, 0, emu.alloc(16))
            struct.pack_into('<Q', v, 0x78, 0)
            f = rng.getrandbits(16) & ~0x60 & ~0x40
            struct.pack_into('<HHH', v, 0x84, len(instances) % 16, f & 0xff3f, rng.getrandbits(8) << 4 | copies << 2 | rng.randrange(copies))
            struct.pack_into('<Q', v, 0x90, emu.alloc(0x100))
            emu.uc.mem_write(a + 0x98 * i, bytes(v)); instances.append(a + 0x98 * i)
        return a
    def mk_model():
        m = emu.rnd(0x300)
        sphere = emu.new(struct.pack('<4f', *(rng.uniform(-3, 3) for _ in range(3)), rng.uniform(.5, 9)))
        s = bytearray(0x80); struct.pack_into('<12f', s, 0x40, *(rng.uniform(-2, 2) for _ in range(12)))
        struct.pack_into('<Q', m, 0x48, emu.new(s) if rng.random() < .7 else 0); struct.pack_into('<Q', m, 0x60, sphere)
        return emu.new(m)
    types = 4
    emu.models = [mk_model() if rng.random() < .7 else 0 for _ in range(types)]
    parents = 0
    if rng.random() < .7:
        e = b''
        for _ in range(3):
            o = bytearray(0x1d8)
            for off in (0xe8, 0x1a8): struct.pack_into('<12f', o, off, *(rng.uniform(-2, 2) for _ in range(12)))
            e += struct.pack('<Q24x', emu.new(o) if rng.random() < .85 else 0)
        p = bytearray(0x38); struct.pack_into('<IIQ', p, 0x28, 3, 0, emu.new(e)); parents = emu.new(p)
    slots, groups, withparent = [], [], 0
    size = rng.choice((6, 12, 12))
    for t in rng.sample(range(types), rng.randrange(types + 1)):
        n = rng.choice((0, 1, 2, 3)); first, before = len(slots), withparent
        for _ in range(n):
            info = bytearray(0xd0); struct.pack_into('<3fI', info, 0xb0, *(rng.uniform(.5, 2) for _ in range(3)), 0)
            s = emu.rnd(0xf8)
            struct.pack_into('<3f9f3f', s, 0x18, *(rng.uniform(-90, 90) for _ in range(3)), *(rng.uniform(-1, 1) for _ in range(9)), *(rng.uniform(.5, 2) for _ in range(3)))
            struct.pack_into('<QQQ', s, 0x58, emu.new(info), 0, 0)
            pi = rng.choice((-1, -1, 0, 2, 5)); withparent += pi != -1
            struct.pack_into('<I', s, 0x98, rng.getrandbits(32) & ~0x800f83 | rng.choice((0x800, 0x800, 1)))
            struct.pack_into('<h', s, 0xac, pi)
            slots.append(emu.new(s))
        groups.append(emu.new(struct.pack('<HHHH', t, first, n | rng.choice((0, 0x8000)), before)))
    r = emu.rnd(0x6b0)
    for k in range(2):
        l = 0x28 + 0x280 * k
        def buffer(o, n, p): struct.pack_into('<iIQ', r, l + o, n, 0, p)
        buffer(0x28, size, emu.new(emu.rnd(0x20 * size)))
        buffer(0x38, size, instance_array(size)); buffer(0x48, 8, instance_array(8))
        buffer(0x58, size, emu.alloc(8 * size)); buffer(0x68, types, emu.new(emu.rnd(4 * types)))
    if len(slots) > size: return case(rng, out)
    struct.pack_into('<ii', r, 0x5c8, len(slots), len(slots)); struct.pack_into('<Q', r, 0x5d0, emu.new(q(*slots) if slots else bytes(8)))
    struct.pack_into('<ii', r, 0x5d8, len(groups), len(groups)); struct.pack_into('<Q', r, 0x5e0, emu.new(q(*groups) if groups else bytes(8)))
    r = emu.new(r)
    bakes = emu.alloc(0x100)
    sp = STK + 0x80000
    emu.put(sp + 0x38, 'Q', bakes); emu.put(sp + 0x50, 'Q', r); emu.put(sp + 0x70, 'Q', which)
    for i, v in ((19, which), (26, r + 0x28 + 0x280 * which), (27, parents), (28, r)): emu.uc.reg_write(X(i), v)
    emu.uc.reg_write(UC_ARM64_REG_X29, sp + 0xe0)
    emu.run(out, 0, LO, (r, which, parents, bakes, system))

main(case, emu.report, 2000)
