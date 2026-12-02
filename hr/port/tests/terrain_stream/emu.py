# Runs the terrain's texture requests under unicorn and writes the cases for host_libs.cpp: release 0x83ac8310, cancel
# 0x80b2e5f0, post 0x80b61a40 (with the paths 0x808fcc30 and 0x808fca20 and the request 0x808fc760) and the free by
# address 0x83ac87d0. Logging stubs: the locks, the loader (f_807db1e0, f_83ac7130, f_83ac7d40, f_83ac8550), the heaps'
# virtual calls and the owner's notice. The requests are logged as their bytes, the names in them as text.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/terrain_stream/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 kind, u64 argument, u32 descriptor kind, priority, notify, the region before, u64 result, the
# region after, u32 log count, per entry u32 id, u64 argument, u64 result, u32 size, bytes.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *
B, D, RSIZE, STK, STUB = 0x80000000, 0x10000000, 0x14000, 0x20000000, 0x30000000
END = STUB + 0x800
MAN, SCENE, NODE, RP, RES, DESC, DPTR, TEXS, NAMES, HEAPS, VT, HOBJ, KIND, OWN = (D, D + 0x8000, D + 0xb800, D + 0xb880, D + 0xb900, D + 0xbc00,
    D + 0xc800, D + 0xc900, D + 0xd800, D + 0xe000, D + 0xf800, D + 0xf000 - 0x0, D + 0xf700, D + 0xf740)
HEAPOBJ = D + 0x10000
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for lo, hi in ((0x83ac8310, 0x83ac8490), (0x80b2e5f0, 0x80b2e970), (0x80b61a40, 0x80b61e60), (0x808fc760, 0x808fce50),
               (0x83ac7a50, 0x83ac7d40), (0x83ac8490, 0x83ac8550), (0x83ac6dd0, 0x83ac6ea0), (0x83ac87d0, 0x83ac88f0), (0x83a6a520, 0x83a6a5a0)):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
        elif w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
struct.pack_into('<BB', img, 0x84eb0920 - B, 7, 0x1f)
for o, size in ((0x60, 0x10), (0x80, 8)): struct.pack_into('<Qi', img, 0x84eb0920 + o - B, 0x84eb0920 + o + 0xc, size)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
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
def stub(uc, a, s, k):
    rng, r, arg, data = st['rng'], 0, x(0), b''
    if k == 3:                                                    # the drop: cancel
        arg, r = x(1) and 0, rng.choice((0, 1, 2, 3)); data = drop(x(1))
    elif k == 4: arg, r = x(2) & 1, rng.choice((0, 1, 2, 4, 5)); data = request(x(1))
    elif k == 5: arg = 0; data = drop(x(1))
    elif k == 6: arg = x(1)
    elif k == 7: data = struct.pack('<Q', x(1)); r = rng.randrange(2)
    elif k in (8, 9): data = struct.pack('<Q', x(1))
    elif k == 10:
        n = bytearray(uc.mem_read(x(1), 0x48)); n[12:16] = bytes(4);
        data = bytes(n) + struct.pack('<I', x(2) & 0xffffffff)
    st['log'].append((k, arg, r, data))
    if k in (3, 4, 7): uc.reg_write(X[0], r)
    ret()
def drop(p):
    m = bytearray(uc.mem_read(p, 0x58)); m[0:8] = bytes(8); m[0xe:0x10] = bytes(2); m[0x3c:0x40] = bytes(4); m[0x41:0x48] = bytes(7); m[0x48:0x50] = bytes(8)
    return bytes(m) + text(struct.unpack('<Q', uc.mem_read(p, 8))[0])
def request(p):
    m = bytearray(uc.mem_read(p, 0xb0)); m[0:16] = bytes(16); m[0x2c:0x30] = bytes(4); m[0x34:0x38] = bytes(4)
    a, b = struct.unpack('<QQ', uc.mem_read(p, 16))
    return bytes(m) + text(a) + text(b)
for k, a in {1: 0x83c62460, 2: 0x83c62470, 3: 0x807db1e0, 4: 0x83ac7130, 5: 0x83ac7d40, 6: 0x83ac8550, 7: STUB + 0x10, 8: STUB + 0x14,
             9: STUB + 0x18, 10: STUB + 0x1c}.items():
    uc.hook_add(UC_HOOK_CODE, stub, begin=a, end=a, user_data=k)
def fmt(uc, a, s, u):
    top, size = struct.unpack('<Qi', uc.mem_read(x(0), 12))
    f = text(x(1))[:-1]
    t = b'[%X]' % (x(2) & 0xffffffff) if f == b'[%X]' else text(x(2))[:-1]
    assert f in (b'[%X]', b'%s') and len(t) < size
    uc.mem_write(top, t + b'\0'); uc.reg_write(X[0], len(t)); ret()
uc.hook_add(UC_HOOK_CODE, fmt, begin=0x80062b70, end=0x80062b70)
def memcpy(uc, a, s, u):
    if x(2): uc.mem_write(x(0), bytes(uc.mem_read(x(1), x(2))))
    ret()
uc.hook_add(UC_HOOK_CODE, memcpy, begin=0x83c62370, end=0x83c62370)
def memset(uc, a, s, u):
    uc.mem_write(x(0), bytes([x(1) & 255]) * x(2)); ret()
uc.hook_add(UC_HOOK_CODE, memset, begin=0x83c62360, end=0x83c62360)
FNS = (0x83ac8310, 0x80b2e5f0, 0x80b61a40, 0x83ac87d0)

def crc(b):
    import zlib
    return zlib.crc32(b) & 0xffffffff

FNR = ((0x83ac8310, 0x83ac8488), (0x80b2e5f0, 0x80b2e970), (0x80b61a40, 0x80b61e60), (0x808fc760, 0x808fce50), (0x83ac7a50, 0x83ac7d40), (0x83ac8490, 0x83ac8544), (0x83ac6dd0, 0x83ac6e98), (0x83ac87d0, 0x83ac88f0), (0x83a6a520, 0x83a6a5a0))
for lo, hi in FNR: uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, u: hits.add(a), begin=lo, end=hi - 4)

def main():
    n, rng = int(sys.argv[2]), random.Random(int(sys.argv[3]))
    st['rng'] = rng
    out = open(sys.argv[1], 'wb'); out.write(struct.pack('<I', n))
    for i in range(n):
        m = bytearray(RSIZE)
        def put(f, a, *v): struct.pack_into('<' + f, m, a - D, *v)
        put('H', MAN + 0x7fc0, rng.getrandbits(16))
        put('H', SCENE + 4, rng.getrandbits(16))
        fold = [rng.choice((b'', b'Terrain/Field', b'TerrainArc/A', b'x')) for _ in range(4)]
        for j in range(4):
            a = SCENE + 0x2db8 + 0x110 * j
            put('Qi', a, a + 0x10, 0x100), put('32s', a + 0x10, fold[j])
        nd = rng.choice((0, 1, 3, 3, 3))
        put('iiQ', SCENE + 0x80, nd, 0, DPTR)
        kinds = [0, 1, 0x8a]
        for j in range(3):
            a = DESC + 0x1d0 * j
            put('Q', DPTR + 8 * j, a)
            put('BB', a, kinds[j], j), put('HH', a + 6, rng.getrandbits(16), rng.getrandbits(16))
            al = rng.choice((0, 1, 0x100, 0x1000, 0x60000000, 3))
            g = 0xffffff00 if al == 0x60000000 else rng.getrandbits(rng.randrange(1, 33))
            put('IIIIII', a + 0x10, rng.getrandbits(32), rng.getrandbits(32), rng.getrandbits(rng.randrange(1, 33)), g, al, rng.getrandbits(8))
            for o, size, t in ((0x60, 0x10, rng.choice((b'hght', b'nrm', b''))), (0x80, 8, rng.choice((b'', b'child', b'ab')))):
                put('Qi', a + o, a + o + 0xc, size), put('%ds' % size, a + o + 0xc, t)
                put('B', a + (0x98 if o == 0x60 else 0x99), len(t))
        mask = rng.choice((7, 7, 7, rng.randrange(8)))
        nm = rng.choice((b'00A0', b'6C000123', b'5'))
        put('BBHIIIQ', NODE, 0, 0, rng.getrandbits(16), rng.getrandbits(32), 0, mask, RP), put('10s', NODE + 0x40, nm), put('B', NODE + 0x4b, len(nm))
        for j in range(3):
            put('Q', RP + 8 * j, RES + 0x20 * j), put('II', RES + 0x20 * j + 0x14, rng.getrandbits(16), rng.choice((0, 0, 1, rng.getrandbits(32))))
        fn = rng.randrange(4)
        kind = rng.choice((0, 1, 0x8a, 5, 0, 1))
        idx = kinds.index(kind) if kind in kinds[:nd] else -1
        slot = idx if idx >= 0 else 31
        if fn == 2 and not mask >> slot & 1:                      # (a post reads the resource's flags: it has to exist)
            fn = 1
        put('B', KIND, kind)
        # the textures
        fl = fold[0]
        name = b''
        if idx >= 0:
            d = DESC + 0x1d0 * idx - D
            v = bytes(m[d + 0x8c:d + 0x94]).split(b'\0')[0]; t = bytes(m[d + 0x6c:d + 0x7c]).split(b'\0')[0]
            name = b'[%X]' % m[SCENE - D + 5] + fl + b'/' + nm + (b'.' + v if v else b'') + b'.' + t
        h = crc(name)
        lists = {}
        for j in range(6):
            a = TEXS + 0x200 * j
            hh = h if rng.random() < 0.6 else (h & 0xff) | (rng.getrandbits(24) << 8)
            p = NAMES + 0x80 * j
            put('80s', p, name if rng.random() < 0.6 else b'other')
            put('IQ', a + 4, hh, p), put('B', a + 0x14, rng.getrandbits(8))
            put('QQII', a + 0x30, rng.choice((0, 0x1234)), 5, 0, rng.getrandbits(32)), put('QQII', a + 0x48, rng.choice((0, 0x777)), 5, 0, rng.getrandbits(32))
            put('HH', a + 0x64, rng.choice((0, 1, 8, 0x40, 24)), rng.choice((0, 0x6c0))), put('Q', a + 0xa0, SCENE), put('Q', a + 0xd0, rng.choice((0, OWN)))
            lists.setdefault(hh & 0xff, []).append(a)
        for j in range(256):
            hd = MAN + 0x18d0 + 0x18 * j
            ns = [hd] + [a + 0x1c0 for a in lists.get(j, [])]
            for q, a in enumerate(ns): put('QQ', a, ns[q - 1], ns[(q + 1) % len(ns)])
            put('Ii', hd + 0x10, len(ns) - 1, 0x1c0)
        put('QQ', MAN + 0x79a8, 0, 0)
        put('Q', OWN, VT + 0x400), put('Q', VT + 0x400, STUB + 0x1c)
        # the heaps
        k = rng.randrange(4)
        ns = [MAN + 0x18] + [HEAPS + 0x400 * j + 0x10 for j in range(k)]
        for q, a in enumerate(ns): put('QQ', a, ns[q - 1], ns[(q + 1) % len(ns)])
        put('Ii', MAN + 0x28, k, 0x10)
        for o in (0x40, 0x48, 0xa0): put('Q', VT + o, {0x40: STUB + 0x14, 0x48: STUB + 0x18, 0xa0: STUB + 0x10}[o])
        for j in range(k):
            for q in range(4): put('Q', HEAPS + 0x400 * j + 0x298 + 8 * q, HEAPOBJ + 0x100 * q - 0)
        for q in range(4):
            a = HEAPOBJ + 0x100 * q
            put('Q', a, VT)
            lo, hi = sorted((rng.randrange(0x100), rng.randrange(0x100)))
            if q == 1: put('QQ', a + 0x1ed8, lo, hi)
            else: put('QQ', a + 0x1ed8, VT + 0x800 + 0x40 * q, VT + 0x820 + 0x40 * q), put('Q', VT + 0x818 + 0x40 * q, lo), put('Q', VT + 0x838 + 0x40 * q, hi)
        addr = rng.randrange(0x100)
        prio, notify = rng.getrandbits(32), rng.randrange(2)
        uc.mem_write(D, bytes(m))
        st['log'] = []
        args = (MAN, addr) if fn == 3 else (MAN, SCENE, NODE, KIND, notify) if fn == 0 else (MAN, SCENE, NODE, KIND, prio, notify)
        for r, v in zip(X, args): uc.reg_write(r, v)
        uc.reg_write(UC_ARM64_REG_SP, STK + 0xf0000), uc.reg_write(UC_ARM64_REG_X30, END)
        uc.ctl_flush_tb()
        try: uc.emu_start(FNS[fn], END)
        except UcError as e: print('case', i, 'fn', fn, e, 'pc %x' % uc.reg_read(UC_ARM64_REG_PC), file=sys.stderr); raise
        assert uc.reg_read(UC_ARM64_REG_PC) == END
        out.write(struct.pack('<IQIII', fn, addr, kind, prio, notify) + bytes(m) + struct.pack('<Q', x(0) & (1 if fn in (0, 3) else 0xffffffff)) + bytes(uc.mem_read(D, RSIZE)))
        out.write(struct.pack('<I', len(st['log'])))
        for e, a, r, b in st['log']: out.write(struct.pack('<IQQI', e, a, r, len(b)) + b)
    print('coverage: %d / %d' % (len(hits), sum(h - l for l, h in FNR) // 4), file=sys.stderr)
main()
