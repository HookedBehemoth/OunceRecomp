# Runs the end of the terrain tile load under unicorn and writes the cases for host_libs.cpp: 0x80c176ac .. 0x80c17b6c,
# which makes the GPU texture. Stubs that log: the texture's memory size f_80057c40, the making f_80065b10, the write of
# the texels f_83a6d8f0, the lock of the slots.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/terrain_tile_upload/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: the region before, u32 log count, per entry u32 id, u32 size, bytes, u32 size, the bytes it writes;
# the region after.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *
B, D, RSIZE, STK = 0x80000000, 0x10000000, 0x2000, 0x20000000
FN, END = 0x80c176ac, 0x80c17b6c
DESC, LOAD, PLACE, DATA, SLOTS, ITEMS, SLOT, LISTS = D, D + 0x200, D + 0x280, D + 0x300, D + 0x800, D + 0x1400, D + 0x1600, D + 0x1800
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
struct.pack_into('<Q', img, 0x84e9fca8 - B, SLOTS)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff), uc.mem_write(B, bytes(img))
for a, n in ((D, RSIZE), (STK, 0x100000)): uc.mem_map(a, n)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
X = [UC_ARM64_REG_X0 + i for i in range(29)] + [UC_ARM64_REG_X29, UC_ARM64_REG_X30]
x = lambda i: uc.reg_read(X[i])
st, hits = {}, set()
def texture(a):
    return bytes(uc.mem_read(a, 0xc0))
def stub(uc, a, s, k):
    rng, at, new, data = st['rng'], 0, b'', b''
    if k in (1, 2): data = struct.pack('<Q', x(0))
    elif k == 3: data, at, new = texture(x(0) - 0x40), x(0) + 0x10, struct.pack('<QI', rng.getrandbits(40), rng.getrandbits(20))
    elif k == 4:
        p = bytearray(uc.mem_read(x(1), 0x20)); p[0xc:0x10] = bytes(4)
        data, at, new = texture(x(0)) + bytes(p) + struct.pack('<I', x(2) & 0xffffffff), x(0) + 0x68, struct.pack('<i', rng.choice((-1, 7, 8, 9, 10, 11, 3, 0x7fffffff)))
    elif k == 5: data = texture(x(0)) + bytes(uc.mem_read(x(1), 0x1c)) + struct.pack('<QI', x(2), x(3) & 0xffffffff)
    if at: uc.mem_write(at, new)
    st['log'].append((k, data, new))
    uc.reg_write(UC_ARM64_REG_PC, x(30))
for k, a in {1: 0x83c62460, 2: 0x83c62470, 3: 0x80057c40, 4: 0x80065b10, 5: 0x83a6d8f0}.items():
    uc.hook_add(UC_HOOK_CODE, stub, begin=a, end=a, user_data=k)
uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, u: hits.add(a), begin=FN, end=END - 4)

def main():
    n, rng = int(sys.argv[2]), random.Random(int(sys.argv[3]))
    st['rng'] = rng
    out = open(sys.argv[1], 'wb'); out.write(struct.pack('<I', n))
    for i in range(n):
        m = bytearray(RSIZE)
        def put(f, a, *v): struct.pack_into('<' + f, m, a - D, *v)
        put('BBHBBHH', DESC, 3, 1, rng.choice((0, 1, 2, 3, 4, 31, 64, 128, 255, 256, 512, 0xffff)), rng.choice((0, 0, 1, 2, 4, 255)), i % 95,
            rng.choice((0, 0x7000, 0x1000, 0x3000)) & rng.getrandbits(16) | rng.choice((0, 0x100, 0x100, 0x200, 0x800, 0xf00)) | rng.getrandbits(8),
            rng.getrandbits(16) & 0xf3bf | rng.choice((0, 0x40)) | rng.choice((0, 0x400, 0x400)))
        put('QQ', LOAD + 0x10, DESC, DATA), put('Q', LOAD + 0x38, PLACE)
        put('QIIQQ', PLACE, rng.getrandbits(40), rng.getrandbits(32), 0, rng.getrandbits(64), rng.getrandbits(64))
        put('I', DATA + 0x4d4, rng.getrandbits(32) & ~5)
        put('I4xQ', SLOTS + 0x9f0, rng.choice((1, 4, 4)), SLOT)
        for k in range(5): put('i', SLOT + 0x28 * k, rng.choice((1, 1, 2, 0)))
        for k in range(2): put('iiQ', SLOTS + 0xa00 + 0x10 * k, rng.randrange(3), rng.randrange(1, 4), LISTS + 0x40 * k)
        put('B', SLOTS + 0xa60, rng.choice((0, 1, 1, 2, 255))), put('h', SLOTS + 0xa62, rng.choice((7, 7, 8, -5))), put('i', SLOTS + 0xa68, rng.randrange(9))
        uc.mem_write(D, bytes(m))
        out.write(bytes(m))
        uc.mem_write(STK, bytes(0x100000))
        sp = STK + 0x80000
        uc.mem_write(sp + 0x38, bytes(m[:0x1d0]))
        uc.reg_write(UC_ARM64_REG_SP, sp)
        for r, v in ((19, LOAD), (20, 1), (23, 0x123456789a), (27, DATA), (28, 0), (29, sp + 0x400)): uc.reg_write(X[r], v)
        st['log'] = []
        uc.ctl_flush_tb()
        uc.emu_start(FN, END)
        assert uc.reg_read(UC_ARM64_REG_PC) == END
        out.write(struct.pack('<I', len(st['log'])))
        for e, b, c in st['log']: out.write(struct.pack('<II', e, len(b)) + b + struct.pack('<I', len(c)) + c)
        out.write(bytes(uc.mem_read(D, RSIZE)))
    print('coverage: %d / %d' % (len(hits), (END - FN) // 4), file=sys.stderr)
main()
