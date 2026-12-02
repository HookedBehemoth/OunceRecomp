# Runs the engine's channel set-up under unicorn on random and edge inputs, and writes each case with the engine's results
# for host_libs.cpp (libs' vfx_Channel). Kind 0: f_812ef8c0 (the channel table, with its sort), then f_812efb80 (the
# records: the states' sizes, the states, the constants' values, the list of animated values). Kind 1: f_812ef780 (the size
# alone). Kind 2: f_812c6510 (the largest whole number). Kind 3: cityhash64 (a channel name's hash).
# Kind 4: f_812ef8c0 alone, with up to 500 channels (a real emitter has some hundred).
# Only the channel kinds and curve inputs that the game's effect files use are made.
# Logging stubs with random results: the outer allocator, the value finds, the curve function's search. No-operations: the
# allocation traces. memset is Python's. The image's PAC instructions are patched to nop / ret.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/vfx_channels/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 kind, u32 log entries (u32 count, u32 words), the region before and after (SIZE bytes each),
# u64 results[2].
import random, struct, sys
import numpy as np
from unicorn import *
from unicorn.arm64_const import *

B, DATA, SIZE, STUB, VT, STK, END = 0x80000000, 0x10000000, 0x10000, 0x20000000, 0x21000000, 0x400000, 0x500000
TABLE, RECORDS, SIZES, MAXINT, HASH, MEMSET = 0x812ef8c0, 0x812efb80, 0x812ef780, 0x812c6510, 0x80882590, 0x83c62360
HEAP = 0x6000
img = np.frombuffer(open('work/re/oot/export/image.bin', 'rb').read(), dtype='<u4').copy()
img[(img == 0xd503237f) | (img == 0xd50323ff)] = 0xd503201f
img[img == 0xd65f0fff] = 0xd65f03c0
img[(MEMSET - B) // 4] = 0xd65f03c0
img = bytearray(img.tobytes())
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff); uc.mem_write(B, bytes(img))
for a, n in ((DATA, SIZE), (STUB, 0x1000), (VT, 0x1000), (STK, 0x20000), (END, 0x1000)): uc.mem_map(a, n)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
for k in range(3): uc.mem_write(VT + 0x400 * k, b''.join(struct.pack('<Q', STUB + 0x400 * k + 4 * i) for i in range(0x40)))
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
# the local allocator's own traces (slots +0x48 and +0x50 of its vtable): its class is the engine's
LOCAL = struct.unpack('<Q', uc.mem_read(0x84cad730, 8))[0] + 0x10
for slot in (0x48, 0x50):
    f = struct.unpack('<Q', uc.mem_read(LOCAL + slot, 8))[0]
    uc.mem_write(f, struct.pack('<I', 0xd65f03c0))
X = [UC_ARM64_REG_X0 + i for i in range(29)]
R, W = uc.reg_read, uc.reg_write
st = {}
cov = set()
RANGES = ((TABLE, TABLE + 167 * 4), (RECORDS, RECORDS + 252 * 4), (0x81337e80, 0x81337e80 + 1207 * 4), (0x812ef2a0, 0x812ef2a0 + 307 * 4),
          (SIZES, SIZES + 77 * 4), (0x812f2f40, 0x812f2f40 + 1261 * 4), (0x8135ac20, 0x8135ac20 + 115 * 4), (HASH, HASH + 172 * 4),
          (MAXINT, MAXINT + 28 * 4), (0x812c6030, 0x812c6030 + 112 * 4))
def on_block(u, a, size, d):
    for lo, hi in RANGES:
        if lo <= a < hi: cov.update(range(a, a + size, 4))
uc.hook_add(UC_HOOK_BLOCK, on_block)
def text(p, n):
    h = n
    for c in bytes(uc.mem_read(p, n)): h = (h * 31 + c) & 0xffffffff
    return h
def on_stub(u, a, s, d):
    k, slot = (a - STUB) // 0x400, (a - STUB) % 0x400 // 4 * 8
    x = [R(r) for r in X[:5]]; rng = st['rng']
    if k == 0:
        if slot == 0x18:
            p = (st['heap'] + x[2] - 1) & -x[2]
            if rng.random() < 0.03 or p + x[1] > DATA + SIZE: p = 0
            else: st['heap'] = p + x[1]
            st['log'].append([0, x[1], x[2], p]); W(X[0], p)
        else: W(X[0], 0)
    elif k == 1:
        e = [1, slot, x[1] & 0xffffffff, text(x[2], x[3])]
        r = rng.choice([0, 0, 0, 1, 2, 3])
        if slot == 0x18:
            v = [rng.getrandbits(32), 0] if r == 0 else [0, 0]
            if r == 0: uc.mem_write(x[1], struct.pack('<Q', v[0]))
        else:
            assert slot in (0x88, 0xb0), hex(slot)
            v = [rng.getrandbits(32), rng.getrandbits(32)]
            if r == 0: uc.mem_write(x[1], struct.pack('<QQ', v[0], v[1])); uc.mem_write(x[1] + 0x10, b'\x05'); uc.mem_write(x[1] + 0x14, struct.pack('<I', 7))
        st['log'].append(e + v + [r]); W(X[0], r)
    else:
        assert slot == 0x18
        v = rng.getrandbits(32)
        st['log'].append([2, x[1] & 0xffffffff, x[1] >> 32, x[2] & 0xffffffff, v]); W(X[0], v)
uc.hook_add(UC_HOOK_CODE, on_stub, begin=STUB, end=STUB + 0xfff)
def on_memset(u, a, s, d):
    if R(X[2]): uc.mem_write(R(X[0]), bytes([R(X[1]) & 0xff]) * R(X[2]))
uc.hook_add(UC_HOOK_CODE, on_memset, begin=MEMSET, end=MEMSET)
def run(pc, *args):
    for r in X: W(r, 0)
    for i, v in enumerate(args[:8]): W(X[i], v)
    sp = STK + 0x18000
    uc.mem_write(sp, b''.join(struct.pack('<Q', v) for v in args[8:]) or b'\0' * 8)
    W(UC_ARM64_REG_SP, sp); W(UC_ARM64_REG_X30, END)
    uc.emu_start(pc, END, count=2000000)
    assert R(UC_ARM64_REG_PC) == END, hex(R(UC_ARM64_REG_PC))
    return R(X[0])
NUM = [0.0, 1.0, -2.5, 0.1]
def f(rng): return rng.choice(NUM + [rng.uniform(-100, 100)])
# (the file's value type, the first kind, how many): constants
CONST = ((0, 0, 3), (1, 3, 10), (2, 13, 22), (3, 40, 1), (6, 47, 2), (7, 49, 1), (3, 50, 1))
CURVES = ((0, 69, (3, 5, 8)), (1, 75, (3, 5, 8)), (2, 80, (6,)), (2, 81, (3, 5, 8)), (6, 108, (3, 5, 8)))
VSIZE = {0: 4, 1: 8, 2: 12, 3: 16, 6: 4, 7: 1}
def make_desc(rng, d, o, keys, ident, offset):
    """a channel description at o; returns the next offset in the record"""
    if rng.random() < 0.6:
        t, first, n = rng.choice(CONST); kind = first + rng.randrange(n)
        table = kind == 2 or 7 <= kind <= 9 or 21 <= kind <= 27
        arg = rng.randrange(171) if table else rng.choice([0, 1, 0xffff, 0x8000, 0x7fff, rng.getrandbits(16)])
        const = 1 if rng.random() < 0.9 else 0
        for i in range(4): struct.pack_into('<f', d, o + 0x10 + 4 * i, f(rng))
        if t == 6: struct.pack_into('<I', d, o + 0x10, rng.getrandbits(32))
    else:
        t, kind, inputs = rng.choice(CURVES)
        arg = rng.choice(inputs) if rng.random() < 0.95 or kind == 80 else rng.choice([0, 4, 7, 9])
        const = 1 if rng.random() < 0.05 else 0
        n = rng.choice([2, 3, 4, 31, 32, rng.randrange(2, 33)]) if rng.random() < 0.95 else rng.choice([0, 1, 33, 1000, -1])
        struct.pack_into('<QQii', d, o + 0x10, rng.getrandbits(64), DATA + keys, n, rng.randrange(64))
        for i in range(8): struct.pack_into('<I', d, o + 0x28 + 4 * i, rng.getrandbits(32))
        at = {69: 0x30, 108: 0x30, 75: 0x38, 81: 0x40}.get(kind)
        if at: struct.pack_into('<fBB', d, o + at, f(rng), rng.choice([0, 1, 1, 2]), rng.randrange(2))
        for i in range(0x80): struct.pack_into('<f', d, keys + 4 * i, f(rng))
        if t == 2 and kind == 81 or t == 6: struct.pack_into('<I', d, keys, rng.getrandbits(32))
    size = VSIZE[t]
    if rng.random() < 0.3: offset += rng.choice([4, 8])
    offset = (offset + min(size, 4) - 1) & -min(size, 4)
    # the type of a value that nothing copies may be any
    if kind >= 69 and rng.random() < 0.1: t = rng.choice([4, 8, 31])
    flags = rng.getrandbits(2) | t << 2 | offset << 7 | rng.getrandbits(5) << 27
    struct.pack_into('<QII', d, o, ident, flags, kind | const << 10 | rng.getrandbits(1) << 11 | (arg & 0xffff) << 13 | rng.getrandbits(3) << 29)
    return offset + size
def make(rng, layout_count):
    d = bytearray(rng.randbytes(SIZE))
    Q = lambda o, v: struct.pack_into('<Q', d, o, v)
    I = lambda o, v: struct.pack_into('<i', d, o, v)
    d[0:0x90] = bytes(0x90)
    for i, v in ((0x80, rng.choice([0, 1])), (0x20, rng.getrandbits(32)), (0x24, rng.getrandbits(32))): Q(i, v) if i == 0x80 else struct.pack_into('<I', d, i, v)
    d[0x50] = rng.choice([0, 0, 1]); Q(0x40, DATA)
    for k, o in enumerate((0x100, 0x140, 0x180)): Q(o, VT + 0x400 * k)
    Q(0x200, DATA + 0x800); I(0x208, layout_count); I(0x20c, 8)
    offset, ids = 0, []
    for i in range(layout_count):
        ident = rng.getrandbits(64) if rng.random() < 0.6 else rng.choice([0, 1, 5] + ids)
        ids.append(ident)
        Q(0x800 + 8 * i, DATA + 0x1000 + 0x60 * i)
        offset = make_desc(rng, d, 0x1000 + 0x60 * i, 0x2000 + 0x200 * i, ident, offset)
        struct.pack_into('<H', d, 0x900 + 2 * i, rng.randrange(layout_count))
    return d, offset
def make_table(rng):
    d = bytearray(rng.randbytes(SIZE)); d[0:0x90] = bytes(0x90)
    count = rng.choice([32, 33, 100, 128, 129, 500, rng.randrange(1, 500)])
    struct.pack_into('<Q', d, 0x100, VT); struct.pack_into('<QII', d, 0x200, DATA + 0x1000, count, 8)
    order = rng.choice(['random', 'up', 'down', 'near'])
    ids = [rng.getrandbits(64) for _ in range(count)]
    if order != 'random': ids.sort(reverse=order == 'down')
    if order == 'near' and count > 3:
        for _ in range(3): i, j = rng.randrange(count), rng.randrange(count); ids[i], ids[j] = ids[j], ids[i]
    for i in range(count):
        if rng.random() < 0.02: ids[i] = rng.choice([0] + ids)
        struct.pack_into('<Q', d, 0x1000 + 8 * i, DATA + 0x2000 + 0x10 * i); struct.pack_into('<Q', d, 0x2000 + 0x10 * i, ids[i])
    return d
n = int(sys.argv[2]) if len(sys.argv) > 2 else 4000
rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
st['rng'] = rng
with open(sys.argv[1], 'wb') as out:
    out.write(struct.pack('<I', n))
    for k in range(n):
        kind = rng.choice([0, 0, 0, 1, 2, 3, 4]); st['log'] = []; st['heap'] = DATA + HEAP
        res = [0, 0]
        count = rng.choice([0, 1, 2, 3, 30, 31, 25, rng.randrange(32)])
        d, size = make(rng, count if kind < 2 else 1) if kind != 4 else (make_table(rng), 0)
        if kind == 2:
            want = rng.choice([47, 48, 108]); w = struct.unpack_from('<I', d, 0x100c)[0]
            struct.pack_into('<I', d, 0x100c, w & ~0x3ff | want)
            struct.pack_into('<Q', d, 0x320, DATA + 0x1000)     # the channel value's description
        if kind == 3: length = rng.choice([0, 1, 3, 4, 7, 8, 16, 17, 32, 33, 64, 65, 96, 97, 128, 129, 192, 256, 257, rng.randrange(500)]); struct.pack_into('<I', d, 0x210, length)
        if kind == 0:
            stride = (size + 15) & ~15; records = rng.choice([1, 1, 0, 2, 5]); struct.pack_into('<QIi', d, 0x210, stride, rng.choice([stride, 0x300]), records)
        uc.mem_write(DATA, bytes(d))
        if kind == 0:
            bytesize = struct.unpack_from('<I', d, 0x218)[0]
            res[0] = run(TABLE, DATA, DATA + 0x100, DATA + 0x200, DATA + 0x240, 8) & 0xff
            if res[0]: res[1] = run(RECORDS, DATA, DATA + 0x100, DATA + 0x300, bytesize, DATA + 0x200, stride, DATA + 0x140, DATA + 0x180, 0, 0, records, DATA + 0x240, 8) & 0xff
        elif kind == 1:
            struct.pack_into('<Qi', d, 0x210, DATA + 0x900, count); uc.mem_write(DATA, bytes(d))
            res = [run(SIZES, DATA + 0x200, DATA + 0x210), R(X[1])]
        elif kind == 2:
            run(MAXINT, DATA + 0x300, DATA + 0x380); res[0] = struct.unpack('<I', uc.mem_read(DATA + 0x384, 4))[0]
        elif kind == 4: res[0] = run(TABLE, DATA, DATA + 0x100, DATA + 0x200, DATA + 0x240, 8) & 0xff
        else: res[0] = run(HASH, DATA + 0x2000, length)
        after = bytes(uc.mem_read(DATA, SIZE))
        out.write(struct.pack('<II', kind, len(st['log'])))
        for e in st['log']: out.write(struct.pack('<I%dI' % len(e), len(e), *e))
        out.write(bytes(d) + after + struct.pack('<2Q', *[v & 0xffffffffffffffff for v in res]))
total = sum((hi - lo) // 4 for lo, hi in RANGES)
print('coverage: %d / %d' % (len(cov), total), file=sys.stderr)
for lo, hi in RANGES: print('unreached: %x %d of %d' % (lo, sum(1 for a in range(lo, hi, 4) if a not in cov), (hi - lo) // 4), file=sys.stderr)
