# Runs the stream manager's jobs under unicorn and writes the cases for host_libs.cpp: cancel f_807db1e0, post f_83ac7130,
# drop f_83ac7d40, destroy f_83ac8550 and the terrain's load 0x83ac75e0 (with their helpers: the names, the job queue,
# the notices), up to 29 steps on one manager; then the retiring of a texture f_807d6ca0. Between them the clock and the waiting jobs' flags change. Logging stubs: the locks,
# the load of a file f_807dc980, the memory blocks' locks and all virtual calls.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/terrain_stream_jobs/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: the region before, u32 steps, per step u32 kind, 3 x u64 arguments, u64 x0, u64 x1, u32 log
# count, per entry u32 id, u64 argument, u64 result, u32 size, bytes; the region after.
import random, struct, sys, zlib
from unicorn import *
from unicorn.arm64_const import *
B, D, RSIZE, STK, STUB = 0x80000000, 0x10000000, 0x16000, 0x20000000, 0x30000000
END = STUB + 0x800
MAN, SCENE, NODE, RP, RES, DESC, DPTR, KIND = (D, D + 0x8000, D + 0xb800, D + 0xb880, D + 0xb900, D + 0xbc00, D + 0xc000, D + 0xc040)
TEX, TNAME, JOBS, NAMES, QITEMS, REQ, DROP, OBJ, SYS, HEAPS, VT, TEXT = (D + 0xc800, D + 0xd800, D + 0xe000, D + 0xf000, D + 0x11c00, D + 0x11d00,
    D + 0x11e00, D + 0x11f00, D + 0x12100, D + 0x12c00, D + 0x13000, D + 0x13400)
FNS = (0x807db1e0, 0x83ac7130, 0x83ac7d40, 0x83ac8550, 0x83ac75e0, 0, 0x807d6ca0)
FNR = ((0x807db1e0, 0x807db49c), (0x83ac7130, 0x83ac75e0), (0x83ac7d40, 0x83ac7e28), (0x83ac8550, 0x83ac87c8), (0x83ac75e0, 0x83ac7a48),
       (0x807d7740, 0x807d7ab0), (0x807d8590, 0x807d86e4), (0x807d7630, 0x807d7734), (0x83ac6ea0, 0x83ac6f4c), (0x807d82d0, 0x807d8590),
       (0x83ac7e30, 0x83ac8078), (0x807d72b0, 0x807d7630), (0x807d7bf0, 0x807d8040), (0x807d6b50, 0x807d6c9c), (0x807d8040, 0x807d82d0), (0x807d69e0, 0x807d6ac4), (0x807d6ca0, 0x807d72b0), (0x807d7ab0, 0x807d7be4))
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for lo, hi in FNR + ((0x808fc760, 0x808fce50), (0x83ac7a50, 0x83ac7d40), (0x83a6a520, 0x83a6a5a0)):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
        elif w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
struct.pack_into('<Q', img, 0x84eb0cf8 - B, SYS)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff), uc.mem_write(B, bytes(img))
for a, n in ((D, RSIZE), (STK, 0x100000), (STUB, 0x1000)): uc.mem_map(a, n)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
X = [UC_ARM64_REG_X0 + i for i in range(8)]
x = lambda i: uc.reg_read(X[i])
st, hits = {}, set()
def text(p):
    b = b''
    while p and not b.endswith(b'\0'): b += bytes(uc.mem_read(p + len(b), 1))
    return b
def ret(): uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
def there():                               # the textures that are in use
    return [TEX + 0x200 * j for j in range(8) if any(uc.mem_read(TEX + 0x200 * j + 0x68, 16))]
def notice(p):
    m = bytearray(uc.mem_read(p, 0x48)); m[12:16] = bytes(4)
    if not D <= struct.unpack_from('<Q', m, 16)[0] < D + RSIZE: m[16:24] = bytes(8)     # (a job's key on the stack)
    return bytes(m)
def stub(uc, a, s, k):
    rng, r, arg, data = st['rng'], 0, x(0), b''
    if k == 3:                                                                           # the load of the file
        arg, r = 0, rng.choice((0, 1, 1, 2, 3, 3, 9)) | rng.getrandbits(8) << 8
        here = there()
        t = rng.choice([0] + here)
        if r & 255 in (1, 3, 9) and not t:
            t = here[0] if here else 0
            r = r if t else 0
        uc.mem_write(x(1) + 0x48, struct.pack('<Q', t)); uc.mem_write(x(1), struct.pack('<H', struct.unpack('<H', uc.mem_read(x(1), 2))[0] | rng.choice((0, 0x40, 0x80, 0xc0))))
        m = bytearray(uc.mem_read(x(1), 0xc0)); m[2:4] = bytes(2); m[0xac:0xb0] = bytes(4); m[0xb1:0xc0] = bytes(15)
        data = bytes(m)
    elif k == 5: r, data = rng.randrange(2), struct.pack('<Q', x(1))
    elif k == 6: data = struct.pack('<QI', x(1), x(2) & 1)
    elif k == 7: r, data = rng.choice((1, 1, 0)), notice(x(1))
    elif k == 8: r, data = rng.choice((0, 1, 2, 0xffffffff)), notice(x(1)) + struct.pack('<I', x(2) & 0xffffffff)
    elif k in (9, 10): data = struct.pack('<Q', x(1))
    elif k == 11: data = struct.pack('<II', x(1) & 0xffffffff, x(2) & 0xffffffff)
    st['log'].append((k, arg, r, data))
    if k in (3, 5, 7, 8): uc.reg_write(X[0], r)
    ret()
for k, a in {1: 0x83c62460, 2: 0x83c62470, 3: 0x807dc980, 5: 0x807998c0, 6: 0x807999d0, 7: STUB + 0x10, 8: STUB + 0x14, 9: STUB + 0x18,
             10: STUB + 0x1c, 11: STUB + 0x20, 12: 0x83c61e90, 13: 0x83c61ea0}.items():
    uc.hook_add(UC_HOOK_CODE, stub, begin=a, end=a, user_data=k)
def fmt(uc, a, s, u):
    f = text(x(1))[:-1]
    t = b'[%X]' % (x(2) & 0xffffffff) if f == b'[%X]' else text(x(2))[:-1]
    uc.mem_write(struct.unpack('<Q', uc.mem_read(x(0), 8))[0], t + b'\0'); uc.reg_write(X[0], len(t)); ret()
def memcpy(uc, a, s, u):
    if x(2): uc.mem_write(x(0), bytes(uc.mem_read(x(1), x(2))))
    ret()
def memset(uc, a, s, u): uc.mem_write(x(0), bytes([x(1) & 255]) * x(2)); ret()
for a, f in ((0x80062b70, fmt), (0x83c62370, memcpy), (0x83c62360, memset)): uc.hook_add(UC_HOOK_CODE, f, begin=a, end=a)
for lo, hi in FNR: uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, u: hits.add(a), begin=lo, end=hi - 4)
crc = lambda b: zlib.crc32(b) & 0xffffffff
# the first is the terrain load's own name; the last two share a hash's low byte
CAND = [b'[12]Fold/00A0.hght', b'a/b', b'tex1', b'', b'tex%d' % next(k for k in range(2, 9999) if crc(b'tex%d' % k) & 255 == crc(b'tex1') & 255)]

def q_(uc, a): return struct.unpack('<Q', uc.mem_read(a, 8))[0]

def main():
    n, rng = int(sys.argv[2]), random.Random(int(sys.argv[3]))
    st['rng'] = rng
    out = open(sys.argv[1], 'wb'); out.write(struct.pack('<I', n))
    for i in range(n):
        m = bytearray(RSIZE)
        def put(f, a, *v): struct.pack_into('<' + f, m, a - D, *v)
        def ring(head, off, items):
            ns = [head] + [a + off for a in items]
            for q, a in enumerate(ns): put('QQ', a, ns[q - 1], ns[(q + 1) % len(ns)])
            put('Ii', head + 0x10, len(items), off)
        # the terrain's load
        put('H', MAN + 0x7fc0, 5), put('H', SCENE + 4, 0x1234), put('iiQ', SCENE + 0x80, 1, 0, DPTR), put('Q', DPTR, DESC)
        for j in range(4): put('Qi', SCENE + 0x2db8 + 0x110 * j, SCENE + 0x2dc8 + 0x110 * j, 0x100), put('8s', SCENE + 0x2dc8 + 0x110 * j, b'Fold')
        put('IIIIII', DESC + 0x10, rng.getrandbits(32), rng.getrandbits(32), 0x900, 0x1234, 0x100, rng.getrandbits(8)), put('HH', DESC + 6, rng.getrandbits(16), rng.getrandbits(16))
        put('Qi4x16s', DESC + 0x60, DESC + 0x6c, 0x10, b''), put('16s', DESC + 0x6c, b'hght'), put('Qi', DESC + 0x80, DESC + 0x8c, 8), put('BB', DESC + 0x98, 4, 0)
        put('BBHIIIQ', NODE, 0, 0, 77, rng.getrandbits(32), 0, 1, RP), put('10s', NODE + 0x40, b'00A0'), put('B', NODE + 0x4b, 4)
        put('Q', RP, RES), put('I', RES + 0x14, rng.choice((0, 0x4000))), put('I', SYS + 0xaa8, rng.randrange(2))
        # the objects
        for j in range(8): put('Q', OBJ + 0x10 * j, VT)                                   # listeners
        put('Q', OBJ + 0x80, VT + 8), put('Q', OBJ + 0x90, VT + 0x10)                      # an owner, the signal
        put('Q', VT, STUB + 0x10), put('Q', VT + 8, STUB + 0x14), put('Q', VT + 0x20, STUB + 0x20)
        put('Q', VT + 0x40 + 0x48, STUB + 0x18), put('Q', VT + 0x40 + 0x40, STUB + 0x1c)
        for j in range(3): put('Q', OBJ + 0xa0 + 0x40 * j, VT + 0x40)
        for j in range(3): put('QQQ', HEAPS + 0x2a0, OBJ + 0xa0, OBJ + 0xe0, OBJ + 0x120)
        # the manager
        for j in range(256):
            for base, off in ((0xd0, 0x68), (0x18d0, 0x1c0), (0x3148, 0x10), (0x61a8, 0)): ring(MAN + base + 0x18 * j, off, [])
        ring(MAN + 0x3120, 0, [])
        jobs = rng.choice((1, 5, 12))
        for j in range(jobs): put('Q', JOBS + 0xe0 * j, JOBS + 0xe0 * (j + 1) if j < jobs - 1 else 0)
        for j in range(59): put('Q', NAMES + 0xb8 * j, NAMES + 0xb8 * (j + 1))
        put('Q', MAN + 0x3110, JOBS), put('Q', MAN + 0x6198, NAMES)
        put('Qii', MAN + 0x3138, QITEMS, rng.choice((2, 6, 16)), 0)
        clock = rng.choice((5, 0x7ffffff8)); put('II', MAN + 0x79c0, clock, clock)
        put('Q', MAN + 0x7a90, rng.choice((0, OBJ + 0x90)))
        if rng.random() < 0.3: put('QQ', MAN + 0x79a8, TEXT + 0x40, TEXT + 0x80)
        # the textures
        present, released, locked = [], [], []
        for j in range(8):
            a, name = TEX + 0x200 * j, CAND[j % 5]
            put('40s', TNAME + 0x40 * j, name), put('IQ', a + 4, crc(name), TNAME + 0x40 * j)
            put('IBBBB', a + 0x10, 0, rng.choice((0, 8)), rng.choice((0, 0, 1, 2, 0x10)) | (4 if j < 5 else 8), rng.choice((0, 4, 4)) | rng.choice((0, 0x40, 1, 2)), 9)
            put('QQQ', a + 0x18, HEAPS, HEAPS, HEAPS)
            for o in (0x30, 0x48):
                if rng.random() < 0.7: put('QQIi', a + o, rng.choice((0, 0x5000)), rng.choice((0, 0x7000)) | rng.randrange(8), 0, rng.getrandbits(32) - 0x80000000)
            put('HH', a + 0x64, rng.choice((0, 8, 0x40, 24)), rng.choice((0, 0x6c0))), put('Q', a + 0xa0, SCENE)
            if rng.random() < 0.5: put('Q', a + 0x98, TNAME + 0x40 * (j ^ 1))
            for q in range(5): put('Q', a + 0xa8 + 8 * q, OBJ + 0x10 * q if q == 2 or rng.random() < 0.7 else 0)
            put('Q', a + 0xd0, rng.choice((0, OBJ + 0x80, OBJ + 0x80)))
            (present if j < 5 else released).append(a)
            if j < 5 and rng.random() < 0.3: locked.append(a)
        for a in present:
            j = struct.unpack_from('<I', m, a + 4 - D)[0] & 255
            ring(MAN + 0xd0 + 0x18 * j, 0x68, [b for b in present if struct.unpack_from('<I', m, b + 4 - D)[0] & 255 == j])
        for a in released:
            j = struct.unpack_from('<I', m, a + 4 - D)[0] & 255
            ring(MAN + 0x18d0 + 0x18 * j, 0x1c0, [b for b in released if struct.unpack_from('<I', m, b + 4 - D)[0] & 255 == j])
        retire = rng.choice(present)
        for q, a in enumerate(present): put('I', a + 0x10, rng.choice((1, 2, 3)))
        queue = sorted(present, key=lambda a: (struct.unpack_from('<I', m, a + 0x10 - D)[0], -a))
        if rng.random() < 0.2: queue.remove(retire)
        for q, a in enumerate(queue): put('Q', QITEMS + 0x80 + 8 * q, a)
        put('Qii', MAN + 0x3100, QITEMS + 0x80, 16, len(queue)), put('I', MAN + 0x7a48, rng.randrange(2))
        # the loads of a made texture: in lists of their own, some of them of the texture that is retired
        second = [JOBS + 0xe0 * (12 + q) for q in range(rng.randrange(4))]
        low = struct.unpack_from('<I', m, retire + 4 - D)[0] & 255
        for q, j in enumerate(second):
            put('H', j + 0x20, rng.choice((0, 0, 1))), put('IQQ', j + 0x24, low, TNAME, rng.choice((0, TNAME + 0x40))), put('Q', j + 0x68, rng.choice((retire, retire, TEX)))
        for j in range(256): ring(MAN + 0x4960 + 0x18 * j, 0x10, second if j == low else [])
        ring(MAN + 0x4948, 0, second)
        ring(MAN + 0x30d0, 0x1d0, released), ring(MAN + 0x30e8, 0x88, locked)
        for j, c in enumerate(CAND): put('40s', TEXT + 0x40 * j, c)
        uc.mem_write(D, bytes(m))
        out.write(bytes(m))
        steps = rng.randrange(1, 31)
        out.write(struct.pack('<I', steps))
        owners = rng.choice(([0x54657261], [0x54657261, 7], [0x54657261, 7, 8, 9]))
        last = None
        for step in range(steps):
            kind = rng.choice((0, 0, 1, 1, 1, 1, 2, 2, 3, 4, 5, 5))
            args = [0, 0, 0]
            if step == steps - 1: kind = 6
            alive = there()
            if kind == 6 and not alive: kind = 5
            if kind == 6: retire = rng.choice(alive)
            if kind == 6: args, blob = [retire, rng.randrange(64), 0], (REQ, b'')
            if kind == 3:
                if not released: kind = 1
                else: args[0] = released.pop(rng.randrange(len(released)))
            if kind == 1 and not alive: kind = 5
            if kind == 0 or kind == 2:
                d = struct.pack('<QIBBxx', TEXT + 0x40 * rng.randrange(5), rng.choice(owners), rng.randrange(2), rng.randrange(2)) + rng.randbytes(0x40) + struct.pack('<Q', rng.choice((0, OBJ)))
                args = [DROP, 0, 0]; blob = (DROP, d)
                if kind == 0: last = struct.unpack_from('<QI', d)
            elif kind == 1:
                d = struct.pack('<QQIIBBBBIIIIIIQ', TEXT + 0x40 * ((rng.choice(alive) - TEX) // 0x200), rng.choice((0, TEXT + 0x40 * rng.randrange(5))), rng.choice(owners), rng.choice((1, 1, 2, 3, 4, 5, rng.getrandbits(32))),
                    rng.randrange(2), rng.randrange(2), rng.randrange(2), rng.randrange(2), *[rng.getrandbits(32) for _ in range(6)], rng.getrandbits(64))
                d += rng.randbytes(0x40) + struct.pack('<6Q', *[OBJ + 0x10 * q for q in range(6)])
                if last and rng.random() < 0.6 and any(text(q_(uc, t + 8)) == text(last[0]) for t in alive):   # (takes the last cancel back)
                    d = struct.pack('<Q', last[0]) + d[8:16] + struct.pack('<I', last[1]) + d[20:]
                args = [REQ, rng.randrange(2), 0]; blob = (REQ, d)
            elif kind == 4: args = [rng.randrange(4), rng.randrange(2), 0]; blob = (REQ, b'')
            elif kind == 5:
                which = rng.randrange(4)
                j = JOBS + 0xe0 * rng.randrange(jobs)
                if which == 0: c = struct.unpack('<I', uc.mem_read(MAN + 0x79c0, 4))[0]; blob = (MAN + 0x79c0, struct.pack('<I', (c + rng.randrange(1, 5)) % 0x80000001))
                elif which == 1: blob = (j + 0x20, struct.pack('<H', struct.unpack('<H', uc.mem_read(j + 0x20, 2))[0] ^ rng.choice((0x80, 0x20, 0x20))))
                elif which == 2: blob = (MAN + 0x79b8, struct.pack('<Q', j))
                else: blob = (RES + 0x18, rng.randbytes(1))
                args = [0, 0, 0]
            else: blob = (REQ, b'')
            uc.mem_write(blob[0], blob[1])
            st['log'] = []
            if kind != 5:
                regs = (MAN, args[0], args[1]) if kind < 4 or kind == 6 else (MAN, SCENE, NODE, KIND, args[0], args[1])
                for r, v in zip(X, regs): uc.reg_write(r, v)
                uc.reg_write(UC_ARM64_REG_SP, STK + 0xf0000), uc.reg_write(UC_ARM64_REG_X30, END)
                uc.ctl_flush_tb()
                try: uc.emu_start(FNS[kind], END)
                except UcError as e: print('case', i, 'kind', kind, e, 'pc %x lr %x' % (uc.reg_read(UC_ARM64_REG_PC), uc.reg_read(UC_ARM64_REG_X30)), file=sys.stderr); raise
                assert uc.reg_read(UC_ARM64_REG_PC) == END
            x0 = x(0) & (0xff if kind < 2 else 0xffffffff)
            out.write(struct.pack('<IQQQQQI', kind, *args, x0 if kind in (0, 1, 4) else 0, x(1) if kind < 2 else 0, len(blob[1])) + struct.pack('<Q', blob[0]) + blob[1])
            out.write(struct.pack('<I', len(st['log'])))
            for e, a, r, b in st['log']: out.write(struct.pack('<IQQI', e, a, r, len(b)) + b)
        out.write(bytes(uc.mem_read(D, RSIZE)))
    print('coverage: %d / %d' % (len(hits), sum(h - l for l, h in FNR) // 4), file=sys.stderr)
main()
