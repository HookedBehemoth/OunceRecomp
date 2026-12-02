# The end of actor_preactor_render_update 0x83b0a9e0 (0x83b0bf44..0x83b0c204, 0x83b0c238..0x83b0c24c) and
# cull_group_node_add 0x80ddc350 under unicorn. Stubs: the loaded model, the list's callback, the models' virtuals, the
# engine's listener, the scene's calls, the mutex calls.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/preactor_models/emu.py <cases.bin> [n] [seed]
import sys, struct
sys.path.insert(0, 'hr/port/tests')
from arena import *

LO, END, ADD = 0x83b0bf44, 0x83b0c204, 0x80ddc350
emu = Emu(((LO, END), (0x83b0c238, 0x83b0c250), (ADD, ADD + 200 * 4)))
imgq = lambda a: struct.unpack_from('<Q', emu.img, a - B)[0]
X = lambda i: UC_ARM64_REG_X19 + i - 19
emu.uc.mem_write(imgq(0x84ca3058), b'\x01')      # (the type set-up is done)
emu.on(END, lambda: emu.uc.reg_write(UC_ARM64_REG_LR, STOP))
emu.on(0x83c62460, lambda: emu.log(1, emu.x(0)))
emu.on(0x83c62470, lambda: emu.log(2, emu.x(0)))
def model():
    v = emu.models[emu.x(1) & 0xffffffff]; emu.log(3, emu.x(1) & 0xffffffff, v); return v
emu.on(0x83b06a60, model)
emu.on(0x83c61cf0, lambda: 0)
def is_set():
    v = int(emu.rng.random() < .6); emu.log(4, v); return v
def invoke(): emu.log(5, emu.u64(emu.x(1) + 8), emu.u32(emu.x(1)))
S_SET, S_INVOKE = emu.stub(is_set), emu.stub(invoke)
S_CAST = emu.stub(lambda: 0)
S_ADDED, S_REMOVED = emu.stub(lambda: emu.log(6, emu.x(0))), emu.stub(lambda: emu.log(7, emu.x(0)))
S_NODE = emu.stub(lambda: emu.log(8, emu.x(1), emu.x(2)))
emu.on(0x80809a60, lambda: emu.log(9, emu.x(0), emu.x(1)))
emu.on(0x80809cb0, lambda: emu.log(10, emu.x(0)))
CHAIN = 0x10180000   # (above a case's objects, zeroed by begin)

def unit(rng, vtable):
    m = emu.rnd(0x300)
    n = rng.randrange(1, 4)
    s = bytearray(emu.rnd(0x40)); struct.pack_into('<Q', s, 8, emu.new(emu.rnd(0x14 * n))); struct.pack_into('<H', s, 0x1c, n)
    anim = bytearray(0x48); struct.pack_into('<i', anim, 0x20, rng.choice((-1, 0, 1, 3)))
    struct.pack_into('<Q', m, 0, vtable); struct.pack_into('<Q', m, 0x38, emu.new(s))
    struct.pack_into('<Q', m, 0x168, emu.new(anim) if rng.random() < .8 else 0)
    return emu.new(m)

def group(rng, vtable):
    nodes, cap, heads = [], rng.choice((1, 4, 4)), rng.randrange(3)
    used = rng.randrange(cap + 2)
    g = emu.rnd(0x250)
    a = emu.alloc(0x38 * cap)
    for i in range(cap):
        n = emu.rnd(0x38)
        struct.pack_into('<Q', n, 0, unit(rng, vtable))
        struct.pack_into('<hh', n, 0x18, *rng.choice(((-1, -1), (-1, -1), (0, -1), (-1, 3), (0, 2) if i else (-1, -1))))
        c = [emu.alloc(16) for _ in range(rng.randrange(3))]
        ring = [a + 0x38 * i + 0x20] + c
        for k, p in enumerate(ring):
            link = (ring[k - 1], ring[(k + 1) % len(ring)])
            if k: emu.put(p, 'QQ', *link)
            else: struct.pack_into('<QQIi', n, 0x20, *link, len(c), 8)
        emu.uc.mem_write(a + 0x38 * i, bytes(n))
    hcap = rng.choice((2, 5, 9))
    h = min(heads, cap, hcap)
    # (no room for every head would never end)
    struct.pack_into('<IIQ', g, 0x10, cap, 0, a)
    struct.pack_into('<iiQ', g, 0x20, h, hcap, emu.new(q(*(a + 0x38 * i for i in range(h)), *([0] * (9 - h)))))
    struct.pack_into('<iiQ', g, 0x30, rng.randrange(3), hcap, emu.new(bytes(72)))
    struct.pack_into('<Q', g, 0x60, rng.choice((0, 0x77770, 0x88880)))
    struct.pack_into('<H', g, 0x248, used)
    return emu.new(g)

def case(rng, out):
    emu.begin(rng)
    vtable = emu.alloc(0x2b0)
    for o, f in ((0, S_CAST), (0x280, S_ADDED), (0x290, S_REMOVED)): emu.put(vtable + o, 'Q', f)
    listener = emu.new(q(emu.vtable(v28=S_NODE)))
    owner = emu.alloc(0xa0); emu.put(owner + 0x98, 'I', rng.choice((0, 5, 0x1fff, 0x2001, 0xffffffff))); emu.put(owner + 0x50, 'Q', listener)
    emu.put(0x84ca9cc0, 'Q', emu.new(q(owner)))
    g = group(rng, vtable)
    if rng.random() < .4:
        # one model into a group (a full one, too)
        emu.put(g + 0x20, 'i', min(emu.u32(g + 0x20), struct.unpack('<H', emu.uc.mem_read(g + 0x248, 2))[0]))
        context = emu.new(q(0, 0, 0, 0))
        emu.run(out, 1, ADD, (g, unit(rng, vtable), rng.randrange(2), context, owner + 0x98))
        return
    which, types = rng.randrange(2), 4
    emu.models = [unit(rng, vtable) if rng.random() < .75 else 0 for _ in range(types)]
    infos = b''
    for _ in range(types):
        v = emu.rnd(0xd8); struct.pack_into('<I', v, 0xbc, rng.choice((0x100000, 0x100000, 0xffefffff))); infos += bytes(v)
    types_object = bytearray(0xc0); struct.pack_into('<IIQ', types_object, 0xa0, rng.choice((types, types, 2)), 0, emu.new(infos)); types_object = emu.new(types_object)
    emu.put(0x84eb1940, 'Q', types_object)
    emu.put(0x84ca15a8, 'Q', CHAIN); emu.put(0x84c9dff0, 'Q', CHAIN + 0x100); emu.put(CHAIN + 0x100, 'Q', CHAIN + 0x200)
    emu.put(0x84e9f668, 'Q', CHAIN + 0x300); emu.put(0x84ea1d90, 'Q', 0)
    scene = rng.choice((0x77770, 0x99990))
    emu.put(0x84c9e880, 'Q', CHAIN + 0x400); emu.put(CHAIN + 0x400, 'Q', CHAIN + 0x500); emu.put(CHAIN + 0x558, 'Q', CHAIN + 0x600); emu.put(CHAIN + 0x600, 'Q', scene)
    r = emu.rnd(0x6b0)
    l = 0x28 + 0x280 * which
    records = emu.alloc(0x40) if rng.random() < .8 else 0
    struct.pack_into('<Q', r, l, g); struct.pack_into('<iIQ', r, l + 0x28, 2, 0, records)
    struct.pack_into('<H', r, l + 0x278, rng.randrange(300))
    ready = [0x4000 * (rng.random() < .8) | rng.randrange(5) for _ in range(rng.randrange(types + 1))]
    groups = [emu.new(struct.pack('<HHHH', t, 0, f, 0)) for t, f in zip(rng.sample(range(types), len(ready)), ready)]
    emu.put(g + 0x24, 'i', 9); emu.put(g + 0x34, 'i', 9)      # (no room for every head would never end)
    if emu.u32(g + 0x10) < 4:
        # (a group of one node takes one model)
        groups = groups[:1]
    struct.pack_into('<iiQ', r, 0x5d8, len(groups), 4, emu.new(q(*groups) if groups else bytes(8)))
    struct.pack_into('<I', r, 0x600, rng.getrandbits(32) & ~0x180 | rng.choice((0, 0x80, 0x80, 0x100, 0x180)))
    struct.pack_into('<Q', r, 0x6a8, emu.vtable(v0=S_INVOKE, v8=S_SET))
    r = emu.new(r)
    sp, count = STK + 0x80000, rng.choice((0, 1, 2))
    emu.put(sp + 0x50, 'Q', r); emu.put(sp + 0x70, 'Q', which)
    for i, v in ((19, count), (26, r + l), (28, r)): emu.uc.reg_write(X(i), v)
    emu.uc.reg_write(UC_ARM64_REG_X29, sp + 0xe0)
    emu.run(out, 0, LO, (r, which, count, types_object + 0xa0, scene, owner + 0x98))

main(case, emu.report, 4000)
