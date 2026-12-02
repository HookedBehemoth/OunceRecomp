# Runs the engine's binds by name under unicorn and writes the cases for host_libs.cpp: 0 cull_ubo_bind_named 0x80583170
# (with program_uniform_locations_resolve 0x80655ea0 and ubo_object_bind_uniform 0x8029f590), 1 cull_header_bind_named
# 0x805848d0, 2 cull_list_bind_named 0x80585c40; and the mesh draw's
# binds by a name's index: 3 f_801a4dd0 (a uniform block), 4 mesh_bind_name4 0x801a2d70 (a list), 5 mesh_bind_name5 0x801a6a40, on random programs (every kind, stage mask and reflection table), block
# names (with "[n]", cut at 0x3f characters, "[" first), location words and blocks (uniform, storage or unknown virtuals).
# Stubbed and logged: the program's pending work f_80654d70, the NVN binds, the unknown virtuals. The lock's sleep clears
# the lock words, as their owner would; inline NVN commands off.
# File: u32 n; per case: u32 which, u32 hint, u64 program, u64 name, u64 object, u32 size, the memory, u32 logs,
# per log {u32 kind (0 update, 1 uniform, 2 storage, 3 unknown bind, 4 unknown alignment), u32 stage, u32 slot, u64 address, u64 size}.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/foliage_bind/emu.py <cases.bin> [n] [seed]
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG, B = 'work/re/oot/export/image.bin', 0x80000000
img = bytearray(open(IMG, 'rb').read())
for lo, hi in ((0x801a2d00, 0x801a7300), (0x80583000, 0x80587000), (0x80655e00, 0x80656420), (0x8029f500, 0x802a0000), (0x8353e500, 0x8353e700)):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w == 0xd503237f: struct.pack_into('<I', img, a - B, 0xd503201f)
        if w == 0xd50323ff: struct.pack_into('<I', img, a - B, 0xd503201f)
        if w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
def rimg(a): return struct.unpack_from('<Q', img, a - B)[0]
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (max(len(img), 0x05800000) + 0xffff) & ~0xffff); uc.mem_write(B, bytes(img))
D, STK, STOP = 0x10000000, 0x20000000, 0x30000000
uc.mem_map(D, 0x10000); uc.mem_map(STK, 0x20000); uc.mem_map(STOP, 0x1000)
UBO, SSB, BIND, ALIGN = STOP + 0x10, STOP + 0x20, STOP + 0x30, STOP + 0x40
for slot, f in ((0x84cadb38, UBO), (0x84cadb40, SSB)): uc.mem_write(rimg(slot), struct.pack('<Q', f))
uc.mem_write(rimg(0x84ca2dd8), bytes(4))
def x(n): return uc.reg_read(UC_ARM64_REG_X0 + n)
def cstr(a):
    b = bytes(uc.mem_read(a, 0x100))
    return b[:b.index(0)]
log, P = [], [0]
def stub(uc, a, sz, ud):
    r = x(0)
    if a == 0x83c62370: uc.mem_write(x(0), bytes(uc.mem_read(x(1), x(2))))
    elif a == 0x83c61ef0: r = 0 if cstr(x(0)) == cstr(x(1)) else 1
    elif a == 0x80654d70: log.append((0, 0, 0, 0, 0))
    elif a == 0x80e5a5c0: r = 0
    elif a == 0x809667e0:   # the owner lets go of the locks it holds
        for o in (0x10, 0x14):
            if uc.mem_read(P[0] + o + 3, 1)[0] & 0x80: uc.mem_write(P[0] + o, bytes(4))
    elif a in (UBO, SSB): log.append((1 if a == UBO else 2, x(1) & 0xffffffff, x(2) & 0xffffffff, x(3), x(4)))
    elif a == BIND: log.append((3, x(2) & 0xffffffff, x(3) & 0xffffffff, x(4), x(5)))
    elif a == ALIGN:
        log.append((4, 0, 0, 0, 0))
        r = 0x40
    uc.reg_write(UC_ARM64_REG_X0, r)
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
for a in (0x83c62370, 0x83c61ef0, 0x80654d70, 0x80e5a5c0, 0x809667e0, UBO, SSB, BIND, ALIGN): uc.hook_add(UC_HOOK_CODE, stub, begin=a, end=a)
FN = ((0x80583170, 0x80583d84), (0x805848d0, 0x80585a64), (0x80585c40, 0x80586fd4), (0x801a4dd0, 0x801a5cf0), (0x801a2d70, 0x801a3cfc), (0x801a6a40, 0x801a7a50), (0x80655ea0, 0x80656254), (0x80656260, 0x8065641c))
reached = set()
for lo, hi in FN: uc.hook_add(UC_HOOK_BLOCK, lambda uc, a, sz, ud: reached.update(range(a, a + sz, 4)), begin=lo, end=hi - 1)
NAMES = [b'UboCtx', b'SsboGather', b'SsboNodeTree', b'Arr', b'Arr[0]', b'x' * 0x3f, b'x' * 0x40, b'']
ASK = NAMES + [b'Arr[3]', b'Arr[', b'[', b'UboCtx[12]', b'x' * 0x3f + b'[1]', b'x' * 0x45 + b'[1]', b'None', b'None[2]']
def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 3000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    for case in range(n):
        which = rng.randrange(6)
        mem, top = bytearray(0x8000), [0x100]
        def alloc(k):
            a = (top[0] + 15) & ~15
            top[0] = a + k
            return a
        def put(a, fmt, *v): struct.pack_into('<' + fmt, mem, a, *v)
        def string(s):
            a = alloc(len(s) + 1); mem[a:a + len(s)] = s
            return D + a
        pr, holder = alloc(0x170), alloc(0x200)
        P[0] = D + pr
        kind = rng.randrange(4)
        mem[pr + 0x21] = kind
        put(pr + 0x168, 'H', rng.choice((0x1ff, 0x1ff, 0x1e7, rng.getrandbits(16), 0)))
        for k in range(2): put(pr + 0x10 + 4 * k, 'I', rng.choice((0, 0, 0, 0, 0x80000000, 5, 0x80000004)))
        density = rng.choice((0.2, 0.6, 1.0))
        for s in range(3):
            if rng.random() < 0.15: continue
            t = alloc(0x2c)
            put(pr + 0x88 + 0x10 * s, 'Q', D + t)
            for o in (0x14, 0x20):
                c = rng.randrange(0, 6)
                e = alloc(0x10 * max(1, c))
                for k in range(c):
                    put(e + 16 * k, 'Qi', string(rng.choice(NAMES)), rng.choice((0, 1, 5, 12, 0x7f, 0xff, 0x1ff, -1, -1) if density < 0.5 else (0, 1, 5, 12, 31)))
                put(t + o, 'IQ', c, D + e)
        nu = rng.choice((0, 1, 3))
        ul = alloc(0x40)
        for k in range(4): put(ul + 16 * k, 'I', rng.choice((0xffffffff, 0xffffffff, 0xffffff00 | k, 0xff03ff02, 0xfe020100, 0xfdffff05, 0xfcffff03, 0xfbffff04)))
        put(pr + 0x48, 'IIQ', nu, 0, D + ul)
        put(holder + 0xd8, 'Q', D + alloc(0x20))
        vt = alloc(0x60)
        put(vt + 0x28, 'Q', rng.choice((0x8002a580, 0x80365940, ALIGN)))
        put(vt + 0x50, 'Q', rng.choice((0x8353e5d0, 0x834bc160, BIND)))
        arr = alloc(0x90 * 3)
        for k in range(3):
            b = arr + 0x90 * k
            put(b, 'Q', D + vt)
            put(b + 0x40, 'I', rng.choice((0, 0x10, 0x40, 0x123, 0x8000)))
            put(b + 0x48, 'HBB', rng.choice((1, 2, 7)), rng.choice((1, 2, 0x12)), rng.getrandbits(8))
            put(b + 0x80, 'QI', rng.getrandbits(36), rng.choice((0x10, 0x40, 0x100)))
        li = alloc(0x28)
        put(li + 0x10, 'IIIIQ', rng.randrange(4), 0, rng.randrange(1, 4), 0, D + arr)
        obj = D + (li if which in (2, 4) else arr)
        name = string(rng.choice(ASK))
        hint = rng.randrange(5)
        if which >= 3:
            element = rng.choice((0, 0, 1, 3, -1))
            record, program, tables = alloc(0x20), alloc(0x10), alloc(0x10)
            put(record + 0x10, 'Q', D + program), put(program + 8, 'Q', D + tables)
            for k in range(2):
                words = alloc(0x40)
                put(tables + 8 * k, 'Q', D + words)
                for w in range(14): put(words + 4 * w, 'I', rng.choice((0xffffffff, 0xffffff05, 0xff03ff02, 0xff04ffff, 0xffff07ff, 0xff010203, 0xfe020100, 0xfeffff06, 0xfeff08ff, 0xfdffff05, 0xfdffffff, 0xfcffff03, 0xfbffff04, 0xfbffffff, 0xfb030201, 0x00010203)))
            name, hint = D + record, rng.randrange(-1, 12)
        uc.mem_write(D, bytes(mem)); log.clear()
        args = (D + holder, D + pr, name) + ((hint, obj, 0) if which == 0 else (obj, 0))
        if which >= 3: args = (D + holder, name, hint & 0xffffffff, obj, element & 0xffffffff)
        for k, v in enumerate(args): uc.reg_write(UC_ARM64_REG_X0 + k, v)
        uc.reg_write(UC_ARM64_REG_SP, STK + 0x18000); uc.reg_write(UC_ARM64_REG_X30, STOP)
        try: uc.emu_start(FN[which][0], STOP, count=200000)
        except UcError:
            print(hex(uc.reg_read(UC_ARM64_REG_PC)), hex(uc.reg_read(UC_ARM64_REG_X30)), file=sys.stderr); raise
        assert uc.reg_read(UC_ARM64_REG_PC) == STOP
        out.write(struct.pack('<IIQQQI', which, hint & 0xffffffff, D + pr if which < 3 else element & 0xffffffff, name, obj, len(mem)) + bytes(mem) + struct.pack('<I', len(log)))
        for l in log: out.write(struct.pack('<IIIQQ', *l))
    tot = 0
    hit = 0
    for lo, hi in FN:
        t = [a for a in range(lo, hi, 4) if struct.unpack_from('<I', img, a - B)[0] not in (0, 0xd503201f)]
        h = [a for a in t if a in reached]
        tot += len(t); hit += len(h)
        print(f'{lo:x}: {len(h)} / {len(t)}', file=sys.stderr)
    print(f'coverage: {hit} / {tot}', file=sys.stderr)
main()
