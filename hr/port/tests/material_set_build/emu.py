# Runs material_set_build 0x80516f10 under unicorn, whole, with material_set_ctor 0x8050fdb0, model_shape_flags_from_material
# 0x80518380, the state class 0x80d447b0, model_view_alpha_set 0x80520520, model_variant_flag_set 0x80518e00, the heap
# 0x835ae660 and the units' default getters. Stubs that log: the items' visibility and bindings, the scene's two
# listeners, and, in some cases, the getters of a unit class of its own (view parameter, state and view options, state
# class, a shape's material).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/material_set_build/emu.py <cases.bin> [n] [seed]
import sys, struct
sys.path.insert(0, 'hr/port/tests')
from arena import *

emu = Emu(((0x80516f10, 0x80516f10 + 264 * 4), (0x8050fdb0, 0x8050fdb0 + 199 * 4), (0x80518380, 0x80518380 + 663 * 4),
           (0x80d447b0, 0x80d44938)),
          code=((0x80520520, 0x80520520 + 214 * 4), (0x80520880, 0x80520a20), (0x80518e00, 0x80518e00 + 89 * 4)))
X = emu.x
m32 = 0xffffffff
def ask(tag, n, values):
    def f():
        v = emu.rng.choice(values); emu.log(tag, *[X(i) & m32 for i in range(1, n + 1)], v); return v
    return emu.stub(f)
def alpha():
    v = emu.rng.choice([0, 1, 2, 3]); emu.log(1, X(1) & m32, X(2) & m32, emu.s(0), v); return v
ALPHA, STATE, VIEW, OWNMAT, CLASS = emu.stub(alpha), ask(2, 2, [0, 1, 2, 3]), ask(3, 3, [0, 1, 2, 3]), ask(4, 1, [0, 1, 2]), emu.stub(lambda: emu.log(5, X(1) & m32, X(2)))
def visible():
    v = emu.rng.choice([0, 1, 1, 2]); emu.log(6, X(0), v); return v
VISIBLE = emu.stub(visible)
BIND = emu.stub(lambda: emu.log(7, X(0), X(1)))
INSTANCE = emu.stub(lambda: emu.log(8, X(0), X(1), X(2) & m32, X(3)))
MATERIAL = emu.stub(lambda: emu.log(9, X(0), X(1), X(2) & m32))

def put(b, at, fmt, *v): struct.pack_into('<' + fmt, b, at, *v)
def material(rng):
    params = rng.randrange(1, 4)
    records = bytearray()
    for i in range(params):
        records += struct.pack('<QQHB5x', 0, 0, 0x10 * i, rng.choice([8, 9, 10, 11, 12, 13, 14, 15]))
    table = emu.rnd(0x50); put(table, 0x20, 'Q', emu.new(records)); put(table, 0x4a, 'H', params)
    res = emu.rnd(0x220); put(res, 0x0c, 'h', rng.choice([-1, rng.randrange(params)]))
    res[0x15d] = rng.choice([0, 1, 2, 2])
    shading = emu.rnd(0xb0)
    put(shading, 0x10, 'Q', emu.new(q(emu.new(table)))); put(shading, 0x60, 'Q', emu.new(struct.pack('<%di' % params, *[rng.choice([-1, 0, 16]) for _ in range(params)])))
    put(shading, 0x88, 'Q', emu.new(res))
    m = emu.rnd(0x80)
    put(m, 0, 'Q', emu.new(shading)); put(m, 0x10, 'Q', emu.new(emu.rnd(8))); put(m, 0x48, 'Q', emu.new(struct.pack('<16f', *[rng.choice([1.0, 0.0, 0.5]) for _ in range(16)])))
    return m
def case(rng, out):
    emu.begin(rng)
    views, shapes, mats = rng.choice([0, 1, 1, 2, 4]), rng.choice([0, 1, 2, 5]), rng.choice([0, 1, 2, 3])
    own = [rng.random() < 0.25 for _ in range(5)]
    slots = dict(v20=0, vc8=0x80519830, v1e8=0x80517330, v1f0=0x80517340, v228=0x80516f00,
                 v198=ALPHA if own[0] else 0x80520880, v230=STATE if own[1] else 0x835b9f70, v238=VIEW if own[2] else 0x835ba090,
                 v200=OWNMAT if own[3] else 0x835b6260, v2d0=CLASS if own[4] else 0x80d447b0)
    t = bytearray(0x400)
    for k, a in slots.items(): put(t, int(k[1:], 16), 'Q', a)
    u = emu.rnd(0x310)
    put(u, 0, 'Q', emu.new(t)); put(u, 0x1c, 'i', rng.randrange(8))
    inst = emu.rnd(0xa0); put(u, 0x48, 'Q', rng.choice([0, emu.new(inst)])); put(u, 0x60, 'Q', emu.new(emu.rnd(0x10)))
    put(u, 0xf0, 'B', views); put(u, 0xf4, 'HH', shapes, mats)
    if mats == 0: own[3] = own[3]
    objs = bytearray()
    for _ in range(mats): objs += material(rng)
    objs = emu.new(objs); ptrs = 0
    if rng.random() < 0.5:
        order = [objs + 0x80 * i for i in range(mats)]; rng.shuffle(order); ptrs = emu.new(q(*order) if mats else bytes(8))
    put(u, 0x108, 'QQ', objs, ptrs)
    ivt = emu.vtable(v20=VISIBLE, v48=BIND)
    entries, items = bytearray(), []
    for _ in range(shapes):
        f = emu.rnd(0x60); put(f, 0x52, 'H', rng.randrange(max(mats, 1)))
        e = emu.rnd(0x70); put(e, 0, 'Q', emu.new(f)); entries += e
        it = emu.rnd(0x88); put(it, 0, 'Q', ivt); items.append(emu.new(it) if rng.random() < 0.85 else 0)
    put(u, 0x100, 'Q', emu.new(entries)); put(u, 0x158, 'Q', emu.new(q(*items) if items else bytes(8)))
    unit = emu.new(u)
    ctx = emu.new(q(0, emu.alloc(8), emu.alloc(8)))
    scene = emu.rnd(0xa0)
    put(scene, 0x40, 'Q', rng.choice([0, emu.new(q(emu.vtable(v18=MATERIAL)))]))
    put(scene, 0x50, 'Q', rng.choice([0, emu.new(q(emu.vtable(v38=INSTANCE)))]))
    emu.put(0x84ea2780, 'Q', emu.new(scene))
    vt = emu.new(q(0x835ae660, 0))
    mem = emu.new(emu.rnd(0x100 * views + 0x1000 + views * (0x78 + shapes * (4 * 0x18 + 6 * 8) + 64) + mats * (0x14 + views * 12)), 0x10)
    heap = emu.new(q(vt, mem, rng.choice([0, 3, 8]), 1 << 20))
    arg = emu.new(q(heap, ctx))
    emu.put(DATA + 0x40, 'QQQ5B', scene and emu.u64(0x84ea2780), heap, ctx, *own)
    emu.run(out, 0, 0x80516f10, (unit, arg))
main(case, emu.report, 2000)
