# Runs the engine's storage_block_create 0x80c4e250 (kind 0) and its release f_83b12590 (kind 1) under unicorn with the
# buffer's parts from the image. Logged: the heap's allocations (zeroed memory) and frees, the GPU block's allocation, the
# storage's span, the pool's flush. Not logged: the GPU block's and the storage's destructors.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/bake_records/emu.py <cases.bin> [n] [seed]
import struct, sys
sys.path.insert(0, 'hr/port/tests')
from arena import *
emu = Emu(((0x80c4e250, 0x80c4e568), (0x80c4e130, 0x80c4e1cc), (0x80c4e1d0, 0x80c4e248), (0x83b12590, 0x83b12648)),
          code=((0x80c4bd70, 0x80c4bd90), (0x80ecd1f0, 0x80ecd234), (0x8090ba80, 0x8090bac4), (0x80c4e570, 0x80c4e588), (0x80c4e9e0, 0x80c4e9e8)))
imgq = lambda a: struct.unpack_from('<Q', emu.img, a - B)[0]
T_NEW, T_FREE, T_GPU, T_SPAN = 1, 2, 3, 4
VT_OWNER = 0x84c7d598   # the second vtable: buffer getter, -, first record
def alloc(size, align, fail=False):
    r = 0 if fail else emu.room
    if not fail: emu.room += (size + 15) & ~15
    assert emu.room <= emu.room_end
    emu.log(T_NEW, size, align, r); return r
emu.on(0x8005ebe0, lambda: alloc(emu.x(0), emu.x(2) & 0xffffffff))
emu.on(0x8005ea70, lambda: alloc(emu.x(1), emu.x(2) & 0xffffffff, emu.array_fails))
S_HEAP = emu.stub(lambda: alloc(emu.x(1), emu.x(2) & 0xffffffff))
def gpu():
    block, d = emu.x(0), emu.x(1)
    emu.log(T_GPU, block, emu.u64(d), emu.u64(d + 8), emu.u64(d + 0x10), emu.u64(d + 0x18), emu.u64(d + 0x28), emu.x(2) & 0xffffffff, *emu.gpu)
    emu.put(block + 8, 'QQ', *emu.gpu[:2]); emu.put(block + 0x30, 'Q', emu.gpu[2])
    emu.put(block + 0x38, 'H', emu.u32(d + 0x14) & 0xffff)
emu.on(0x80522910, gpu)
def span():
    b, s = emu.x(0), emu.x(1)
    w = (emu.u64(s), emu.u32(s + 8), emu.u64(s + 0x10), emu.u64(s + 0x18))
    emu.log(T_SPAN, b, *w, emu.x(2) & 0xffffffff)
    emu.put(b + 0x20, 'QQQQ', *w)
emu.on(0x80c4d6e0, span)
emu.on(0x80a309c0, lambda: None); emu.on(0x80b5b7a0, lambda: None)
emu.on(0x8021dea0, lambda: emu.log(T_FREE, emu.x(0)) if emu.x(0) else None)
emu.on(0x805034e0, lambda: emu.log(T_FREE, emu.x(0)))
def case(rng, out):
    emu.begin(rng)
    emu.room = emu.alloc(0x1000); emu.room_end = emu.room + 0x1000   # (made before the call, so what it makes is compared)
    heap = emu.new(q(emu.vtable(v30=S_HEAP)) + bytes(8))
    emu.put(imgq(0x84c9dff0), 'Q', heap)
    emu.array_fails = rng.random() < 0.15
    pool_heap = emu.rnd(0x180); storage = emu.alloc(0x4000, 64); struct.pack_into('<Q', pool_heap, 0x18, storage); pool_heap = emu.new(pool_heap)
    pool = emu.rnd(0x118)
    mapped = emu.alloc(0x8000, 64)
    emu.uc.mem_write(mapped, bytes(emu.rnd(0x400)))
    struct.pack_into('<QIIQ', pool, 0x100, mapped, rng.choice([0, 4, rng.getrandbits(32)]), rng.getrandbits(32), rng.choice([pool_heap, pool_heap, 0]))
    pool = emu.new(pool)
    emu.gpu = (storage + rng.choice([0, 0x40, 0x1010]), pool, rng.choice([0, 0x1f, 0x20, 0x4000, 0x4000, 0x4000, 0x4000, 0x4000]))
    m = emu.rnd(0x130)
    struct.pack_into('<QQQ', m, 0, 0, VT_OWNER, 0)
    struct.pack_into('<iIQ', m, 0x110, 0, 0, 0)
    if rng.random() < 0.25:   # (a manager that was set up)
        n = rng.choice([1, 2, 5]); objects = [rng.choice([emu.alloc(0x78), emu.alloc(0x78), 0]) for _ in range(n)]
        struct.pack_into('<iIQ', m, 0x110, n, 0, emu.new(q(*objects)))
        struct.pack_into('<Q', m, 0x10, rng.choice([emu.alloc(0xd0), 0]))
        emu.run(out, 1, 0x83b12590, [emu.new(m)]); return
    config = emu.new(struct.pack('<QQiiII', heap, rng.getrandbits(64), rng.choice([1, 2, 3, 5, 16, 0, -1, 4, 7]), rng.choice([1, 2, 3, 8, 0x10, 5, 0, -3]),
                                 rng.choice([0, 1, 2, 2, 2, 3, 0xffffffff]), 0))
    emu.run(out, 0, 0x80c4e250, [emu.new(m), config])
main(case, emu.report, 2000)
