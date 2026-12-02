# Runs three functions of the bake streaming under unicorn: kind 0 the file request 0x80841fb0, kind 1 a probe level's
# update 0x80841840, kind 2 the probe state's set-up 0x80844480.
# Stubbed (logged): the mutex, the queue's push, the handles' release, the owner's and the target's virtual functions, the
# probe request's push, the worker's wake, the heap's allocation.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/bake_stream_parts/emu.py <cases.bin> [n] [seed]
import struct, sys
sys.path.insert(0, 'hr/port/tests')
from arena import *
emu = Emu(((0x80841fb0, 0x80842304), (0x80841840, 0x80841ac0), (0x80844480, 0x80844548)))
imgq = lambda a: struct.unpack_from('<Q', emu.img, a - B)[0]
T_LOCK, T_UNLOCK, T_PUSH, T_HANDLE, T_LOAD, T_DESTROY, T_INDEX, T_SEND, T_WAKE, T_ALLOC = range(1, 11)
G_QUEUE, G_PROBES, G_HEAPS = imgq(0x84ca9c10), imgq(0x84ca0fa8), imgq(0x84c9dff0)
def logged(tag, n, result=None):
    def f():
        r = result() if result else 0
        emu.log(tag, *(emu.x(i) for i in range(n)), r); return r
    return f
emu.on(0x83c62460, logged(T_LOCK, 1)); emu.on(0x83c62470, logged(T_UNLOCK, 1))
emu.on(0x80dcbe70, logged(T_PUSH, 2, lambda: emu.rng.choice([0, 1, 1])))
emu.on(0x80c35060, logged(T_HANDLE, 1)); emu.on(0x801b4090, logged(T_LOAD, 1))
S_DESTROY, S_WAKE = emu.stub(logged(T_DESTROY, 2)), emu.stub(logged(T_WAKE, 1))
def words(a): return struct.unpack('<8I', bytes(emu.uc.mem_read(a, 32)))
def index():
    r = emu.rng.getrandbits(31); emu.log(T_INDEX, emu.x(0), *words(emu.x(1)), r); return r
S_INDEX = emu.stub(index)
emu.on(0x80842310, lambda: emu.log(T_SEND, emu.x(0), *words(emu.x(1))))
def allocate():
    r = emu.rng.choice([0, emu.spare, emu.spare]); emu.log(T_ALLOC, emu.x(0), emu.x(1) & 0xffffffff, emu.x(2) & 0xffffffff, r); return r
S_ALLOC = emu.stub(allocate)
NAMES = [b'Bake/Scene/A_G_1_2.bkres', b'Bake/Scene/A_G_1_3.bkres', b'Bake/Scene/A_G_1', b'', b'Bake/Scene/\xc3', b'x' * 140]
def string(text, size): return emu.new((text + bytes(size))[:size])
def request(rng):
    b = emu.rnd(0x150)
    struct.pack_into('<i', b, 8, rng.choice([0, 1, 2, 3, 3, 4, -1]))
    owner = lambda: rng.choice([0, emu.new(q(emu.vtable(v18=S_DESTROY)))])
    struct.pack_into('<QQQ', b, 0xa8, rng.choice([0, 0x10000200]), owner(), owner())
    name = rng.choice(NAMES)
    a = emu.new(b)
    size = rng.choice([128, 128, 12])   # (a shorter buffer cuts the name)
    if size == 128: emu.uc.mem_write(a + 0xcc, (name[:127] + bytes(128))[:128])
    emu.put(a + 0xc0, 'Qi', a + 0xcc if size == 128 else string(name, 13), size)
    ring = rng.choice([0, 4, 8]); entries = max(ring, 1)
    queue = emu.new(emu.rnd(0x78))
    emu.put(queue + 0x50, 'QiIQQQ', rng.choice([0, 1, 1]), ring, 0,
            emu.new(b''.join(q(rng.choice([a, a, 0, 0x10000300]), rng.getrandbits(40)) for _ in range(entries))), *rng.choice([(0, 0), (2, 5), (3, 11), (9, 4)]))
    path = emu.new(q(a + 0xcc if size == 128 and rng.random() < 0.1 else string(rng.choice([name, name, rng.choice(NAMES)]), 160)) + struct.pack('<iI', 160, 0))
    return a, path, queue
def grid(rng, depths=(0, 1, 2, 3)):
    g = emu.rnd(0x180); w, h, d = (rng.choice([1, 2, 3]), rng.choice([1, 2, 3]), rng.choice(depths))
    struct.pack_into('<II', g, 8, w, h); struct.pack_into('<3i', g, 0x170, w, h, d); return emu.new(g), max(w * h * d, 1)
def case(rng, out):
    emu.begin(rng)
    kind = rng.choice([0, 0, 1, 2])
    if kind == 0:
        a, path, queue = request(rng)
        emu.put(G_QUEUE, 'Q', queue)
        emu.uc.mem_write(DATA + 8, q(queue))
        emu.run(out, 0, 0x80841fb0, [a, path])
    elif kind == 1:
        g, n = grid(rng)
        target = emu.new(q(emu.vtable(v0=S_INDEX)))
        source = emu.alloc(0x100); base = rng.choice([0, 0x40])
        vt = emu.new(struct.pack('<q', base) + bytes(0x18)) + 0x20
        emu.uc.mem_write(source, bytes(emu.rnd(0x100)))
        emu.put(source + 8, 'QQQ', g, emu.new(bytes(8)), vt)
        if base: emu.put(source + 0x18 + base, 'Q', emu.u64(target))
        else:
            emu.put(vt, 'Q', S_INDEX)   # (the object itself: its first function)
        level = emu.rnd(0x28); count = rng.choice([n, n, max(n - 1, 1)])
        struct.pack_into('<IIQ', level, 0, count, 0, emu.new(struct.pack('<%di' % n, *(rng.choice([0, 1, 1, 2]) for _ in range(n)))))
        struct.pack_into('<iQ', level, 0x14, rng.choice([0, 1, 2, -1]), source)
        state = emu.rnd(0x40); struct.pack_into('<Q', state, 0x18, emu.new(struct.pack('<%di' % n, *(rng.choice([-1, 0, 1, 2, 3]) for _ in range(n)))))
        worker = emu.new(q(emu.vtable(v10=S_WAKE))); probes = emu.new(bytes(0xa8) + q(worker)); emu.put(G_PROBES, 'Q', probes)
        emu.uc.mem_write(DATA + 8, q(0, worker, source + 0x18 + base))
        emu.run(out, 1, 0x80841840, [emu.new(level), emu.new(state)])
    else:
        g, n = grid(rng, (0, 1, 2, -1)); emu.spare = emu.new(emu.rnd(0x100))
        emu.put(G_HEAPS, 'Q', 1); heap = emu.new(q(emu.vtable(v30=S_ALLOC)))
        holder = emu.new(q(g))
        emu.run(out, 2, 0x80844480, [emu.new(emu.rnd(0x40)), holder, heap])
main(case, emu.report, 4000)
