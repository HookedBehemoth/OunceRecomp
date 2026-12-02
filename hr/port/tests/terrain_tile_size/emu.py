# Runs the memory sizes of a texture descriptor (f_80a33220) under unicorn and writes the cases for host_libs.cpp. Stubs
# that log: the texture's memory size f_80057c40 (it can give the texture a slot too), the hook's two calls, the type's.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/terrain_tile_size/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: the region before, u32 log count, per entry u32 id, u32 size, bytes, u32 size, the bytes it writes;
# the region after.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *
B, D, RSIZE, STK = 0x80000000, 0x10000000, 0x2000, 0x20000000
FN, END, STUB = 0x80a33220, 0x30000800, 0x30000000
DESC, LOAD, PLACE, DATA, SLOTS, ITEMS, SLOT, LISTS = D, D + 0x200, D + 0x280, D + 0x300, D + 0x800, D + 0x1400, D + 0x1600, D + 0x1800
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
struct.pack_into('<Q', img, 0x84e9fca8 - B, SLOTS)
for a in range(FN, 0x80a335d4, 4):
    w = struct.unpack_from('<I', img, a - B)[0]
    if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
    elif w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff), uc.mem_write(B, bytes(img))
for a, n in ((D, RSIZE), (STK, 0x100000), (STUB, 0x1000)): uc.mem_map(a, n)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
X = [UC_ARM64_REG_X0 + i for i in range(29)] + [UC_ARM64_REG_X29, UC_ARM64_REG_X30]
x = lambda i: uc.reg_read(X[i])
st, hits = {}, set()
def texture(a):
    return bytes(uc.mem_read(a, 0xc0))
def stub(uc, a, s, k):
    rng, at, new, data = st['rng'], 0, b'', b''
    if k in (1, 2): data = struct.pack('<Q', x(0))
    elif k == 3: data, at, new = texture(x(0) - 0x40), x(0) + 0x10, struct.pack('<QIIQQi', rng.getrandbits(40), rng.getrandbits(20), rng.choice((0, 0x100)), 0, 0, rng.choice((-1, 7, 8, 9)))
    elif k in (6, 7, 8):
        data, at, new = struct.pack('<QQ', x(0), x(2)) + bytes(uc.mem_read(x(1), 8)), x(1), struct.pack('<II', rng.getrandbits(16), rng.getrandbits(32))
    if at: uc.mem_write(at, new)
    st['log'].append((k, data, new))
    uc.reg_write(UC_ARM64_REG_PC, x(30))
for k, a in {1: 0x83c62460, 2: 0x83c62470, 3: 0x80057c40, 6: STUB, 7: STUB + 4, 8: STUB + 8}.items():
    uc.hook_add(UC_HOOK_CODE, stub, begin=a, end=a, user_data=k)
uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, u: hits.add(a), begin=FN, end=0x80a335d0)

def main():
    n, rng = int(sys.argv[2]), random.Random(int(sys.argv[3]))
    st['rng'] = rng
    out = open(sys.argv[1], 'wb'); out.write(struct.pack('<I', n))
    for i in range(n):
        m = bytearray(RSIZE)
        def put(f, a, *v): struct.pack_into('<' + f, m, a - D, *v)
        put('BBHBBHH', DESC, 3, 1, rng.choice((0, 1, 2, 3, 4, 31, 64, 128, 255, 256, 512, 0xffff)), rng.choice((0, 0, 1, 2, 4, 255)), i % 95,
            rng.choice((0, 0x7000, 0x1000, 0x3000)) & rng.getrandbits(16) | rng.choice((0, 0x100, 0x100, 0x200, 0x800, 0xf00)) | rng.getrandbits(8) | rng.choice((0, 0x8000)),
            rng.getrandbits(16) & 0xf33e | rng.choice((0, 0, 1, 0x80)) | rng.choice((0, 0x40)) | rng.choice((0, 0x400, 0x400)))
        put('8I', DESC + 0x10, *[rng.getrandbits(32) for _ in range(8)]), put('Q', DESC + 0x38, rng.choice((0, LOAD)))
        put('Q', LOAD, LOAD + 0x40), put('Q', LOAD + 0x20, LOAD + 0x60), put('QQ', LOAD + 0x60, STUB, STUB + 4), put('Q', LOAD + 0x40 + 0x48, STUB + 8)
        hook = rng.choice((0, 1)); put('I', D + 0x1ff0, hook)
        put('I4xQ', SLOTS + 0x9f0, rng.choice((1, 4, 4)), SLOT)
        for k in range(5): put('i', SLOT + 0x28 * k, rng.choice((1, 1, 2, 0)))
        for k in range(2): put('iiQ', SLOTS + 0xa00 + 0x10 * k, rng.randrange(3), rng.randrange(1, 4), LISTS + 0x40 * k)
        put('B', SLOTS + 0xa60, rng.choice((0, 1, 1, 2, 255))), put('h', SLOTS + 0xa62, rng.choice((7, 7, 8, -5))), put('i', SLOTS + 0xa68, rng.randrange(9))
        uc.mem_write(D, bytes(m))
        out.write(bytes(m))
        uc.mem_write(STK, bytes(0x100000))
        uc.mem_write(0x84eb0cf0, struct.pack('<Q', LOAD + 0x20 if hook else 0))
        uc.reg_write(UC_ARM64_REG_SP, STK + 0x80000), uc.reg_write(X[0], DESC), uc.reg_write(X[30], END)
        st['log'] = []
        uc.ctl_flush_tb()
        uc.emu_start(FN, END)
        assert uc.reg_read(UC_ARM64_REG_PC) == END
        out.write(struct.pack('<I', len(st['log'])))
        for e, b, c in st['log']: out.write(struct.pack('<II', e, len(b)) + b + struct.pack('<I', len(c)) + c)
        out.write(bytes(uc.mem_read(D, RSIZE)))
    print('coverage: %d / %d' % (len(hits), (0x80a335d4 - FN) // 4), file=sys.stderr)
main()
