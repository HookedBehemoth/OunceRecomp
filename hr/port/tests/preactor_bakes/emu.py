# The pre-actors' baked lighting 0x83b0ea10 (a placement's update) and 0x83b0ef50 (the frame's end) under unicorn, with the
# bake words from the image (bake_words tests them); the bind, its check and the key are stubs (bake_bind tests them).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/preactor_bakes/emu.py <cases.bin> [n] [seed]
import sys, struct
sys.path.insert(0, 'hr/port/tests')
from arena import *

UPDATE, END, BEGIN, BEGIN_END = 0x83b0ea10, 0x83b0ef50, 0x83b0b5f8, 0x83b0b640   # (BEGIN: in 0x83b0a9e0)
emu = Emu(((UPDATE, UPDATE + 334 * 4), (END, END + 168 * 4), (BEGIN, BEGIN_END)), code=((0x83b0dcd0, 0x83b0e448),))
emu.on(0x83c62460, lambda: emu.log(1, emu.x(0)))
emu.on(0x83c62470, lambda: emu.log(2, emu.x(0)))
def bind():
    v = int(emu.rng.random() < .7)
    if v: emu.put(emu.x(1), 'Q', emu.data)
    emu.log(3, emu.x(0), emu.x(1), v); return v
def check():
    v = int(emu.rng.random() < .5); emu.log(4, emu.x(0), emu.x(1), v); return v
emu.on(0x80431560, bind); emu.on(0x80430d00, check)
def key():
    g, c = emu.rng.choice((0, 77, 2 ** 40 + 5, 2 ** 63)), emu.rng.choice((0, 9, 9, 9))
    emu.put(emu.uc.reg_read(UC_ARM64_REG_X8), 'QI', g, c); emu.log(5, emu.x(0), emu.x(1) & 0xffffffff, g, c)
emu.on(0x805d2520, key)
S_REMOVE = emu.stub(lambda: emu.log(6, emu.x(0)))
def allocate():
    v = emu.rng.choice((0, 3, 4, 5)); emu.log(7, emu.x(0), v); return v
def position(): emu.log(8, emu.x(0), emu.x(1) & 0xffffffff, *(emu.u32(emu.x(2) + 4 * i) for i in range(3)))
S_ALLOCATE, S_POSITION = emu.stub(allocate), emu.stub(position)
S_FREE = emu.stub(lambda: emu.log(9, emu.x(0), emu.x(1) & 0xffffffff))
def accept():
    v = int(emu.rng.random() < .8); emu.log(10, emu.x(0), emu.x(1), v); return v
S_ACCEPT = emu.stub(accept)
emu.on(BEGIN_END, lambda: emu.uc.reg_write(UC_ARM64_REG_LR, STOP))
CHAIN = 0x10180000   # (above a case's objects, zeroed by begin)

def case(rng, out):
    emu.begin(rng)
    row, rows = rng.randrange(8), rng.choice((0x40, 0x90))
    tab = CHAIN + 0x400
    emu.put(CHAIN, 'Q', CHAIN + 0x200); emu.put(CHAIN + 0x2a0, 'Q', CHAIN + 0x300)
    emu.put(CHAIN + 0x300, 'Q', tab); emu.put(tab + 14 * 12 + 4, 'I', rows)
    emu.put(0x84cb5a08, 'Q', CHAIN)
    emu.data = emu.new(q(emu.vtable(v60=S_REMOVE)) + bytes(8))
    emu.put(DATA + 0x20, 'Q', emu.data)
    points = emu.new(q(emu.vtable(v10=S_ALLOCATE, v18=S_POSITION, v20=S_FREE)))
    system = bytearray(0x2b0)
    struct.pack_into('<i', system, 0x120, row)
    system[0x288] = rng.choice((1, 1, 1, 0, 2))
    both = emu.new(q(emu.vtable(v10=S_ALLOCATE, v18=S_POSITION, v20=S_FREE)))
    struct.pack_into('<QQ', system, 0x2a0, rng.choice((0, points)), both)
    system = emu.new(system)
    emu.put(CHAIN + 0x600, 'Q', system); emu.put(0x84ca75f0, 'Q', CHAIN + 0x600)
    flag = rng.randrange(2); emu.put(0x84eb1958, 'I', flag)

    def entry(live):
        e = emu.rnd(0x40)
        struct.pack_into('<Q', e, 0, emu.data if live else 0)
        return bytes(e)
    n, cap = rng.randrange(6), rng.choice((2, 6, 6, 8))
    n = min(n, cap)
    infos = []
    for _ in range(2):
        box = bytearray(0xd8)
        struct.pack_into('<6f', box, 0xbc, *(rng.uniform(-20, 20) for _ in range(6)))
        info = bytearray(0xd0); struct.pack_into('<Q', info, 0xc8, emu.new(box) if rng.random() < .8 else 0)
        infos.append(emu.new(info))
    def slot():
        s = emu.rnd(0xf0)
        struct.pack_into('<3f9f', s, 0x18, *(rng.uniform(-900, 900) for _ in range(3)), *(rng.uniform(-1, 1) for _ in range(9)))
        struct.pack_into('<Q', s, 0x58, rng.choice(infos))
        struct.pack_into('<QQ', s, 0x70, emu.new(emu.rnd(0x20)), emu.new(emu.rnd(0x20)))
        struct.pack_into('<H', s, 0x96, rng.choice((0xffff, rng.randrange(8))))
        struct.pack_into('<I', s, 0x98, rng.getrandbits(32) & ~(1 << 28) | int(rng.random() < .8) << 28)
        return emu.new(s)
    serial = rng.choice((5, 0xffffffff, 1000))
    slots = [slot() for _ in range(n)]
    entries = [emu.new(entry(rng.random() < .8)) if rng.random() < .6 else 0 for _ in range(n)]
    serials = [serial if rng.random() < .5 else serial - 1 & 0xffffffff for _ in range(n)]
    lights = [rng.choice((0, 0, 2, 7)) for _ in range(n)]
    for i, s in enumerate(slots):
        if rng.random() < .9: emu.put(s + 0x96, 'H', i)
    # (the places past the count hold leftovers)
    fill = lambda v, f: emu.new(struct.pack('<%d%s' % (cap, f), *(v + [0x1234] * (cap - len(v)))))
    npool = rng.randrange(4)
    pool = emu.new(b''.join(struct.pack('<i', i + 1 if i + 1 < npool else -1) + bytes(emu.rnd(0x3c)) for i in range(max(npool, 1))))
    a = bytearray(emu.rnd(0xd8))
    spare = emu.new(entry(rng.random() < .5)) if rng.random() < .4 else 0
    struct.pack_into('<QIIBBBB', a, 0, spare, rng.getrandbits(32), serial, 1, rng.choice((1, 1, 1, 1, 0)), rng.choice((1, 1, 1, 1, 0)), 0)
    struct.pack_into('<II', a, 0x58, n, cap)
    for o, p in ((0x60, fill(slots, 'Q')), (0x70, fill(entries, 'Q')), (0x80, fill(serials, 'I')), (0x90, fill(lights, 'I'))):
        struct.pack_into('<iIQ', a, o, cap, 0, p)
    struct.pack_into('<QII', a, 0xa0, pool, 0 if npool else 0xffffffff, rng.getrandbits(31))
    for o in (0xb0, 0xc0):
        k = rng.randrange(4); m = rng.choice((k, k + 1, k + 8, k + 8))
        struct.pack_into('<iiQ', a, o, k, m, emu.new(bytes(8 * (m + 1))))
    struct.pack_into('<Q', a, 0xd0, emu.vtable(v0=S_ACCEPT))
    a = emu.new(a)
    if rng.random() < .15:
        owner, flags = emu.alloc(0x1f0), rng.getrandbits(32)
        emu.put(a + 0x10, 'B', rng.choice((0, 1, 2, 3)))
        emu.put(owner + 0x118, 'I', flags); emu.put(owner + 0x1e0, 'Q', a); emu.put(0x84eb1950, 'Q', owner)
        emu.uc.reg_write(UC_ARM64_REG_X9, 1)
        emu.run(out, 2, BEGIN, (a, flags))
        return
    if rng.random() < .4:
        emu.run(out, 1, END, (a, system, row, rows, flag))
        return
    blk = emu.block(0x200)
    b = emu.new(blk); emu.put(b + 0x18, 'Q', emu.alloc(0x10000, 64))
    inst = emu.rnd(0x98)
    copies = rng.choice((1, 2, 2, 3))
    struct.pack_into('<Q', inst, 0x10, b)
    struct.pack_into('<H', inst, 0x84, rng.randint(0, 7))
    struct.pack_into('<H', inst, 0x88, rng.getrandbits(12) << 4 | copies << 2 | rng.randrange(copies))
    z = lambda v: v if rng.random() < .97 else 0
    which = rng.choice(slots + [slot()])
    emu.put(DATA + 0x10, 'QII', system, flag, rows)
    emu.run(out, 0, UPDATE, (a, rng.choice((0, 1, 2)), z(which), z(emu.new(inst)), z(emu.new(bytes(8)))))

main(case, emu.report, 4000)
