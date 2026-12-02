# Runs the first part of tera_scene_game_setup (0x82ee2d80 .. 0x82ee3088) under unicorn and writes the cases for
# host_libs.cpp: which endings the terrain's textures have in the stage that runs. Stubs: the cast of a stage parameter
# (an object's word at +8 says whether it works), the release filter, the name's seed and hash (these three log).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/terrain_scene_variants/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: the region before, u32 flag, the two endings (16 bytes each), u32 log count, per entry u32 id,
# u64 argument, u64 result; the region after.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *
B, D, RSIZE, STK, STUB = 0x80000000, 0x10000000, 0x4000, 0x20000000, 0x30000000
FN, MID = 0x82ee2d80, 0x82ee3088
FUN, COMP, OWNER, RES, NAME, PARAMS, LINKS, QUEUE, RING, VT, SCENE = (D, D + 0x40, D + 0x100, D + 0x200, D + 0x400, D + 0x800, D + 0x1800, D + 0x1900,
    D + 0x1a00, D + 0x1b00, D + 0x100000)
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for lo, hi in ((FN, 0x82ee39d0), (0x8083b650, 0x8083b6ac), (0x8083f7c0, 0x8083f81c)):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
        elif w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
rd64 = lambda a: struct.unpack_from('<Q', img, a - B)[0]
struct.pack_into('<Q', img, rd64(0x84c9e8a0) - B, OWNER)
struct.pack_into('<Q', img, rd64(0x84ca0448) - B, QUEUE)
img[rd64(0x84c9e840) - B] = 1                                                 # (the type ids are made)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff), uc.mem_write(B, bytes(img))
for a, n in ((D, RSIZE), (SCENE, 0x4000), (STK, 0x100000), (STUB, 0x1000)): uc.mem_map(a, n)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
X = [UC_ARM64_REG_X0 + i for i in range(8)]
x = lambda i: uc.reg_read(X[i])
st, hits = {}, set()
def stub(uc, a, s, k):
    rng, arg, r = st['rng'], x(0), 0
    if k == 1: r = x(0) if struct.unpack('<I', uc.mem_read(x(0) + 8, 4))[0] else 0
    elif k == 2: arg, r = x(1), rng.choice((0, 1, 1, 1))
    elif k == 3: r = rng.getrandbits(64)
    elif k == 4: arg, r = x(0) ^ x(1), rng.choice((0, rng.getrandbits(64), rng.getrandbits(64)))
    if k != 1: st['log'].append((k, arg, r))
    uc.reg_write(X[0], r); uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
for k, a in {1: STUB + 0x10, 2: STUB + 0x14, 3: STUB + 0x18, 4: 0x80689bf0}.items(): uc.hook_add(UC_HOOK_CODE, stub, begin=a, end=a, user_data=k)
# the parent of a stage parameter (scene_stage_param_parent_b), by the same fields
def parent(uc, a, s, u):
    p = x(0) - 0x10
    has, link, gen = struct.unpack('<QQI', uc.mem_read(p + 0x10, 20))
    r = 0
    if has and link:
        obj, lgen = struct.unpack('<QxxxxI', uc.mem_read(link, 16))
        if lgen == gen and obj and struct.unpack('<I', uc.mem_read(obj + 8, 4))[0]: r = obj
    uc.reg_write(X[0], r); uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
def target(a):
    v = struct.unpack_from('<I', img, a - B)[0] & 0x3ffffff
    return a + ((v ^ 0x2000000) - 0x2000000) * 4
t = next(target(a) for a in range(0x8083b650, 0x8083b6ac, 4) if struct.unpack_from('<I', img, a - B)[0] >> 26 == 0x25)
uc.hook_add(UC_HOOK_CODE, parent, begin=t, end=t)
uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, u: hits.add(a), begin=FN, end=MID - 4)
def text(p):
    b = b''
    while not b.endswith(b'\0'): b += bytes(uc.mem_read(p + len(b), 1))
    return b[:-1]

def main():
    n, rng = int(sys.argv[2]), random.Random(int(sys.argv[3]))
    st['rng'] = rng
    out = open(sys.argv[1], 'wb'); out.write(struct.pack('<I', n))
    for i in range(n):
        m = bytearray(RSIZE)
        def put(f, a, *v): struct.pack_into('<' + f, m, a - D, *v)
        put('Q', FUN + 8, COMP), put('QQ', COMP + 0x48, 1, 2)
        put('Q', OWNER + 0x38, rng.choice((0, RES, RES, RES, RES)))
        put('Qi', RES + 0x38, NAME, 0x20), m.__setitem__(slice(NAME - D, NAME - D + 0x20), rng.randbytes(0x20))
        put('Q', RES + 0x150, rng.choice((0, PARAMS, PARAMS, PARAMS, PARAMS))), put('I', RES + 0x164, rng.choice((0, 0, 1, 5)))
        for j in range(3):
            a = PARAMS + 0x500 * j
            put('QI', a, VT, rng.choice((0, 1, 1, 1, 1, 1)))
            put('QQI', a + 0x10, rng.choice((0, 1, 1, 1)), rng.choice((0, LINKS + 0x20 * j, LINKS + 0x20 * j, LINKS + 0x20 * j)), 7)
            put('Q4xI', LINKS + 0x20 * j, rng.choice((0, PARAMS + 0x500 * (j + 1))) if j < 2 and rng.random() < 0.2 else PARAMS + 0x500 * (j + 1) if j < 2 else 0, rng.choice((7, 7, 7, 8)))
            put('II', a + 0x300, rng.randrange(8), rng.choice((0, 1, 2, 3, 4, 5, 6, 7, 0xffffffff))), put('BB', a + 0x34d, rng.randrange(4), rng.randrange(4))
            for o in (0x383, 0x384, 0x392, 0x393): put('B', a + o, rng.choice((0, 0, 1, 2, 3)))
        put('Q', VT, STUB + 0x10), put('Q', VT + 0x60, STUB + 0x18), put('Q', VT + 0x100 + 0x20, STUB + 0x14)
        put('Q', QUEUE + 0x18, VT + 0x200), put('Q', VT + 0x200, VT + 0x100)
        head = rng.choice((0, 3, 0x7ffffffe)); put('i4xQii', QUEUE + 0x60, 8, RING, head, head - rng.choice((0, 7, 8, 3)))
        uc.mem_write(D, bytes(m)), uc.mem_write(SCENE, bytes(0x4000))
        out.write(bytes(m))
        st['log'] = []
        uc.reg_write(X[0], FUN), uc.reg_write(X[1], SCENE), uc.reg_write(UC_ARM64_REG_SP, STK + 0xf0000)
        uc.ctl_flush_tb()
        uc.emu_start(FN, MID, count=100000)
        assert uc.reg_read(UC_ARM64_REG_PC) == MID
        flag = uc.mem_read(uc.reg_read(UC_ARM64_REG_X29) - 0xc, 1)[0]
        names = [text(p) for p in struct.unpack('<QQ', uc.mem_read(COMP + 0x48, 16))]
        uc.mem_write(COMP + 0x48, bytes(16))
        out.write(struct.pack('<I16s16sI', flag, *names, len(st['log'])))
        for e in st['log']: out.write(struct.pack('<IQQ', *e))
        out.write(bytes(uc.mem_read(D, RSIZE)))
    print('coverage: %d / %d' % (len(hits), (MID - FN) // 4), file=sys.stderr)
main()
