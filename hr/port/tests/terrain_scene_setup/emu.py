# Runs tera_scene_game_setup 0x82ee2d80 under unicorn and writes the cases for host_libs.cpp. The search for the
# stage's two name endings (its first part) is cut short by a null stage manager, and its results are put in at
# 0x82ee3088. Logging stubs: the locks, f_80a33220 (the descriptor's texture sizes), the run-time casts of the stages
# and the resource types, f_80477250 and tera_scene_view_setup.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/terrain_scene_setup/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: the two endings' addresses, u32 flag, u32 mode, the region before and after, u32 log count,
# per entry u32 id, 2 u64 arguments, u64 result.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *
B, D, RSIZE, STK, STUB = 0x80000000, 0x10000000, 0x9000, 0x20000000, 0x30000000
END = STUB + 0x800
SCENE, FUN, COMP, ACTOR, PARTS, LINK, OWNER, CARRIER = D, D + 0x3500, D + 0x3540, D + 0x3600, D + 0x3c00, D + 0x3c80, D + 0x3d00, D + 0x3f00
DESCS, DPTRS, ENTRIES, VIEW, STAGES, SPTRS, TYPES, STRS, VT = (D + 0x4000, D + 0x5000, D + 0x5100, D + 0x5400, D + 0x5a00,
                                                             D + 0x7000, D + 0x7100, D + 0x7400, D + 0x7800)
FN, FN_END, MID = 0x82ee2d80, 0x82ee39d0, 0x82ee3088
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for a in range(FN, FN_END, 4):
    w = struct.unpack_from('<I', img, a - B)[0]
    if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
    elif w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
rd64 = lambda a: struct.unpack_from('<Q', img, a - B)[0]
struct.pack_into('<Q', img, rd64(0x84c9e8a0) - B, VT + 0x100)       # the stage manager: no stage (+0x38 null)
struct.pack_into('<Q', img, rd64(0x84c9e740) - B, VT + 0x200)       # (+0x2e9: the setup's mode)
img[rd64(0x84ca7bf8) - B] = 1
img[rd64(0x84cd90c8) - B] = 1
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
for a, n in ((D, RSIZE), (STK, 0x100000), (STUB, 0x1000)): uc.mem_map(a, n)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
X = [UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2]
x = lambda i: uc.reg_read(X[i])
st, hits = {}, set()
def stub(uc, a, s, k):
    r, args = 0, (x(0), 0)
    if k in (5, 6): r = st['rng'].choice((0, x(0), x(0)))
    if k == 7: args = (x(0), x(1) & 1)
    if k == 8: args = (x(0) if False else x(1), x(2) & 0xffffffff)
    st['log'].append((k, args, r))
    if k in (5, 6): uc.reg_write(X[0], r)
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
for k, a in {1: 0x83c62460, 2: 0x83c62470, 4: 0x80a33220, 5: STUB + 0x10, 6: STUB + 0x14, 7: 0x80477250, 8: 0x80a39c40}.items():
    uc.hook_add(UC_HOOK_CODE, stub, begin=a, end=a, user_data=k)
def memcpy(uc, a, s, u):
    n = uc.reg_read(X[2])
    if n: uc.mem_write(x(0), bytes(uc.mem_read(x(1), n)))
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
uc.hook_add(UC_HOOK_CODE, memcpy, begin=0x83c62370, end=0x83c62370)
def mid(uc, a, s, u):
    uc.mem_write(COMP + 0x48, struct.pack('<QQ', *st['names']))
    uc.mem_write(uc.reg_read(UC_ARM64_REG_X29) - 0xc, struct.pack('<I', st['flag']))
uc.hook_add(UC_HOOK_CODE, mid, begin=MID, end=MID)
uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, u: hits.add(a), begin=MID, end=FN_END - 4)

def main():
    n, rng = int(sys.argv[2]), random.Random(int(sys.argv[3]))
    st['rng'] = rng
    out = open(sys.argv[1], 'wb'); out.write(struct.pack('<I', n))
    for i in range(n):
        m = bytearray(rng.getrandbits(8) for _ in range(0x100)) * (RSIZE // 0x100)
        def put(f, a, *v): struct.pack_into('<' + f, m, a - D, *v)
        kinds = [0x01, 0x8a, 0x92, 0x9a, 0x00, 0x08]
        rng.shuffle(kinds)
        put('iiQ', SCENE + 0x80, 6, 0, DPTRS)
        for j in range(6):
            a = DESCS + 0x1d0 * j
            put('Q', DPTRS + 8 * j, a)
            put('BB', a, kinds[j], j)
            put('BBB', a + 10, *(rng.choice((0, 1, 8, 0x8a, 7)) for _ in range(3)))
            put('Q', a + 0x38, rng.choice((0, TYPES + 0x40 * j)))
            put('Q', TYPES + 0x40 * j, VT + 0x20)
            put('QI', a + 0x80, a + 0x8c, 8)
        for o in (0x18, 0x1c, 0x20, 0x24, 0x28, 0x2c, 0x30, 0x34, 0x38, 0x3c, 0x40): put('f', SCENE + o, rng.uniform(-100, 100))
        if rng.random() < 0.3: put('fff', SCENE + 0x3c, 10.0, 60.0, 0.0), put('f', SCENE + 0x28, 50.0)
        put('B', SCENE + 0x1e20, rng.choice((0, 1, 5, 0xff, 0xfe)))
        nv = rng.choice((1, 2, 3))
        put('iiQ', SCENE + 0x1e28, nv, 0, ENTRIES)
        for j in range(3): put('Q', ENTRIES + 0xf8 * j + 8, VIEW)
        ns = rng.randrange(5)
        put('iiQ', VIEW + 0xf0, ns, 0, SPTRS)
        for j in range(4):
            s = STAGES + 0x500 * j
            put('Q', SPTRS + 8 * j, 0 if False else s)
            put('Q', s, VT + 0x40), put('I', s + 0x10, rng.choice((0x24950135, 5)))
            put('iiQ', s + 0x400, 8, rng.randrange(3), s + 0x480), put('B', s + 0x420, rng.choice((0, 0, 1)))
        put('Q', VT + 0x20, STUB + 0x14), put('Q', VT + 0x40, STUB + 0x10)
        put('Q', VT + 0x138, 0), put('B', VT + 0x200 + 0x2e9, rng.randrange(2))
        put('Q', FUN + 8, COMP), put('QQ', FUN + 0x10, STRS + 0x300, STRS + 0x308)
        name = rng.choice((b'HyruleField_02', b'hyrulefield_02', b'HyruleField_0', b'HyruleField_021', b'Lake', b''))
        put('QI', STRS + 0x300, STRS + 0x320, rng.randrange(4)), put('32s', STRS + 0x320, name)
        for j, t in enumerate((b'', b'child', b'adult2', b'a_long_variant')): put('16s', STRS + 0x10 * j, t)
        put('Q', COMP + 0x18, ACTOR)
        put('B', ACTOR + 0x519, rng.getrandbits(8))
        cut = rng.randrange(6)
        put('Q', ACTOR + 0x270, PARTS if cut != 0 else 0), put('Q', PARTS + 0x50, LINK if cut != 1 else 0)
        put('Q', LINK + 0x20, OWNER if cut != 2 else 0), put('Q', OWNER + 0x180, CARRIER if cut != 3 else 0)
        put('3f', ACTOR + 0x2ec, *(rng.uniform(-900, 900) for _ in range(3)))
        put('3f', CARRIER + 0x10, *(rng.uniform(-900, 900) for _ in range(3)))
        st['names'] = [STRS + 0x10 * rng.randrange(4) for _ in range(2)]
        st['flag'] = rng.randrange(2)
        st['log'] = []
        uc.mem_write(D, bytes(m))
        uc.reg_write(X[0], FUN), uc.reg_write(X[1], SCENE)
        uc.reg_write(UC_ARM64_REG_SP, STK + 0xf0000), uc.reg_write(UC_ARM64_REG_X30, END)
        uc.ctl_flush_tb(); uc.emu_start(FN, END)
        assert uc.reg_read(UC_ARM64_REG_PC) == END
        mode = 1 if m[VT - D + 0x200 + 0x2e9] == 0 else 0
        out.write(struct.pack('<QQII', *st['names'], st['flag'], mode) + bytes(m) + bytes(uc.mem_read(D, RSIZE)) + struct.pack('<I', len(st['log'])))
        for k, a, r in st['log']: out.write(struct.pack('<I3Q', k, *a, r))
    print('coverage: %d / %d' % (len(hits), (FN_END - MID) // 4), file=sys.stderr)
main()
