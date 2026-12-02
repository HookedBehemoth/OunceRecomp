# Writes the cases for host_libs.cpp (what is tested and what is stubbed: its head comment).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/terrain_scene_list/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: the region before, u32 log count, per entry u32 id, u64 x 4 arguments; the region after.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *
B, D, RSIZE, STK, STUB = 0x80000000, 0x10000000, 0x3000, 0x20000000, 0x30000000
FN, END = 0x80b0cb80, 0x80b0cd10
LIST, ITEMS, SCENES, NAMES, ARG, SYS, HEAD, LISTENERS, VT = D, D + 0x400, D + 0x500, D + 0x900, D + 0xa00, D + 0xb00, D + 0x1800, D + 0x1900, D + 0x2000
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff), uc.mem_write(B, bytes(img))
for a, n in ((D, RSIZE), (STK, 0x100000), (STUB, 0x1000)): uc.mem_map(a, n)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
X = [UC_ARM64_REG_X0 + i for i in range(29)] + [UC_ARM64_REG_X29, UC_ARM64_REG_X30]
x = lambda i: uc.reg_read(X[i])
st, hits = {}, set()
def stub(uc, a, s, k):
    args = [x(0), 0, 0, 0]
    if args[0] >= 0x84eb7f10 and args[0] < 0x84eb7f80: args[0] += HEAD - 0x84eb7f10
    if k == 3: uc.reg_write(X[0], st['set'])
    elif k == 4: args[1] = x(1)
    elif k == 5: args[1:] = [x(1), x(2), x(3) & 0xff]
    st['log'].append((k, *args))
    uc.reg_write(UC_ARM64_REG_PC, x(30))
for k, a in {1: 0x83c62460, 2: 0x83c62470, 3: STUB + 0x10, 4: STUB + 0x14, 5: 0x809dc340}.items(): uc.hook_add(UC_HOOK_CODE, stub, begin=a, end=a, user_data=k)
uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, u: hits.add(a), begin=FN, end=END - 4)

def main():
    n, rng = int(sys.argv[2]), random.Random(int(sys.argv[3]))
    out = open(sys.argv[1], 'wb'); out.write(struct.pack('<I', n))
    for i in range(n):
        m = bytearray(RSIZE)
        def put(f, a, *v): struct.pack_into('<' + f, m, a - D, *v)
        count = rng.randrange(7)
        put('iiQ', LIST + 0x2c8, count, rng.choice((count, 7, 7)), ITEMS), put('Q', LIST + 0x270, rng.getrandbits(40))
        for j in range(8):
            put('20s', NAMES + 0x20 * j, rng.choice((b'Field', b'Field', b'Fiel', b'Dungeon', b'')))
            put('IHBB', SCENES + 0x80 * j, rng.getrandbits(32), rng.choice((0, 0x100, 0x200, 0x500, 0xff00, 0x7f00)) | rng.getrandbits(8), 1, 2)
            put('Q', SCENES + 0x80 * j + 0x48, NAMES + 0x20 * rng.randrange(8))
        for j in range(count): put('Q', ITEMS + 8 * j, SCENES + 0x80 * j)
        put('B', ARG + 0x33, rng.randrange(4)), put('B', ARG + 0x35, rng.getrandbits(8)), put('Q', ARG + 0x38, VT)
        put('QQ', VT, STUB + 0x14, STUB + 0x10)
        put('Q', SYS + 0x68, rng.getrandbits(40)), put('I', SYS + 0xaa8, rng.choice((0, 4, 4, 0xfb, 0xff)))
        ls = [LISTENERS + 0x40 * j for j in range(rng.randrange(4))]
        ns = [HEAD] + [a + 0x10 for a in ls]
        real = lambda a: 0x84eb7f10 if a == HEAD else a
        for k, a in enumerate(ns): put('QQ', a, ns[k - 1], ns[(k + 1) % len(ns)])
        put('Ii', HEAD + 0x10, len(ls), 0x10)
        for a in ls: put('Q', a + 8, VT)
        st['set'], st['log'] = rng.choice((0, 1, 2, 3)), []
        uc.mem_write(D, bytes(m)), out.write(bytes(m))
        # the engine's list head is a global: its copy at HEAD is what the host walks
        uc.mem_write(0x84eb7f10, struct.pack('<QQIi', real(ns[-1]), real(ns[1 % len(ns)]), len(ls), 0x10))
        for k, a in enumerate(ns[1:], 1): uc.mem_write(a, struct.pack('<QQ', real(ns[k - 1]), real(ns[(k + 1) % len(ns)])))
        uc.reg_write(UC_ARM64_REG_SP, STK + 0x80000)
        uc.mem_write(STK + 0x1000, struct.pack('<Q', SYS))
        for r, v in ((19, LIST), (20, ARG), (21, SCENES + 0x380), (23, STK + 0x1000)): uc.reg_write(X[r], v)
        uc.ctl_flush_tb()
        uc.emu_start(FN, END, count=100000)
        assert uc.reg_read(UC_ARM64_REG_PC) == END
        for k, a in enumerate(ns): uc.mem_write(a, bytes(m[a - D:a - D + 16]))
        out.write(struct.pack('<I', len(st['log'])))
        for e in st['log']: out.write(struct.pack('<I4Q', *e))
        out.write(bytes(uc.mem_read(D, RSIZE)))
    print('coverage: %d / %d' % (len(hits), (END - FN) // 4), file=sys.stderr)
main()
