# Runs the terrain tile load 0x80c17040 under unicorn and writes the cases for host_libs.cpp. Logging stubs: the locks, the descriptor's
# copy f_83a70b20, the node search by serial f_83a74030, zstd f_8010b380 (it writes the file's unpacked content), the texels' decoder
# f_80eb8460, the resource type's virtual calls. The end that makes the texture (from 0x80c176ac on) is one stub too.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/terrain_tile_load/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: the region before, u64 w0, u32 log count, per entry u32 id, 4 x u64 arguments, u64 result; the region after.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *
B, D, RSIZE, STK, STUB = 0x80000000, 0x10000000, 0x14000, 0x20000000, 0x30000000
END = STUB + 0x800
MAN, SCENE, NODES, DESC, KEY, LOAD, DATA, FILE, CPU, GPU, OUT, SYS, TYPE, MISC, PLAIN, WORK = (D, D + 0x8000, D + 0xb400, D + 0xb600, D + 0xb800, D + 0xb900, D + 0xba00,
    D + 0xc000, D + 0xd000, D + 0xe000, D + 0xf000, D + 0x10000, D + 0x10c00, D + 0x10d00, D + 0x11000, 0x18000000)
FN, FN_END = 0x80c17040, 0x80c17c14
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for a in range(FN, FN_END, 4):
    w = struct.unpack_from('<I', img, a - B)[0]
    if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
    elif w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
struct.pack_into('<Q', img, 0x84eb0cf8 - B, SYS)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff), uc.mem_write(B, bytes(img))
for a, n in ((D, RSIZE), (STK, 0x100000), (STUB, 0x1000), (WORK, 0x30000)): uc.mem_map(a, n)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
X = [UC_ARM64_REG_X0 + i for i in range(8)]
x = lambda i: uc.reg_read(X[i])
w = lambda i: x(i) & 0xffffffff
st, hits = {}, set()
def stub(uc, a, s, k):
    rng, r, args = st['rng'], None, (0, 0, 0, 0)
    if k in (1, 2): args = (x(0), 0, 0, 0)
    elif k == 3:
        m = bytearray(uc.mem_read(x(1), 0x40)); m[1] = uc.mem_read(x(0) + 1, 1)[0]
        uc.mem_write(x(0), bytes(m)); args = (x(1), 0, 0, 0)
    elif k == 4: r = st['found']; args = (x(0), w(1), r, 0)
    elif k == 5: uc.mem_write(x(1), bytes(uc.mem_read(PLAIN, 0x800))); args, r = (x(1), w(2), x(3), w(4)), 0
    elif k == 6: r = rng.randrange(2); args = (x(0), x(1), w(2), w(3))
    elif k == 7: r = rng.randrange(2); args = (x(1), x(2), w(3), w(4))
    elif k == 8: r = rng.randrange(2); args = (0, 0, 0, 0)
    elif k == 9: args = (x(1), w(2), x(3), w(4))
    elif k == 10: args = (0, 0, 0, 0)
    elif k == 11: args = (uc.reg_read(UC_ARM64_REG_X23), 0, 0, 0)
    st['log'].append((k, args, r or 0))
    if r is not None: uc.reg_write(X[0], r)
    uc.reg_write(UC_ARM64_REG_PC, 0x80c17b6c if k == 11 else uc.reg_read(UC_ARM64_REG_X30))
for k, a in {1: 0x83c62460, 2: 0x83c62470, 3: 0x83a70b20, 4: 0x83a74030, 5: 0x8010b380, 6: 0x80eb8460, 7: STUB + 0x10, 8: STUB + 0x14, 9: STUB + 0x18,
             10: STUB + 0x1c, 11: 0x80c176ac}.items():
    uc.hook_add(UC_HOOK_CODE, stub, begin=a, end=a, user_data=k)
def ret(): uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
def memcpy(uc, a, s, u):
    if x(2): uc.mem_write(x(0), bytes(uc.mem_read(x(1), x(2))))
    ret()
def memset(uc, a, s, u): uc.mem_write(x(0), bytes([x(1) & 255]) * x(2)); ret()
uc.hook_add(UC_HOOK_CODE, memcpy, begin=0x83c62370, end=0x83c62370), uc.hook_add(UC_HOOK_CODE, memset, begin=0x83c62360, end=0x83c62360)
uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, u: hits.add(a), begin=FN, end=0x80c176a8)

def content(rng):
    m = bytearray(rng.randbytes(0x800))
    m[8] = rng.choice((0, 0x80, 0x80)) | rng.getrandbits(7); m[0xc] = rng.randrange(3)
    m[0x1a], m[0x1b] = rng.choice((1, 1, 1, 2)), rng.choice((5, 5, 5, 6))
    for o, at in ((0x1c, 0x100), (0x24, 0x300), (0x2c, 0x500)):
        some = rng.random() < 0.75
        struct.pack_into('<iI', m, o, at - o if some else 0, rng.randrange(1, 0x100) if some else 0)
    if struct.unpack_from('<i', m, 0x1c)[0] == 0: struct.pack_into('<iI', m, 0x1c, 0x100 - 0x1c, rng.randrange(0, 0x100))
    return m

def main():
    n, rng = int(sys.argv[2]), random.Random(int(sys.argv[3]))
    st['rng'] = rng
    out = open(sys.argv[1], 'wb'); out.write(struct.pack('<I', n))
    for i in range(n):
        m = bytearray(RSIZE)
        def put(f, a, *v): struct.pack_into('<' + f, m, a - D, *v)
        bad = lambda: rng.random() < 0.06
        scene_id, serial = rng.getrandbits(16), rng.getrandbits(16)
        put('H', MAN + 0x7fc0, serial ^ bad()), put('Q', MAN + 0x7aa0 + 8 * (scene_id & 15), SCENE)
        put('H', SCENE + 4, scene_id ^ (0x100 if bad() else 0))
        for j in range(16): put('II', MAN + 0x7b20 + 8 * j, rng.getrandbits(32), rng.getrandbits(32))
        put('i4xQ', SCENE + 0x50, rng.choice((1, 4)), MISC), put('4Q', MISC, NODES, NODES + 0x60, NODES + 0xc0, NODES + 0x120)
        node = NODES + 0x60 * rng.randrange(4)
        put('QQQQHHII', KEY, SCENE, node, DESC, 0 if bad() else SCENE, scene_id, serial, rng.getrandbits(30), rng.choice((0, 1, 2, 3, 9)))
        st['found'] = rng.choice((node, node, 0))
        # the descriptor
        ast = rng.random() < 0.3
        align = rng.choice((0, 1, 2, 0x10, 0x40))
        gpu = rng.randrange(0, 0x100) if rng.random() < 0.9 else rng.getrandbits(31) & 0xff
        put('BBHBB', DESC, rng.getrandbits(8), rng.randrange(32), 16, 0, rng.randrange(0x30, 0x60) if ast else rng.randrange(0x30))
        put('HH', DESC + 6, rng.getrandbits(16), rng.getrandbits(16))
        put('IIIIII', DESC + 0x10, rng.getrandbits(32), rng.getrandbits(32), rng.randrange(0x200), gpu, align, rng.choice((0, 0x20)))
        put('Q', DESC + 0x38, rng.choice((0, TYPE))), put('Q', TYPE, TYPE + 8)
        for o, a in ((0x60, STUB + 0x10), (0x58, STUB + 0x14), (0x50, STUB + 0x18), (0x10, STUB + 0x1c)): put('Q', TYPE + 8 + o, a)
        # the load, its file
        first = rng.random() < 0.12
        put('QQ', LOAD + 0x10, KEY, DATA), put('Q', LOAD + 0x28, CPU), put('Q', LOAD + 0x38, MISC + 0x80)
        if not first: put('IIII', LOAD + 0x48, 1, rng.choice((0x400, 0)), 0, rng.choice((5, 5, 1)))
        put('Q', MISC + 0x80, 0x100), put('Q', MISC + 0x98, MISC + 0xa0), put('Q', MISC + 0xb0, MISC + 0x100), put('Q', MISC + 0x200, GPU)
        put('I', DATA + 0x4d4, rng.getrandbits(32) & ~0x1f)
        packed = rng.random() < 0.5
        put('4s', FILE, b'TARB' if not bad() else rng.choice((b'XARB', b'TXRB', b'TAXB', b'TARX'))), put('HxxxxI', FILE + 0xa, 0x40, 0)
        put('I', FILE + 0x10, 0x77 if packed else 0), put('H', FILE + 0xa, 0x40)
        body = content(rng)
        (m.__setitem__(slice(PLAIN - D, PLAIN - D + 0x800), body) if packed else m.__setitem__(slice(FILE - D + 0x40, FILE - D + 0x840), body))
        put('Q', MAN + 0x79f0, 0x5000), put('Q', MAN + 0x79f8, MISC + 0x280 - 0x100 + 0x40)
        blk = MISC + 0x1c0
        put('Q', blk + 0x100, OUT), put('Q', blk + 0x110, rng.choice((0, MISC + 0x2e0))), put('Q', MISC + 0x2f8, 0x4f00)
        put('I', MAN + 0x7a28, 0x1000), put('BB', MAN + 0x7a30, 1, 5), put('Q', MAN + 0x7a40, WORK)
        put('I', SYS + 0xaa8, rng.choice((0, 0, 0, 1)))
        uc.mem_write(D, bytes(m))
        st['log'] = []
        for r, v in zip(X, (MAN, LOAD, 0, FILE)): uc.reg_write(r, v)
        uc.reg_write(UC_ARM64_REG_SP, STK + 0xf0000), uc.reg_write(UC_ARM64_REG_X30, END)
        uc.ctl_flush_tb()
        try: uc.emu_start(FN, END)
        except UcError as e: print('case', i, e, 'pc %x' % uc.reg_read(UC_ARM64_REG_PC), file=sys.stderr); raise
        assert uc.reg_read(UC_ARM64_REG_PC) == END
        out.write(bytes(m) + struct.pack('<QI', x(0) & 1, len(st['log'])))
        for k, a, r in st['log']: out.write(struct.pack('<I4QQ', k, *a, r))
        out.write(bytes(uc.mem_read(D, RSIZE)))
    print('coverage: %d / %d' % (len(hits), (0x80c176ac - FN) // 4), file=sys.stderr)
main()
