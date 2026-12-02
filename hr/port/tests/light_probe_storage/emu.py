# Runs gpu_calc_block_create 0x80c5c5a0 with ubo_object_init 0x80c5f080 under unicorn. The heap's allocation (some calls
# fail), the mutexes, the GPU memory (ubo_object_block_alloc: it may fail, or give no pool), ubo_object_set_buffer, the
# memory block's destructor and the undoing f_8093e230 are stubs that log.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/light_probe_storage/emu.py <cases.bin> [n] [seed]
import sys, struct
sys.path.insert(0, 'hr/port/tests')
from arena import *

emu = Emu(((0x80c5c5a0, 0x80c5d688),), code=((0x80c5f080, 0x80c5f1d8),))
G = lambda a: struct.unpack_from('<Q', emu.img, a - B)[0]
L = lambda i: emu.x(i) & 0xffffffff
st = {}
def bump(n):
    a = (st['top'] + 15) & ~15; st['top'] = a + n; assert st['top'] <= DATA + DSIZE; return a
def alloc():
    k = st['n']; st['n'] += 1
    a = 0 if k == st['fail'] else bump(emu.x(1))
    emu.log(1, emu.x(0), emu.x(1), L(2), a); return a
S_ALLOC = emu.stub(alloc); S_DTOR = emu.stub(lambda: emu.log(2, emu.x(0)))
emu.on(0x83c61cf0, lambda: 0)
def mutex_init():
    emu.log(3, emu.x(0), L(1), L(2)); emu.uc.mem_write(emu.x(0), b'\x5a' * 0x20)
emu.on(0x83c62480, mutex_init)
emu.on(0x83c62460, lambda: emu.log(4, emu.x(0))); emu.on(0x83c62470, lambda: emu.log(5, emu.x(0)))
def gpu_memory():
    b, d = emu.x(0), emu.x(1)
    size = emu.u64(d)
    emu.log(6, b, size, emu.u64(d + 8), emu.u32(d + 0x10), emu.u32(d + 0x14), emu.u64(d + 0x18), emu.u64(d + 0x28), L(2))
    if not st['ok']: return 0
    a = (bump(size + 0x80) + 0x3f) & ~0x3f; st['mem'] = a
    emu.put(b + 8, 'QQ', a, st['pool']); emu.put(b + 0x30, 'Q', size)
    emu.log(9, a, st['pool'], size)
    if st['pool'] and st['own']: emu.put(st['pool'] + 0x100, 'Q', a)
    return 1
emu.on(0x80522050, gpu_memory)
def set_buffer():
    b, d = emu.x(0), emu.x(1)
    emu.log(7, b, emu.u64(d), emu.u32(d + 8), emu.u64(d + 0x10), emu.u64(d + 0x18), L(2), L(3))
    off = emu.u64(d)
    emu.put(b + 0x18, 'QQIIQQ', emu.u64(st['pool'] + 0x100) + off, off, emu.u32(d + 8), 0, emu.u64(d + 0x10), emu.u64(d + 0x18))
    emu.put(b + 0x48, 'HB', L(3), L(2))
emu.on(0x80521840, set_buffer)
emu.on(0x8093e230, lambda: emu.log(8, emu.x(0)))

def case(rng, out):
    emu.begin(rng)
    heap, cur = (emu.new(q(emu.vtable(v30=S_ALLOC))) for _ in range(2))
    emu.put(G(0x84c9dff0), 'Q', emu.new(q(0, cur))); emu.put(G(0x84cb4890), 'Q', emu.alloc(0x100))
    # (the memory block's class: the GOT entry is its vtable object, the functions at +0x10)
    emu.put(0x84ca9c98, 'Q', emu.vtable(v18=S_DTOR))
    if rng.random() < .85: dims = [rng.choice([1, 1, 2, 3, 4]) for _ in range(3)]
    else: dims = [rng.choice([0, -1, 1, 2]) for _ in range(3)]
    levels = rng.choice([1, 2, 3, 7]) if rng.random() < .93 else rng.choice([0, -1])
    meta = emu.rnd(0x190); struct.pack_into('<i', meta, 4, levels); struct.pack_into('<3i', meta, 0x170, *dims); meta = emu.new(meta)
    setup = emu.rnd(0x64)
    for i in range(7): struct.pack_into('<IIi', setup, 12 * i, rng.choice([0, 1, 2, 5, 9]), rng.choice([0, 1, 3, 8]), rng.choice([1, 2, 3, 5]) if rng.random() < .9 else rng.choice([0, -1]))
    struct.pack_into('<Qi', setup, 0x58, meta, rng.choice([1, 3, 8, 16]) if rng.random() < .95 else rng.choice([0, -2])); setup = emu.new(setup)
    # (a negative capacity would make the sums huge: only with a failure before the memory)
    caps = [struct.unpack('<i', emu.uc.mem_read(setup + 12 * i + 8, 4))[0] for i in range(max(levels, 0))]
    o = emu.rnd(0x3b8); o[0xc] = rng.choice([0] * 12 + [1, 3, 2])
    struct.pack_into('<II', o, 0x68, 0, 0)
    for b in (0xa8, 0x138, 0x1c8, 0x258, 0x2e8):
        struct.pack_into('<Q', o, b, emu.vtable(v28=emu.s_align)); struct.pack_into('<I', o, b + 0x88, emu.align)
    o = emu.new(o)
    pool = emu.rnd(0x118)
    h = emu.rnd(0x180)
    base = DATA
    struct.pack_into('<Q', h, 0x18, base); h = emu.new(h)
    has_heap = rng.random() < .8
    st.update(n=0, fail=rng.randrange(14) if rng.random() < .4 else -1, ok=rng.random() < .9)
    if st['ok'] and any(c < 0 for c in caps): st['ok'] = False
    struct.pack_into('<QIIQ', pool, 0x100, base, rng.choice([0, 4, 0xfffffff]), rng.getrandbits(32), h if has_heap else 0)
    st['pool'] = emu.new(pool) if rng.random() < .95 else 0
    # without a pool heap the block is the pool's only one: its storage starts where the memory is
    st['own'] = not has_heap
    arena = emu.alloc(0x40000); st['top'] = arena
    # the allocations that must not fail: the memory block's own and the layouts' (the engine does not look)
    hp = rng.choice([0, heap])
    live = max(levels, 0)
    nofail_from = 1 + live + 1 + 1 + sum(2 for c in caps if c > 0)
    if st['fail'] >= nofail_from: st['fail'] = -1
    emu.run(out, 0, 0x80c5c5a0, (o, setup, hp, cur, st['pool'], int(st['ok'])))
main(case, emu.report)
