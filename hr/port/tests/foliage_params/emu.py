# Runs the engine's foliage parameter packers under unicorn on a random vegetation manager and writes the memory before
# and after each call for host_libs.cpp, which runs libs' functions on the same memory at the same address:
#   6 vegetation_default4leaf_params 0x80cb4c40, 7 vegetation_default8leaf_params 0x80cb4350,
#   0 vegetation_shootbranch_params 0x80cabe50, 1 vegetation_undergrowth_leaf_params 0x80cb56e0 (with
#   vegetation_shoot_param_register 0x80cb5d30), 2 f_80caf250 (the flowers), 3 vegetation_tex_param_block_pack 0x80cb3c40
#   (1, 2 and 3 with vegetation_tex_record_pack 0x80cae3f0).
# The image's code runs for everything they call (the parameter walks, the name lookups, the array getters). Done in
# Python: memcpy, memset, the guards of the type statics, the text for a log f_80cb1480, the objects' cast (the word at +8), the blocks' alignment.
# Kept simple: counts of 2 and up on every handle (no release), no log, blocks without a memory pool (no flush), bools
# 0 / 1, finite normal floats, a zeroed stack (the engine leaves unused record fields as they were on its stack).
# File: u32 n; per case: u64 which, u64 manager, u32 size, u32 nblocks, (u64 address, u32 size, u32 kind) per block,
# the memory before, the memory after.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/foliage_params/emu.py <cases.bin> [n] [seed]
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG, B = 'work/re/oot/export/image.bin', 0x80000000
img = bytearray(open(IMG, 'rb').read())
for lo, hi in ((0x80ca0000, 0x80cc0000), (0x82c00000, 0x82c20000), (0x8048f000, 0x80490000), (0x80021000, 0x80022000),
               (0x8051e000, 0x80520000), (0x80193000, 0x80194000), (0x81039000, 0x8103a000), (0x80a78000, 0x80a79000),
               (0x80839000, 0x8083a000), (0x834af000, 0x834b1000), (0x80c58000, 0x80c59000)):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd503233f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
        if w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
G = [struct.unpack_from('<Q', img, g - B)[0] for g in (0x84cb4ec0, 0x84cb4eb0, 0x84cb4eb8)]   # strides 8, 0xc, 0x10
N = [0x834b03c0, 0x834afa20, 0x834aff10]
D, DSZ, STK, STOP = 0x10000000, 0x100000, 0x20000000, 0x30000000
CAST, ALIGN = STOP + 0x10, STOP + 0x20
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (max(len(img), 0x05800000) + 0xffff) & ~0xffff); uc.mem_write(B, bytes(img))
uc.mem_map(D, DSZ); uc.mem_map(STK, 0x20000); uc.mem_map(STOP, 0x10000)
def x(n): return uc.reg_read(UC_ARM64_REG_X0 + n)
def stub(uc, a, sz, ud):
    r = x(0)
    if a == 0x83c62370: uc.mem_write(x(0), bytes(uc.mem_read(x(1), x(2))))
    elif a == 0x83c62360: uc.mem_write(x(0), bytes([x(1) & 255]) * x(2))
    elif a == 0x83c61ca0: r = 0
    elif a == CAST: r = struct.unpack('<Q', bytes(uc.mem_read(x(0) + 8, 8)))[0]
    elif a == ALIGN: r = 0x100
    uc.reg_write(UC_ARM64_REG_X0, r)
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
for a in (0x83c62370, 0x83c62360, 0x83c61ca0, 0x83c61cb0, 0x80cb1480, CAST, ALIGN): uc.hook_add(UC_HOOK_CODE, stub, begin=a, end=a)
FN = {6: (0x80cb4c40, 0x80cb567c), 7: (0x80cb4350, 0x80cb4c38), 0: (0x80cabe50, 0x80cad9cc), 1: (0x80cb56e0, 0x80cb5d28), 2: (0x80caf250, 0x80cb0224), 3: (0x80cb3c40, 0x80cb428c),
      4: (0x80cb5d30, 0x80cba180), 5: (0x80cae3f0, 0x80caf18c)}
reached = set()
for lo, hi in FN.values():
    uc.hook_add(UC_HOOK_BLOCK, lambda uc, a, sz, ud: reached.update(range(a, a + sz, 4)), begin=lo, end=hi - 1)
def run(fn, *args):
    for k, v in enumerate(args): uc.reg_write(UC_ARM64_REG_X0 + k, v)
    uc.reg_write(UC_ARM64_REG_SP, STK + 0x18000); uc.reg_write(UC_ARM64_REG_X30, STOP)
    try: uc.emu_start(fn, STOP, count=20000000)
    except UcError:
        print(hex(uc.reg_read(UC_ARM64_REG_PC)), hex(uc.reg_read(UC_ARM64_REG_X30)), file=sys.stderr); raise
    assert uc.reg_read(UC_ARM64_REG_PC) == STOP
    return x(0)

def names_keys(rng):
    part = lambda: bytes(rng.choice(b'abcdeFGH_') for _ in range(rng.randrange(1, 10)))
    out = []
    for k in range(14):
        n = b'Work/Foliage/' + part() + b'.game__foliage__X.bgyml'
        s = D + 0xf0000
        uc.mem_write(s, struct.pack('<QI', s + 0xc, 0x100) + n.ljust(0x100, b'\0'))
        run(0x80cb2320, s, s + 0x200, s + 0x208, s + 0x210)
        st = struct.unpack('<Q', bytes(uc.mem_read(s + 0x208, 8)))[0]
        out.append((n, run(0x801939e0, st, 0) & 0xffffffff))
    return out

# the classes: the size, then (kind, offset, own byte); a string, float, int, bool, Float3 / 4, array, colour, list
BRANCH = [('s', 0x38, 0xc1), ('s', 0x40, 0xbf), ('n', 0x50, 0xcc)] + \
    [('f', o, w) for o, w in ((0x78, 0xca), (0x7c, 0xc4), (0x80, 0xc7), (0x84, 0xc8), (0x88, 0xc6), (0x8c, 0xc2), (0x90, 0xc9),
     (0x94, 0xc5), (0x98, 0xcb), (0xa4, 0xc0), (0xa8, 0xc3))] + \
    [('b', o, w) for o, w in ((0xac, 0xb8), (0xae, 0xb9), (0xaf, 0xb7), (0xb0, 0xce), (0xb1, 0xbe), (0xb2, 0xbd), (0xb4, 0xbc),
     (0xb5, 0xba), (0xb6, 0xcd))]
LEAF = [('s', o, w) for o, w in ((0x40, 0x137), (0x50, 0x14c), (0x60, 0x142), (0x70, 0x134))] + \
    [('c', o, w) for o, w in ((0x38, 0x152), (0x48, 0x154), (0x58, 0x157), (0x68, 0x159))] + \
    [('f', o, w) for o, w in ((0x80, 0x13f), (0x84, 0x139), (0x88, 0x141), (0x8c, 0x13c), (0x90, 0x13d), (0x94, 0x13b),
     (0x98, 0x138), (0x9c, 0x13e), (0xa0, 0x13a), (0xa4, 0x140), (0xa8, 0x14d), (0xac, 0x14e), (0xb0, 0x127), (0xb8, 0x160),
     (0xc0, 0x162), (0xc4, 0x155), (0xc8, 0x145), (0xcc, 0x148), (0xd0, 0x147), (0xe0, 0x144), (0xe4, 0x149), (0xe8, 0x150),
     (0xec, 0x14f), (0xf0, 0x136))] + [('v', 0xd4, 0x146), ('i', 0x104, 0x135)] + \
    [('b', o, w) for o, w in ((0x108, 0x151), (0x109, 0x153), (0x10a, 0x132), (0x10b, 0x133), (0x10c, 0x126), (0x10d, 0x15a),
     (0x10f, 0x169), (0x110, 0x166), (0x111, 0x167), (0x112, 0x15f), (0x113, 0x130), (0x114, 0x128), (0x115, 0x131),
     (0x116, 0x168), (0x117, 0x161), (0x119, 0x12c), (0x11a, 0x12d), (0x11b, 0x143), (0x11c, 0x12b), (0x11d, 0x12e),
     (0x11e, 0x16a), (0x11f, 0x14a), (0x120, 0x156), (0x121, 0x14b), (0x122, 0x158), (0x123, 0x12f), (0x125, 0x12a))]
COLOR = [('f', 0x38, 0x59), ('f', 0x3c, 0x58), ('f', 0x40, 0x56), ('w', 0x44, 0x55), ('b', 0x54, 0x57)]
SHAPE = [('v', 0x38, 0x49), ('f', 0x44, 0x48)]
DEFLEAF = [('s', 0x38, 0x54)] + [('i', o, w) for o, w in ((0x40, 0x57), (0x44, 0x59), (0x48, 0x58))] + [('f', 0x4c, 0x56), ('f', 0x50, 0x55)]
FLOWER = [('s', 0x38, 0x55), ('f', 0x40, 0x58), ('f', 0x44, 0x57), ('f', 0x48, 0x5a), ('f', 0x4c, 0x59), ('i', 0x50, 0x56),
          ('b', 0x54, 0x5b)]
TEXEL = [('s', 0x38, 0x54), ('w', 0x40, 0x55), ('p', 0x50, 0x56)]
SET = [('l', 0x38, 0x60)]
TEX = [('a', 0x38, 0xa8), ('a', 0x60, 0xa9), ('v', 0x88, 0xa4)]

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 300
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    pool = names_keys(rng)
    out.write(struct.pack('<I', n))
    for case in range(n):
        which = (0, 1, 2, 3, 6, 7)[case % 6]
        mem = bytearray(DSZ)
        top = [0x1000]
        def alloc(size, al=16):
            a = (top[0] + al - 1) & -al
            top[0] = a + size
            assert top[0] < DSZ - 0x10000
            return a
        def put(a, fmt, *v): struct.pack_into('<' + fmt, mem, a, *v)
        def flt():
            c = rng.random()
            if c < 0.15: return rng.choice((0.0, 1.0, -1.0, 0.5, 0.25, 4.0, 0.7, 0.1, 2.0))
            if c < 0.9: return rng.uniform(-0.4, 1.3)
            return rng.uniform(-50, 50)
        def string():
            c = rng.random()
            s = rng.choice(pool)[0] if c < 0.7 else b'' if c < 0.8 else b'Work/no/such.x.gyml' if c < 0.9 else b'Work/q/' * 35 + rng.choice(pool)[0]
            a = alloc(len(s) + 1, 1)
            mem[a:a + len(s)] = s
            return D + a
        def array(a, write, stride_k, least):   # the array's own elements after the parent array's
            vt = alloc(0x88)
            k = stride_k if stride_k is not None else 0
            put(vt + 0x78, 'QQ', G[k], N[k])
            cnt = rng.choice((least, least, least + 1, least + 3))
            el = alloc((8, 0xc, 0x10)[k] * max(1, cnt))
            for i in range(max(1, cnt)): write(el + (8, 0xc, 0x10)[k] * i)
            par = 0
            if rng.random() < 0.35:
                par = alloc(0x28)
                array(par, write, stride_k, rng.randrange(0, 3))
            put(a, 'QQQQII', D + vt, 0, D + par if par else 0, D + el, 0, cnt)
        def texlist(a, depth=0):
            cnt = rng.choice((0, 1, 2, 3, 4, 6))
            el = alloc(8 * max(1, cnt))
            for i in range(cnt): put(el + 8 * i, 'Q', D + obj(TEXEL))
            par = 0
            if depth < 2 and rng.random() < 0.35:
                par = alloc(0x28)
                texlist(par, depth + 1)
            put(a + 8, 'iIQQ', cnt, 0, D + el, D + par if par else 0)
        def obj(cls, depth=0):
            a = alloc(0x180)
            for kind, o, own in cls:
                mem[a + own] = rng.choice((0, 1, 1)) | rng.choice((0, 0, 2, 0x80))
                if kind == 's': put(a + o, 'Q', string())
                elif kind == 'f': put(a + o, 'f', flt())
                elif kind == 'p': put(a + o, 'f', rng.choice((0.0, rng.uniform(0, 1), rng.uniform(0, 100))))
                elif kind == 'i': put(a + o, 'i', rng.choice((0, 1, -1, 5, 4, 8, 9, 300)))
                elif kind == 'b': mem[a + o] = rng.getrandbits(1)
                elif kind == 'v': put(a + o, '3f', flt(), flt(), flt())
                elif kind == 'w': put(a + o, '4f', flt(), flt(), flt(), flt())
                elif kind == 'c': put(a + o, 'Q', D + obj(COLOR))
                elif kind == 'n': array(a + o, lambda e: put(e, 'Q', string()), 0, rng.randrange(0, 3))
                elif kind == 'a': array(a + o, lambda e: put(e, '2f', rng.uniform(-1, 1), flt()), rng.randrange(3), rng.randrange(1, 5))
                elif kind == 'l': texlist(a + o)
            # the parent link
            how = rng.choice(('none', 'nolink', 'gen', 'null', 'cast0', 'live', 'live', 'live')) if depth < 2 else 'none'
            if how != 'none':
                put(a + 0x10, 'Q', 1)
                if how != 'nolink':
                    link, gen = alloc(0x10), rng.getrandbits(32)
                    put(a + 0x18, 'QI', D + link, gen)
                    o = 0
                    if how != 'null':
                        o, vt = alloc(0x10), alloc(8)
                        put(vt, 'Q', CAST)
                        put(o, 'QQ', D + vt, D + obj(cls, depth + 1) if how == 'live' else 0)
                    put(link, 'QII', D + o if o else 0, 0, gen ^ 1 if how == 'gen' else gen)
            return a
        def handle(cls, always=False):
            if not always and rng.random() < 0.1: return 0
            h = alloc(0x170)
            put(h + 0x164, 'I', rng.randrange(1, 4) + 1)
            if always or rng.random() < 0.9: put(h + 0x150, 'Q', D + obj(cls))
            return D + h
        def idmap(a, value, keys):
            cap = rng.choice((0, 2 * len(keys), 2 * len(keys) + 1, len(keys) + 1))
            slots = [[0, rng.getrandbits(32)] for _ in range(cap)]
            for k in keys:
                if not cap or k == 0 or sum(s[0] != 0 for s in slots) >= cap: continue
                i = k % cap
                while slots[i][0] not in (0, k): i = 0 if i + 1 >= cap else i + 1
                slots[i] = [k, value() & 0xffffffff]
            s = alloc(8 * max(1, cap))
            for i, v in enumerate(slots): put(s + 8 * i, 'II', *v)
            put(a, 'QII', D + s, rng.randrange(0, 12), cap)
        keys = [k for _, k in pool if rng.random() < 0.8]
        M = alloc(0xc00)
        blocks = []
        def block(off, kind, size, members, std430=False):
            vt = alloc(0x30)
            put(vt + 0x28, 'Q', ALIGN)
            data, lay, mt = alloc(size), alloc(8), alloc(12 * members)
            for m in range(members):
                o = 0 if m == 0 else 0x1400 + 0x40 * rng.randrange(8) if off == 0x4f8 else 0x2000 + 0x40 * rng.randrange(8) if off == 0x2d8 else 0x40 * rng.randrange(8)
                if m == 0: o = 4 * rng.randrange(8) if members == 1 else 0
                put(mt + 12 * m, 'IIHBB', rng.getrandbits(32), o, 0, rng.randrange(20), 0)
            put(lay, 'Q', D + mt)
            for i in range(0, size, 4): put(data + i, 'f', 0.5)
            put(M + off, 'QQQQ', D + vt, 0, D + lay, D + data)
            mem[M + off + 0x4b] = rng.choice((0, 8)) | (rng.getrandbits(8) & ~8)
            blocks.append((D + data, size, kind))
        block(0xa8, 0, 0x1900, 1); block(0x130, 1, 0x4c00, 2); block(0x1b8, 2, 0xa600, 2); block(0x250, 3, 0x4100, 1)
        block(0x2d8, 4, 0x6400, 2); block(0x4f8, 5, 0x5800, 2); block(0x580, 6, 0x2000, 1); block(0x610, 6, 0x2000, 1)
        for off, used in ((0x6a0, which in (0, 1, 6, 7)), (0x720, which == 2), (0x7e0, which == 3)):
            idmap(M + off + 8, lambda: rng.choice((rng.randrange(0, 6), rng.randrange(0, 300), -1)), keys)
            cnt = rng.randrange(1, 5) if used else 0
            hs = alloc(8 * max(1, cnt))
            for i in range(cnt): put(hs + 8 * i, 'Q', handle(TEX, which == 2))
            put(M + off + 0x18, 'IIQ', cnt, 0, D + hs)
        def plist(off, cls, cnt, value):
            idmap(M + off, value, keys)
            hs = alloc(8 * max(1, cnt))
            for i in range(cnt): put(hs + 8 * i, 'Q', handle(cls))
            put(M + off + 0x20, 'iIQ', cnt, 0, D + hs)
        nb, nl, nf = (rng.randrange(0, 5) if which == k else 0 for k in (0, 1, 2))
        if which == 0: nl = rng.randrange(0, 4)
        if which in (6, 7): nl = rng.choice((0, 3, 6, 6, 6))
        plist(0x820, BRANCH, nb, lambda: rng.randrange(-1, 6))
        plist(0x880, LEAF, nl, lambda: rng.randrange(-1, 6))
        plist(0x8e0, FLOWER, nf, lambda: rng.choice((rng.randrange(-1, 6), 0x90, 0x1ff)))
        for off in (0x940, 0x9a0): idmap(M + off, lambda: rng.choice((rng.randrange(0, 0x400), -1, -7)), keys)
        hashes = [rng.choice((0, rng.getrandbits(32), rng.randrange(1, 30))) for _ in range(8)]
        for off, lst in ((0xa00, 0x890), (0xa60, 0x830)):
            cnt = rng.randrange(0, 4)
            idmap(M + off, lambda: rng.randrange(-1, 5), [h for h in hashes if rng.random() < 0.8])
            hs = alloc(8 * max(1, cnt))
            for i in range(cnt): put(hs + 8 * i, 'Q', handle(SHAPE))
            put(M + off + 0x20, 'iIQ', cnt, 0, D + hs)
            t = alloc(0x20)
            put(t, '8I', *hashes)
            put(M + lst, 'IIQ', rng.randrange(0, 8), 0, D + t)
        if rng.random() < 0.1:   # past the limits (no such handles)
            for off in (0x828, 0x888, 0x8e8): put(M + off, 'I', 0x200)
        for off, on in ((0xae0, which == 6), (0xb10, which == 7)):
            cnt = rng.randrange(0, 11) if on else 0
            hs = alloc(8 * max(1, cnt))
            for i in range(cnt): put(hs + 8 * i, 'Q', handle(DEFLEAF))
            put(M + off, 'IIQ', cnt, 0, D + hs)
        put(M + 0x244, 'II', rng.choice((0, 3, 0x11d, 0x120)), rng.choice((0, 5, 0x11e, 0x121)))
        ns = rng.randrange(0, 5) if which == 3 else 0
        hs = alloc(8 * max(1, ns))
        for i in range(ns): put(hs + 8 * i, 'Q', handle(SET))
        put(M + 0xbd0, 'IIQ', ns, 0, D + hs)

        size = (top[0] + 15) & ~15
        uc.mem_write(D, bytes(mem))
        uc.mem_write(STK, bytes(0x20000))
        run(FN[which][0], D + M, 0)
        out.write(struct.pack('<QQII', which, D + M, size, len(blocks)))
        for b in blocks: out.write(struct.pack('<QII', *b))
        out.write(bytes(mem[:size]) + bytes(uc.mem_read(D, size)))
    for k, (lo, hi) in FN.items():
        t = [a for a in range(lo, hi, 4) if struct.unpack_from('<I', img, a - B)[0] not in (0, 0xd503201f)]
        print(f'{lo:x}: {len([a for a in t if a in reached])} / {len(t)}', file=sys.stderr)
    tot = [a for lo, hi in FN.values() for a in range(lo, hi, 4) if struct.unpack_from('<I', img, a - B)[0] not in (0, 0xd503201f)]
    print(f'coverage: {len([a for a in tot if a in reached])} / {len(tot)}', file=sys.stderr)
main()
