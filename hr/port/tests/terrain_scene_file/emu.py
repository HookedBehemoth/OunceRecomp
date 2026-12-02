# Runs tera_scene_load_tscb 0x80a34fa0 under unicorn on made scene files, up to its call of tera_scene_view_descriptors
# (the end of the core), and writes the cases for host_libs.cpp. The engine's own descriptor list, format map, node
# resources (0x80a364e0) and resource callback (0x808fa230) run; logging stubs: the unload and the path before it, the
# descriptors' texture sizes (f_80a33220), the resource type's maker (0x80a366c0) and virtual calls, the system's scene
# listener, the node maker (0x80a36910: a node of the region), f_83a6abf0. The heap gives memory of the region.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/terrain_scene_file/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: the region before, u32 read (the core's end was reached), the region after, u32 log count, per
# entry u32 id, 2 u64 arguments, 2 f32, u64 result, u32 size, text.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *
B, D, RSIZE, STK, STUB = 0x80000000, 0x10000000, 0x20000, 0x20000000, 0x30000000
END = STUB + 0x800
SCENE, SYS, FILE, DESCS, DPTR, NODES, HEAP, VT, TYPE, LISTEN, VIEWS = (D, D + 0x4000, D + 0xa000, D + 0xd000, D + 0xe000, D + 0xe100, D + 0x10000,
                                                                D + 0x1c000, D + 0x1c200, D + 0x1c300, D + 0x1c400)
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for lo, hi in ((0x80a34fa0, 0x80a36390), (0x80a36390, 0x80a364e0), (0x80a364e0, 0x80a366c0), (0x808fa230, 0x808fa400), (0x80a34dd0, 0x80a34fa0)):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
        elif w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
rd64 = lambda a: struct.unpack_from('<Q', img, a - B)[0]
struct.pack_into('<Q', img, 0x84eb0cf8 - B, SYS)
struct.pack_into('<BB', img, 0x84eb0920 - B, 7, 0x1f)
struct.pack_into('<Q', img, 0x84e9f498 - B, 0)
img[rd64(0x84cd90c8) - B] = 1
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
for a, n in ((D, RSIZE), (STK, 0x100000), (STUB, 0x1000)): uc.mem_map(a, n)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
X = [UC_ARM64_REG_X0 + i for i in range(6)]
x = lambda i: uc.reg_read(X[i])
st, hits = {}, set()
def text(p):
    b = b''
    while not b.endswith(b'\0'): b += bytes(uc.mem_read(p + len(b), 1))
    return b
def ret(): uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
def stub(uc, a, s, k):
    rng, r, args, f, t = st['rng'], 0, (x(0), 0), (0.0, 0.0), b''
    if k == 2: r = rng.choice((0, TYPE)); args = (x(0), x(1)); t = text(struct.unpack('<Q', uc.mem_read(x(2), 8))[0])
    elif k == 3: r = rng.choice((0, TYPE + 0x40))
    elif k == 5: args = (x(1), x(2))
    elif k == 6: r = rng.randrange(2); pass
    elif k == 7: args = (x(1), 0)
    elif k == 8:
        r = NODES + 0x58 * st['node']; st['node'] += 1
        f = struct.unpack('<2f', uc.mem_read(x(2), 8))
        uc.mem_write(SCENE + 0x18, struct.pack('<2f', 77.0, -55.0))           # (as when the tree grows)
    elif k == 9: args = (x(0), x(1))
    elif k == 10: r = st['heap']; st['heap'] += (x(1) + 15) & ~15; args = (x(0), x(1))
    if k == 8:
        s0 = struct.unpack('<f', struct.pack('<I', uc.reg_read(UC_ARM64_REG_S0)))[0]
        args = (x(0), struct.unpack('<I', struct.pack('<f', s0))[0])
    st['log'].append((k, args, f, r, t))
    if k in (2, 3, 6, 8, 10): uc.reg_write(X[0], r)
    ret()
for k, a in {1: 0x80a33220, 2: 0x80a366c0, 3: STUB + 0x10, 4: STUB + 0x14, 5: STUB + 0x18, 6: STUB + 0x1c, 7: STUB + 0x20, 8: 0x80a36910,
             9: 0x83a6abf0, 10: 0x8005eca0}.items():
    uc.hook_add(UC_HOOK_CODE, stub, begin=a, end=a, user_data=k)
for a in (0x83c61e90, 0x83c61ea0, 0x80a34330, 0x80a34ab0): uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, u: ret(), begin=a, end=a)
def done(uc, a, s, u): st['end'] = 1; uc.reg_write(UC_ARM64_REG_PC, END)
uc.hook_add(UC_HOOK_CODE, done, begin=0x80a39e90, end=0x80a39e90)
def memcpy(uc, a, s, u):
    if x(2): uc.mem_write(x(0), bytes(uc.mem_read(x(1), x(2))))
    ret()
uc.hook_add(UC_HOOK_CODE, memcpy, begin=0x83c62370, end=0x83c62370)
def memset(uc, a, s, u):
    if x(2): uc.mem_write(x(0), bytes([x(1) & 255]) * x(2))
    ret()
uc.hook_add(UC_HOOK_CODE, memset, begin=0x83c62360, end=0x83c62360)
def bswap(uc, a, s, u): uc.reg_write(X[0], int.from_bytes((x(0) & 0xffffffff).to_bytes(4, 'little'), 'big')); ret()
import re
BS = [int(l.split()[0], 16) for l in open('games/oot/labels.txt') if re.match(r'[0-9a-f]+ util_bswap32\b', l)]
for a in BS: uc.hook_add(UC_HOOK_CODE, bswap, begin=a, end=a)
uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, u: hits.add(a), begin=0x80a34fa0, end=0x80a36390)

def main():
    n, rng = int(sys.argv[2]), random.Random(int(sys.argv[3]))
    st['rng'] = rng
    out = open(sys.argv[1], 'wb'); out.write(struct.pack('<I', n))
    for i in range(n):
        m = bytearray(RSIZE)
        pat = bytes(rng.getrandbits(8) for _ in range(0x3500))
        m[0:0x3500] = pat
        m[0xe100:0x10000] = (pat * 2)[:0x1f00]
        def put(f, a, *v): struct.pack_into('<' + f, m, a - D, *v)
        for o in (0x18, 0x1c, 0x20, 0x24, 0x28, 0x2c, 0x30, 0x34, 0x38, 0x3c, 0x40): put('f', SCENE + o, rng.uniform(-100, 100))
        # the descriptors: some in use, the rest free
        used = rng.randrange(4)
        put('iiQ', SCENE + 0x80, used, 6, DPTR)
        for j in range(8):
            a = DESCS + 0x1d0 * j
            m[a - D:a - D + 0x1d0] = pat[j:j + 0x1d0]
            put('Q', a, a + 0x1d0 if j < 7 else 0)
            put('Q', a + 0x38, rng.choice((0, TYPE)))
            if j < used: put('Q', DPTR + 8 * j, a)
        put('Q', SCENE + 0x90, DESCS + 0x1d0 * used)
        for k in range(6): put('Qi', SCENE + 0x2db8 + 0x110 * k, SCENE + 0x2db8 + 0x110 * k + 0x10, rng.choice((0x100, 5)))
        put('Q', SCENE + 0x78, 0)
        nv = rng.randrange(3)
        put('iiQ', SCENE + 0x1e28, nv, 0, VIEWS)
        put('Q', SYS + 0x438, VT + 0x100), put('QQ', VT + 0x100, STUB + 0x20, STUB + 0x1c)
        put('I', SYS + 0xaa8, rng.choice((0, 0, 0x20, 0x100)))
        put('Q', TYPE, VT), put('Q', VT, STUB + 0x10), put('Q', VT + 0x10, STUB + 0x14), put('Q', VT + 0xa0, STUB + 0x18)
        # the file
        at = [FILE + 0x80]
        def new(size):
            a = at[0]; at[0] += (size + 7) & ~7; assert at[0] < DESCS; return a
        def rel(where, target): put('i', where, target - where if target else 0)
        def string(s, wide=False):
            b = s.encode('utf-16-le') + b'\0\0' if wide else s.encode() + b'\0'
            a = new(len(b)); m[a - D:a - D + len(b)] = b; return a
        names = lambda: rng.choice(('', 'a', 'hght', '6C0001', 'abcdefgh', 'abcdefghi', 'abcdefghij', 'abcdefghijklm'))
        nd, nm, na = rng.randrange(6), rng.randrange(4), rng.randrange(5)
        put('4sIII', FILE, rng.choice((b'TSCB',) * 12 + (b'TSCA',)), rng.choice((0x10b, 0x10c, 0x10d, 0x10d, 0x10d, 0x10d, 0x10e, 0x20c, 0x10a)), 1, 0)
        ws, hs = rng.uniform(0.5, 2), rng.uniform(10, 300)
        if rng.random() < 0.3: ws, hs = struct.unpack_from('<2f', m, 0x24)
        put('ff', FILE + 0x10, ws, hs)
        put('IIII', FILE + 0x30, nd, nm, na, rng.getrandbits(9))
        put('f', FILE + 0x40, rng.choice((0.0, 4.5, -1.0)))
        put('fff', FILE + 0x50, rng.uniform(-9, 9), rng.uniform(-9, 9), 64.0)
        for k in range(2): rel(FILE + 0x5c + 4 * k, string(names()) if rng.random() < 0.7 else 0)
        td, tm, ta = new(4 * nd + 4), new(4 * nm + 4), new(4 * na + 4)
        rel(FILE + 0x70, td), rel(FILE + 0x74, tm), rel(FILE + 0x78, ta)
        tid = lambda: rng.choice((0x0000, 0x2000, 0x1100, 0x5200, 0xe000, 0x4100, 0x1300, rng.getrandbits(32)))
        for j in range(nd):
            a = new(0x70)
            rel(td + 4 * j, a)
            put('I', a, tid())
            put('IIiiI', a + 0x10, rng.choice((1, 2, 64, 256, 100, 0xffff)), rng.choice((0, 1, 2, 5)), rng.randrange(0, 9), rng.choice((-1, 0, 1, 2, 5, 12)),
                rng.choice((0x10, 0x20, 0x21, 0x23, 0x28, 0x40, 0x41, 0x46, 0x48, 0x83, 0xa0, 0xc0, 0xcb, 0xcc, 0x29, 0x1234)))
            put('IIII', a + 0x30, rng.randrange(4), tid() & 0xffff, tid(), tid())
            put('QII', a + 0x40, rng.getrandbits(64), rng.getrandbits(32), rng.getrandbits(32)), put('I', a + 0x50, rng.getrandbits(32))
            rel(a + 0x60, string(names()) if rng.random() < 0.8 else 0), rel(a + 0x64, string(names()) if rng.random() < 0.8 else 0)
            rel(a + 0x68, string(names(), True) if rng.random() < 0.8 else 0), rel(a + 0x6c, string(names()) if rng.random() < 0.7 else 0)
        for j in range(nm):
            a = new(0x3c); rel(tm + 4 * j, a)
            put('I', a, rng.getrandbits(32))
            for k in range(4, 0x3c, 4): put('f', a + k, rng.uniform(-5, 5))
        for j in range(na):
            a = new(0x68); rel(ta + 4 * j, a)
            nr = rng.randrange(4)
            put('fff', a, rng.uniform(-30, 30), rng.uniform(-30, 30), rng.choice((1.0, 2.0)))
            put('I', a + 0x20, nr), put('B', a + 0x40, rng.randrange(2))
            rel(a + 0x60, string(names()) if rng.random() < 0.9 else 0)
            tr = new(4 * nr + 4); rel(a + 0x64, tr)
            for k in range(nr):
                r = new(8); rel(tr + 4 * k, r); put('IHB', r, tid(), 0, rng.getrandbits(8))
        if rng.random() < 0.3:
            size = rng.choice((0x70, 0x6c, 0x10, 0))                 # (the header's words in the other order)
            for o in [8, 0xc] + list(range(0x10, 0x10 + size, 4)):
                v = size if o == 0xc else struct.unpack_from('<I', m, 0xa000 + o)[0]
                struct.pack_into('>I', m, 0xa000 + o, v)
            struct.pack_into('>I', m, 0xa008, 1)
            if size < 0x6c: struct.pack_into('<I', m, 0xa008, 1), struct.pack_into('<I', m, 0xa00c, 0)
            if size < 0x6c:
                for o in range(0x10, 0x10 + size, 4): m[0xa000 + o:0xa004 + o] = m[0xa000 + o:0xa004 + o][::-1]
        for j in range(20): put('I', NODES + 0x58 * j + 0xc, 0)
        uc.mem_write(D, bytes(m))
        st.update(log=[], end=0, node=0, heap=HEAP)
        for r, v in zip(X, (SCENE, 0, FILE, 0x1000, 0, 0)): uc.reg_write(r, v)
        uc.reg_write(UC_ARM64_REG_SP, STK + 0xf0000), uc.reg_write(UC_ARM64_REG_X30, END)
        uc.ctl_flush_tb()
        try: uc.emu_start(0x80a34fa0, END)
        except UcError as e: print('case', i, e, 'pc %x lr %x' % (uc.reg_read(UC_ARM64_REG_PC), uc.reg_read(UC_ARM64_REG_X30)), file=sys.stderr); raise
        assert uc.reg_read(UC_ARM64_REG_PC) == END
        out.write(bytes(m) + struct.pack('<I', st['end']) + bytes(uc.mem_read(D, RSIZE)) + struct.pack('<I', len(st['log'])))
        for e, a, f, r, t in st['log']: out.write(struct.pack('<I2Q2fQI', e, *a, *f, r, len(t)) + t)
    print('coverage: %d' % len(hits), file=sys.stderr)
main()
