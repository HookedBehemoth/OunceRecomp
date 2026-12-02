# Runs the stream manager's load under unicorn and writes the cases for host_libs.cpp: the load of a texture f_807dc980,
# the allocation of its memory f_80adbd60 (with f_80adc110) and the largest free parts f_807d6550. The names, the notices
# and the destroying of a texture run too. Logging stubs: the locks, the heaps (f_83538d10, f_83538b70, f_807998c0,
# f_807999d0, f_807d66b0) and all virtual calls: the heaps', the file device's, the file's, the loader's, the owner's.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/terrain_stream_load/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: the region before, u32 kind, u32 arguments[5], the results (0x30 bytes), u32 log count, per entry
# u32 id, u64 argument, u64 result, u32 size, bytes, u32 size, the bytes it writes; the region after.
import random, struct, sys, zlib
from unicorn import *
from unicorn.arm64_const import *
B, D, RSIZE, STK, STUB = 0x80000000, 0x10000000, 0x26000, 0x20000000, 0x30000000
END, DEVICE = STUB + 0x800, 0x84eb0bb0
MAN, INFO, TEX, TNAME, NAMES, QITEMS, TEXT, OBJ, VT, SYS, HEAPS, HEAPOBJ, POOL, FRAMES, MEMS, OUT = (D, D + 0x8000, D + 0x8200, D + 0x9800,
    D + 0xa000, D + 0xb000, D + 0xb200, D + 0xb800, D + 0xba00, D + 0xc000, D + 0xd000, D + 0xe000, D + 0x1c000, D + 0x1d000, D + 0x22000, D + 0x25f00)
FNR = ((0x807dc980, 0x807dd650), (0x80adbd60, 0x80adc2fc), (0x807d6550, 0x807d66a8), (0x807d78e0, 0x807d7ab0), (0x807d8590, 0x807d86e4),
       (0x83ac8490, 0x83ac87c8))
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for lo, hi in FNR:
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
        elif w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
struct.pack_into('<Q', img, 0x84eb0cf8 - B, SYS)
struct.pack_into('<Q', img, DEVICE - B, VT + 0x100)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff), uc.mem_write(B, bytes(img))
for a, n in ((D, RSIZE), (STK, 0x100000), (STUB, 0x1000)): uc.mem_map(a, n)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
X = [UC_ARM64_REG_X0 + i for i in range(9)]
x = lambda i: uc.reg_read(X[i])
w = lambda i: x(i) & 0xffffffff
q = lambda a: struct.unpack('<Q', uc.mem_read(a, 8))[0]
st, hits = {}, set()
def text(p):
    b = b''
    while p and not b.endswith(b'\0'): b += bytes(uc.mem_read(p + len(b), 1))
    return b
def ret(): uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
def stub(uc, a, s, k):
    rng, r, arg, data, at, new = st['rng'], 0, x(0), b'', 0, b''
    if k in (5, 3): r, data = rng.randrange(2), struct.pack('<Q', x(1)) if k == 5 else b''
    elif k == 6: data = struct.pack('<QI', x(1), w(2) & 1)
    elif k in (7, 8):                                                                     # a heap's memory
        data = struct.pack('<QIIII', x(1), w(2), w(3), w(4), w(5))
        if k == 8: r = FRAMES + 0x400 * st['frames']; st['frames'] += 1                    # (it never fails)
        elif rng.random() < st['room']: r = MEMS + 0x200 * st['mems']; st['mems'] += 1
    elif k in (9, 10): data = struct.pack('<Q', x(1))
    elif k == 4:                                                                          # what is known of a memory
        data, at = struct.pack('<Q', x(2)), x(1)
        new = struct.pack('<QQIi', x(2), rng.choice((x(0), x(0) | 1, x(0) | 7, 0)), rng.getrandbits(32), rng.randrange(0x200))
    elif k == 16: data = struct.pack('<QI', x(1), w(2))                                   # whose it is
    elif k == 17:                                                                         # the largest free part
        data, at, new = struct.pack('<II', w(1), w(3)), x(2), struct.pack('<Q', rng.choice((0, 0x100, 0x180, 1 << 33)))
    elif k == 18:                                                                         # the file device
        arg, r, at = 1 if x(0) == DEVICE else x(0), rng.choice((1, 1, 1, 3, 0x101, 0, 2, 5, 9, 0xfd)), x(1)
        data = bytes(uc.mem_read(x(2), 0x15)) + text(q(x(2) + 8))
        new = struct.pack('<QQQQ', rng.choice((0, TEXT + 0x300, TEXT + 0x300, TEXT + 0x300)), rng.getrandbits(40), rng.choice((0, OBJ + 0x40)), rng.getrandbits(64))
    elif k == 19:                                                                         # the loader
        m = bytearray(uc.mem_read(x(1), 0x59)); m[0xc:0x10] = bytes(4)
        place = struct.unpack_from('<Q', m, 0x38)[0]
        data = bytes(m[:0x38]) + bytes(m[0x40:])
        if place: p = bytearray(uc.mem_read(place, 0x20)); p[0xc:0x10] = bytes(4); data += bytes(p)
        data += struct.pack('<QQQ', q(x(2)), x(3), x(4))
        r, at = rng.choice((1, 1, 0)), x(1) + 0x48
        new = struct.pack('<IIIIB', rng.choice((0, 8, 0x40)), rng.choice((0, 0x100, 0x180)), rng.choice((0, 8, 0xffffffc0)), rng.choice((0, 0x100, 0x180)), rng.choice((0, 1, 1, 2)))
    elif k == 20: data = bytes(uc.mem_read(x(1), 0x20))                                   # the file's end
    elif k == 21:                                                                         # an owner
        m = bytearray(uc.mem_read(x(1), 0x48)); m[12:16] = bytes(4); data = bytes(m) + struct.pack('<I', w(2))
    if at: uc.mem_write(at, new)
    st['log'].append((k, arg, r, data, new))
    if k in (3, 5, 7, 8, 18, 19): uc.reg_write(X[0], r)
    ret()
for k, a in {1: 0x83c62460, 2: 0x83c62470, 3: 0x83c61f90, 12: 0x83c61e90, 13: 0x83c61ea0, 14: 0x83c61f40, 15: 0x83c61f50, 4: 0x83538d10, 16: 0x83538b70,
             17: 0x807d66b0, 5: 0x807998c0, 6: 0x807999d0, 7: STUB + 0x10, 8: STUB + 0x14, 9: STUB + 0x18, 10: STUB + 0x1c, 18: STUB + 0x20, 19: STUB + 0x24,
             20: STUB + 0x28, 21: STUB + 0x2c}.items():
    uc.hook_add(UC_HOOK_CODE, stub, begin=a, end=a, user_data=k)
def memcpy(uc, a, s, u):
    if x(2): uc.mem_write(x(0), bytes(uc.mem_read(x(1), x(2))))
    ret()
def memset(uc, a, s, u):
    if x(2): uc.mem_write(x(0), bytes([x(1) & 255]) * x(2))
    ret()
for a, f in ((0x83c62370, memcpy), (0x83c62360, memset)): uc.hook_add(UC_HOOK_CODE, f, begin=a, end=a)
for lo, hi in FNR: uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, u: hits.add(a), begin=lo, end=hi - 4)
crc = lambda b: zlib.crc32(b) & 0xffffffff
CAND = [b'tex1', b'host:/a', b'', b'a/b', b'tex%d' % next(k for k in range(2, 9999) if crc(b'tex%d' % k) & 255 == crc(b'tex1') & 255), b'else']

def main():
    n, rng = int(sys.argv[2]), random.Random(int(sys.argv[3]))
    st['rng'] = rng
    out = open(sys.argv[1], 'wb'); out.write(struct.pack('<I', n))
    for i in range(n):
        m = bytearray(RSIZE)
        def put(f, a, *v): struct.pack_into('<' + f, m, a - D, *v)
        def ring(head, off, items):
            ns = [head] + [a + off for a in items]
            for k, a in enumerate(ns): put('QQ', a, ns[k - 1], ns[(k + 1) % len(ns)])
            put('Ii', head + 0x10, len(items), off)
        for a in (FRAMES, MEMS): m[a - D:a - D + 0x3000] = rng.randbytes(0x3000)
        # the objects: a loader, owners, devices, a file's owner; the heaps
        put('Q', OBJ, VT + 0x120), put('Q', OBJ + 0x20, VT + 0x100), put('Q', OBJ + 0x40, VT + 0x140), put('Q', OBJ + 0x60, VT + 0x160)
        put('Q', VT + 0x110, STUB + 0x20), put('Q', VT + 0x120, STUB + 0x24), put('Q', VT + 0x140, STUB + 0x28), put('Q', VT + 0x160, STUB + 0x2c)
        put('QQ', VT + 0x40, STUB + 0x10, STUB + 0x18), put('QQ', VT + 0x80 + 0x38, STUB + 0x14, STUB + 0x1c)
        groups = [HEAPS + 0x400 * g for g in range(rng.choice((0, 1, 2, 2, 3)))]
        for g in range(3):
            a = HEAPS + 0x400 * g
            for h, k in ((0, 0x2a0), (1, 0x2a8), (2, 0x2b0)):
                o = HEAPOBJ + 0x2000 * (2 * g + min(h, 1)) + (0x20 if h == 2 else 0)          # (the memories' heaps overlap but for their fields)
                put('Q', o, VT + 0x80 if h == 0 else VT), put('Q', a + k, o)
                if h: put('Q', o + 0x1ee8, rng.getrandbits(40))
            put('Q', a, rng.choice((MEMS, 0x7fff00001000, MEMS + 0x100))), put('B', a + 0x290, rng.choice((0, 1, 2, 3)))
            put('QQQ', a + 0x130, rng.getrandbits(64), rng.getrandbits(40), rng.choice((0, POOL, POOL + 0x200, POOL + 0x200)))
        put('I', POOL + 0x10c, rng.getrandbits(32)), put('I', POOL + 0x30c, rng.getrandbits(32)), put('Q', POOL + 0x310, POOL + 0x400), put('Q', POOL + 0x418, rng.getrandbits(40))
        ring(MAN + 0x18, 0x2c8, groups)
        # the manager
        for j in range(256):
            for base, off in ((0xd0, 0x68), (0x18d0, 0x1c0), (0x61a8, 0)): ring(MAN + base + 0x18 * j, off, [])
        for j in range(20): put('Q', NAMES + 0xb8 * j, NAMES + 0xb8 * (j + 1))
        put('Q', MAN + 0x6198, NAMES), put('I', MAN + 0x7a48, rng.choice((0, 0, 0, 3))), put('QQ', MAN + 0x7a50, rng.getrandbits(63), rng.getrandbits(63))
        put('Q', MAN + 0x7ba0, rng.choice((0, OBJ + 0x20))), put('I', SYS + 0xaa8, rng.choice((0, 0, 0, 1, 2, 2, 3))), put('Q', SYS + 0x1d0, rng.getrandbits(64))
        pooled = rng.random() < 0.3
        if pooled: put('QQ', MAN + 0x79a8, TEXT + 0x40, TEXT + 0x80)
        for j, c in enumerate(CAND): put('40s', TEXT + 0x40 * j, c)
        # the textures: those in use, the released ones
        present, released = [], []
        for j in range(rng.choice((0, 3, 5))):
            a, name = TEX + 0x200 * j, rng.choice(CAND[:5])
            put('40s', TNAME + 0x40 * j, name), put('IQ', a + 4, crc(name), TEXT + 0x40 if pooled and rng.random() < 0.5 and name == CAND[1] else TNAME + 0x40 * j)
            put('IBBBB', a + 0x10, rng.choice((1, 2, 3)), rng.getrandbits(8), rng.getrandbits(8), rng.getrandbits(8), 9)
            put('QQQ', a + 0x18, HEAPS, rng.choice((0, HEAPS, HEAPS + 0x400)), rng.choice((0, HEAPS + 0x400, HEAPS)))
            for k in (0, 1):
                if q_(m, a + 0x20 + 8 * k) and rng.random() < 0.8: put('QQIi', a + 0x30 + 0x18 * k, 0x5000, rng.choice((0, HEAPOBJ)) | rng.randrange(8), rng.getrandbits(32), 0x10)
            put('HH', a + 0x64, 8, rng.choice((0, 0x20)))
            for k in range(5): put('Q', a + 0xa8 + 8 * k, OBJ)
            put('Q', a + 0xa0, a + 0x118), put('Q', a + 0xd0, rng.choice((0, OBJ + 0x60)))
            (present if rng.random() < 0.3 else released).append(a)
        low = lambda a: m[a + 4 - D]
        for a in present: ring(MAN + 0xd0 + 0x18 * low(a), 0x68, [b for b in present if low(b) == low(a)])
        for a in released: ring(MAN + 0x18d0 + 0x18 * low(a), 0x1c0, [b for b in released if low(b) == low(a)])
        ring(MAN + 0x30d0, 0x1d0, released)
        queue = sorted(present, key=lambda a: (struct.unpack_from('<I', m, a + 0x10 - D)[0], -a))
        for k, a in enumerate(queue): put('Q', QITEMS + 8 * k, a)
        put('Qii', MAN + 0x3100, QITEMS, rng.choice((len(queue), 16, 16)), len(queue))
        # the job
        j = rng.randrange(6)
        sizes = rng.choice(((0, 0), (0, 0), (0x100, 0x180), (0x100, 0x180), (0x180, 0), (0, 0x100)))
        put('HxxIQQIIIHH', INFO, rng.getrandbits(16), crc(CAND[j]), TEXT + 0x40 * j, rng.choice((0, 0, TEXT + 0x40 * rng.randrange(6))), 0x54657261, rng.choice((1, 2, 3)), 0,
            rng.choice((8, 16, 64)), rng.choice((0, 0x30, 0x80)))
        put('IIII', INFO + 0x28, rng.choice((8, 0x40, 0xfffffff0)), sizes[0], rng.choice((8, 0xffffffc0)), sizes[1]), put('IIQQ', INFO + 0x38, 1, 2, 3, 4)
        for k in range(6): put('Q', INFO + 0x50 + 8 * k, OBJ if k == 0 else rng.choice((0, OBJ + 0x60)))
        m[INFO + 0x80 - D:INFO + 0xc0 - D] = rng.randbytes(0x40)
        st['room'], st['frames'], st['mems'] = rng.choice((1, 1, 0.5, 0.1)), 0, 0
        uc.mem_write(D, bytes(m))
        out.write(bytes(m))
        kind = rng.choice((0, 0, 0, 0, 1, 2))
        args = [rng.choice((0, 0x138, 0x200)), rng.choice((0, 0x100)), rng.choice((8, 0xffffffc0)), rng.choice((0, 0x100)), rng.choice((8, 0xfffffff0))]
        st['log'] = []
        for r, v in zip(X, ((MAN, INFO), (MAN, OUT, OUT + 8), (MAN, *args))[kind]): uc.reg_write(r, v)
        uc.reg_write(X[8], OUT)                                                           # (where an allocation's result goes)
        uc.reg_write(UC_ARM64_REG_SP, STK + 0xf0000), uc.reg_write(UC_ARM64_REG_X30, END)
        uc.ctl_flush_tb()
        try: uc.emu_start((0x807dc980, 0x807d6550, 0x80adbd60)[kind], END)
        except UcError as e: print('case', i, 'kind', kind, e, 'pc %x lr %x' % (uc.reg_read(UC_ARM64_REG_PC), uc.reg_read(UC_ARM64_REG_X30)), file=sys.stderr); raise
        assert uc.reg_read(UC_ARM64_REG_PC) == END
        res = struct.pack('<Q', w(0)) + bytes(0x28) if kind == 0 else bytes(uc.mem_read(OUT, 0x10 if kind == 1 else 0x30)).ljust(0x30, b'\0')
        uc.mem_write(OUT, bytes(0x30))
        out.write(struct.pack('<6I', kind, *args) + res + struct.pack('<I', len(st['log'])))
        for e, a, r, b, c in st['log']: out.write(struct.pack('<IQQI', e, a, r, len(b)) + b + struct.pack('<I', len(c)) + c)
        out.write(bytes(uc.mem_read(D, RSIZE)))
    print('coverage: %d / %d' % (len(hits), sum(h - l for l, h in FNR) // 4), file=sys.stderr)
def q_(m, a): return struct.unpack_from('<Q', m, a - D)[0]
main()
