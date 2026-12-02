# Runs a view's creation 0x80dd71a0 under unicorn, with the heap's new (0x8005ebe0, 0x8005ea70, 0x8005e700). Stubs that
# log: the effects' default textures 0x80dd77e0, ubo_view_env_blocks_create 0x80c5b2b0 (its argument's words; it gives the
# view its cameras), view_frame_blocks_write 0x803637c0, the occluder's creation 0x80dd7900, view_frustum_cluster_init
# 0x80c5ea90, the debug name's format 0x80037f60 (not logged: only a debug heap has it).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/view_create/emu.py <cases.bin> [n] [seed]
import sys, struct
sys.path.insert(0, 'hr/port/tests')
from arena import *

emu = Emu(((0x80dd71a0, 0x80dd77d0), (0x80dd77d0, 0x80dd77dc)), code=((0x8005ebe0, 0x8005ecb0), (0x8005ea70, 0x8005eb20), (0x8005e700, 0x8005e7c0)))
st = {}
M32 = 0xffffffff
def heap():
    k = st['allocs']; st['allocs'] += 1
    r = 0 if k and st['fail'] >> k & 1 else st['next']
    emu.log(1, emu.x(0), emu.x(1), emu.x(2), r)
    if r: st['next'] += (emu.x(1) + 15) & ~15; assert st['next'] <= st['end']
    return r
def blocks():
    a = emu.x(1); emu.log(3, emu.x(0), *[emu.u32(a + 4 * i) for i in range(4)], emu.u64(a + 16), emu.x(2))
    emu.put(emu.x(0) + 0x10, 'I', st['cameras']); emu.put(emu.x(0) + 0x18, 'Q', st['camera'])
def name():
    emu.put(emu.x(0), 'Qi', emu.x(0) + 0x20, 0x10)
emu.on(0x80dd77e0, lambda: emu.log(2)); emu.on(0x80c5b2b0, blocks)
emu.on(0x803637c0, lambda: emu.log(4, emu.x(0), emu.x(1) & 1, emu.x(2), emu.x(3) & M32))
emu.on(0x80dd7900, lambda: emu.log(5, emu.x(0), emu.x(1) & M32, emu.x(2) & M32, emu.x(3), emu.x(4)))
emu.on(0x80c5ea90, lambda: emu.log(6, emu.x(0), emu.x(1), emu.x(2))); emu.on(0x80037f60, name)
VHEAP = emu.stub(heap)
G = lambda a: struct.unpack_from('<Q', emu.img, a - B)[0]

def case(rng, out):
    emu.begin(rng)
    view = emu.alloc(0x5548); emu.uc.mem_write(view, bytes(emu.rnd(0x5548)))
    st.update(allocs=0, fail=rng.choice([0, 0, 2, 4, 8, 14]), cameras=rng.choice([1, 2, 3, 6, 10, 23, 28, 28])); st['camera'] = emu.new(emu.rnd(0x480 * 28))
    h = emu.new(q(emu.vtable(v30=VHEAP))); h2 = rng.choice([0, 0x7f001000])
    setup = emu.rnd(0x38); struct.pack_into('<i', setup, 0x34, rng.choice([0, -3, 1, 4, 40])); struct.pack_into('<ii', setup, 0x10, rng.randrange(64), rng.randrange(64))
    setup = emu.new(setup); heaps = emu.new(q(1, h, 2, h2))
    st['next'] = emu.alloc(0x1000); st['end'] = st['next'] + 0x1000; emu.uc.mem_write(st['next'], bytes(emu.rnd(0x1000)))
    mgr = emu.alloc(0x100); emu.put(G(0x84c9dff0), 'Q', mgr); emu.put(0x84ea1ba8, 'Q', mgr)
    emu.run(out, 0, 0x80dd71a0, (view, rng.randrange(4), setup, heaps))

n = int(sys.argv[2]) if len(sys.argv) > 2 else 300
rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
with open(sys.argv[1], 'wb') as out:
    out.write(struct.pack('<I', n))
    for i in range(n): case(rng, out)
emu.report()
