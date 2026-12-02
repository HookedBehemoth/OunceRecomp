# Writes the cases for host_libs.cpp (what is tested and what is stubbed: its head comment).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/terrain_scene_materials/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: the region before, u32 kind, u32 log count, per entry u32 id, u64 x 3 arguments, u64 result; the
# region after.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *
B, D, RSIZE, STK, STUB = 0x80000000, 0x10000000, 0xa000, 0x20000000, 0x30000000
SCENE, SLOTS, UNIT, FILE, TABLE, RECS, LAYERS, TEXS, VIEWS, SYS, VT = (D, D + 0x3500, D + 0x3600, D + 0x4a00, D + 0x4b00, D + 0x4e00, D + 0x7000, D + 0x7300,
    D + 0x7500, D + 0x7800, D + 0x8400)
MAN = D + 0x9000 - 0x7aa0                                  # (only its scene table, at D + 0x9000, and what follows)
SPANS = ((0x80a35a9c, 0x80a35c7c), (0x80a35828, 0x80a35944))
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for lo, hi in SPANS + ((0x80a34620, 0x80a34640), (0x83ac67a0, 0x83ac680c), (0x80a35f68, 0x80a36000)):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
        elif w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
rd64 = lambda a: struct.unpack_from('<Q', img, a - B)[0]
struct.pack_into('<Q', img, 0x84eb0cf8 - B, SYS)
img[rd64(0x84cac560) - B] = 1                              # (the type id is made)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff), uc.mem_write(B, bytes(img))
for a, n in ((D, RSIZE), (STK, 0x100000), (STUB, 0x1000)): uc.mem_map(a, n)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
X = [UC_ARM64_REG_X0 + i for i in range(29)] + [UC_ARM64_REG_X29, UC_ARM64_REG_X30]
x = lambda i: uc.reg_read(X[i])
st, hits = {}, set()
def stub(uc, a, s, k):
    args, r = [x(0), 0, 0], 0
    if k == 3: r = st['cast']
    elif k == 4: args[1] = x(1) & 0xffffffff
    elif k == 5: args[1], r = x(1) & 0xffffffff, TEXS
    elif k == 7: args[1], args[2] = x(1), uc.reg_read(UC_ARM64_REG_S0)
    st['log'].append((k, *args, r))
    if k in (3, 5): uc.reg_write(X[0], r)
    uc.reg_write(UC_ARM64_REG_PC, x(30))
for k, a in {1: 0x83c62460, 2: 0x83c62470, 3: STUB + 0x10, 4: STUB + 0x14, 5: STUB + 0x18, 6: 0x80a33720, 7: 0x80a3a2d0}.items():
    uc.hook_add(UC_HOOK_CODE, stub, begin=a, end=a, user_data=k)
for lo, hi in SPANS: uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, u: hits.add(a), begin=lo, end=hi - 4)

def main():
    n, rng = int(sys.argv[2]), random.Random(int(sys.argv[3]))
    out = open(sys.argv[1], 'wb'); out.write(struct.pack('<I', n))
    for i in range(n):
        m = bytearray(RSIZE)
        def put(f, a, *v): struct.pack_into('<' + f, m, a - D, *v)
        kind = i % 2
        put('I', SCENE, rng.getrandbits(32) & ~0x20000 | rng.choice((0, 0, 0x20000))), put('H', SCENE + 4, rng.getrandbits(16))
        put('B', SCENE + 0x1e20, rng.randrange(256))
        for j in range(128): put('I6f', SCENE + 0x1e68 + 0x1c * j, rng.getrandbits(8), *[rng.uniform(-9, 9) for _ in range(6)])
        put('Q', SCENE + 0x78, rng.choice((0, SLOTS, SLOTS, SLOTS)))
        active = [rng.choice((0, 1, 1)) for _ in range(3)]
        for j in range(3):
            put('Q', SLOTS + 8 * j, (UNIT if j == 0 else VIEWS + 0x200 + 0x20 * j) if rng.random() < 0.8 else 0)
            put('Q', (UNIT if j == 0 else VIEWS + 0x200 + 0x20 * j) + 0x10, active[j])
        have = rng.choice((0, 1, 5, 127, 128))
        put('Q', UNIT, VT), put('I', UNIT + 0x568, have), put('Q', UNIT + 0x588, LAYERS), put('Q', LAYERS + 8, LAYERS + 0x10)
        for j in range(128): put('I', LAYERS + 0x10 + 4 * j, rng.getrandbits(8))
        put('Q', VT, STUB + 0x10), put('Q', VT + 0x58, STUB + 0x18), put('Q', VT + 0x70, STUB + 0x14)
        put('Qi', TEXS, TEXS + 0x20, 1), put('Q', TEXS + 0x38, TEXS + 0x60), put('Q', TEXS + 0x68, TEXS + 0x100), put('Q', TEXS + 0x140, TEXS + 0x80)
        put('I', TEXS + 0x80 + 0x24, rng.choice((1, 512, 2048)))
        count = rng.choice((0, 1, 5, 127))
        put('I', FILE + 0x34, count), put('i', FILE + 0x74, TABLE - FILE - 0x74)
        for j in range(127):
            put('i', TABLE + 4 * j, RECS + 0x40 * j - TABLE - 4 * j)
            put('I', RECS + 0x40 * j, j), put('3f', RECS + 0x40 * j + 0x30, *[rng.uniform(0, 1) for _ in range(3)])
        views = rng.randrange(3)
        put('iiQ', SCENE + 0x1e28, views, 0, VIEWS)
        for j in range(views): put('Q', VIEWS + 0xf8 * j + 8, 0x1000 + j)
        put('Q', SYS + 0x80, MAN), put('I', SYS + 0xaa8, rng.choice((0, 0, 1)) if m[SLOTS + 3 - D] else 0)   # (the editor needs the first slot)
        for j in range(16): put('Q', MAN + 0x7aa0 + 8 * j, rng.choice((0, SCENE))), put('II', MAN + 0x7b20 + 8 * j, 77, 88)
        st['cast'], st['log'] = rng.choice((0, UNIT, UNIT, UNIT)), []
        uc.mem_write(D, bytes(m)), out.write(bytes(m))
        sp = STK + 0x80000
        uc.reg_write(UC_ARM64_REG_SP, sp)
        for r in range(29): uc.reg_write(X[r], 0)
        if kind == 0:
            for r, v in ((19, SCENE), (28, FILE + 0x10), (24, 0x84eb0cf8)): uc.reg_write(X[r], v)
        else:
            for r, v in ((19, SCENE), (22, 0x84eb0cf8)): uc.reg_write(X[r], v)
        uc.ctl_flush_tb()
        try: uc.emu_start(SPANS[kind][0], SPANS[kind][1], count=200000)
        except UcError as e: print('case', i, 'kind', kind, e, 'pc %x' % uc.reg_read(UC_ARM64_REG_PC), [hex(x(r)) for r in (0, 8, 9, 10, 11, 20, 22)], file=sys.stderr); raise
        assert uc.reg_read(UC_ARM64_REG_PC) == SPANS[kind][1], '%x' % uc.reg_read(UC_ARM64_REG_PC)
        out.write(struct.pack('<II', kind, len(st['log'])))
        for e in st['log']: out.write(struct.pack('<I4Q', *e))
        out.write(bytes(uc.mem_read(D, RSIZE)))
    print('coverage: %d / %d' % (len(hits), sum(h - l for l, h in SPANS) // 4), file=sys.stderr)
main()
