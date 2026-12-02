# Runs parts of job_list_build_b 0x80c7bd00 under unicorn, each from its first instruction with the registers and stack
# words it needs: the environment objects' storage blocks (kind 0: 0x80c7c724..0x80c7cc74), the views, their cluster data
# block and the claims (kind 1: 0x80c7d1b8..0x80c7d384 with 0x80c7dd48..0x80c7df0c and 0x80c7df44..0x80c7e030); ubo_object_init,
# ubo_object_flush and view_frustum_cluster_data_clear run as they are. The heap's virtual calls (a bump allocator over the
# arena's last part; the claims' may fail), ubo_object_pool_alloc and a view's creation 0x80dd71a0 are stubs that log.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/pipeline_create/emu.py <cases.bin> [n] [seed]
import sys, struct
sys.path.insert(0, 'hr/port/tests')
from arena import *

PARTS = ((0x80c7c724, 0x80c7cc74), (0x80c7d1b8, 0x80c7d384), (0x80c7dd48, 0x80c7dd4c), (0x80c7dda8, 0x80c7df10), (0x80c7df44, 0x80c7e030))
emu = Emu(PARTS + ((0x80c58d70, 0x80c58e2c),), code=((0x80c5f080, 0x80c5f1d8), (0x80c583d0, 0x80c58534), (0x80365940, 0x80365948), (0x834bc140, 0x834bc144)))
G = lambda a: struct.unpack_from('<Q', emu.img, a - B)[0]
st = {}
SP = STK + 0x80000
def bump(n):
    a = (st['top'] + 15) & ~15; st['top'] = a + n; assert st['top'] <= st['end']; return a
def alloc():
    a = 0 if st['fail'] and emu.uc.reg_read(UC_ARM64_REG_LR) == 0x80c7d354 else bump(emu.x(1))
    emu.log(1, emu.x(0), emu.x(1), emu.x(2) & 0xffffffff, a); return a
def pool():
    b, copies, n = emu.x(0), emu.x(2) & 0xffffffff, emu.x(3) & 0xffffffff
    size = (emu.u32(b + 0x40) + 0x3f & ~0x3f) * copies * n + 0x1000; a = (bump(size + 0x40) + 0x3f) & ~0x3f
    emu.log(2, b, emu.x(1), copies, n, a, st['block'], st['pool'])
    emu.put(b + 0x18, 'QQ', a, a - DATA); emu.put(b + 0x30, 'QQ', st['pool'], st['block']); emu.put(b + 0x48, 'HB', n, copies)
def create():
    w = struct.unpack('<IIQiiiiiIIiBBBBi', emu.uc.mem_read(emu.x(2), 0x38))
    emu.log(3, emu.x(0), emu.x(1) & 0xffffffff, w[0], w[2], *(v & 0xffffffff for v in w[3:11]), w[11], w[15] & 0xffffffff, emu.x(3))
emu.on(0x805215b0, pool); emu.on(0x83c61cf0, lambda: 0); emu.on(0x80dd71a0, create)
def stop(): emu.uc.reg_write(UC_ARM64_REG_LR, STOP)
emu.on(0x80c7cc74, stop); emu.on(0x80c7d384, stop)
S_ALLOC = emu.stub(alloc)

def case(rng, out):
    emu.begin(rng)
    heap, cur = (emu.new(q(emu.vtable(v30=S_ALLOC))) for _ in range(2))
    emu.put(G(0x84c9dff0), 'Q', emu.new(q(0, cur))); emu.put(0x84e9f668, 'Q', emu.alloc(0x100)); emu.put(G(0x84cb4890), 'Q', emu.alloc(0x100))
    inner = emu.rnd(0x118); struct.pack_into('<Q', inner, 0x100, DATA); struct.pack_into('<I', inner, 0x108, rng.choice([0, 4, 0xfffffff])); inner = emu.new(inner)
    st['block'] = emu.new(q(0, 0, inner)); st['pool'] = rng.choice([0, inner]); st['fail'] = rng.random() < .15
    h = rng.choice([0, heap, heap]); heaps = emu.new(q(rng.getrandbits(40), h, rng.getrandbits(40), heap))
    o = bytearray(rng.randbytes(0x2240))
    gate = rng.choice([0, 1, 1, 1, 2, 3])
    o[0x12c8] = gate; o[0x1388] = rng.randrange(4); o[0x2038] = rng.choice([0, 1, 1, 3]); struct.pack_into('<i', o, 0x2018, rng.randrange(1, 60))
    options = emu.new(o)
    p = bytearray(rng.randbytes(0x3ca0))
    struct.pack_into('<Q', p, 0x168, options)
    n = rng.choice([0, 1, 2, 3])
    v = bytearray(rng.randbytes(0x5548 * max(n, 1)))
    for i in range(max(n, 1)):
        struct.pack_into('<3i', v, 0x5548 * i + 0x3170, *(rng.randrange(1, 5) for _ in range(3))); v[0x5548 * i + 0x3184] = rng.randrange(1, 4)
        struct.pack_into('<i', v, 0x5548 * i + 0x317c, rng.randrange(1, 100))
    views = emu.new(v); struct.pack_into('<iIQ', p, 0x130, n, 7, views)
    nc = rng.choice([1, 2]); entries = emu.new(rng.randbytes(0x53d8 * nc)); struct.pack_into('<Q', p, 0x1b70, emu.new(struct.pack('<QIIQ', 5, nc, 0, entries)))
    cap = rng.choice([0, 1, 3, 8]); struct.pack_into('<iiQ', p, 0x35e8, 0, cap, emu.alloc(8 * cap + 8))
    np = rng.choice([0, 1, 2]); blocks = emu.new(rng.randbytes(0x600 * 2)); pr = bytearray(rng.randbytes(0x12b8)); struct.pack_into('<iIQ', pr, 0x12a8, np, 0, blocks)
    struct.pack_into('<Q', p, 0x30f0, rng.choice([0, emu.new(pr), emu.new(pr)]))
    pipe = emu.new(p)
    emu.put(G(0x84ca2d60), 'Q', emu.alloc(0x9a8))
    setup = emu.new(struct.pack('<i', rng.choice([0, -1, 1, 2, 3])))
    arena = emu.alloc(0xc000); emu.uc.mem_write(arena, rng.randbytes(0xc000)); st['top'], st['end'] = arena, arena + 0xc000
    kind = rng.randrange(2)
    uc = emu.uc
    R = lambda i, x: uc.reg_write(UC_ARM64_REG_X0 + i, x)
    uc.mem_write(SP, bytes(0x200))
    uc.reg_write(UC_ARM64_REG_X19, pipe)
    if kind == 0:
        uc.reg_write(UC_ARM64_REG_X21, heaps)
        uc.mem_write(SP + 8, q(setup, 0, 0, heaps))
        emu.run(out, 0, 0x80c7c724, (pipe, heaps))
    else:
        uc.reg_write(UC_ARM64_REG_X27, heaps); uc.reg_write(UC_ARM64_REG_X28, setup)
        uc.mem_write(SP + 8, q(setup, 0, pipe + 0x38e0, heaps))
        # (x22, x24.. are the function's own there)
        emu.run(out, 1, 0x80c7d1b8, (pipe, heaps, struct.unpack('<I', uc.mem_read(setup, 4))[0]))
main(case, emu.report, 800)
