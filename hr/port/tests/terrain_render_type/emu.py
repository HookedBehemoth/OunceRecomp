# Runs the engine's terrain model option callback f_83be2200 under unicorn on the model TeraTerrain and on models it has
# no option for (TeraWater and TeraRoute, the callback's other branches, are not ported), with the terrain's shape names
# and names near them, and writes the option (value string) and the bit it sets for host_libs.cpp.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/terrain_render_type/emu.py <cases.bin> [n] [seed]
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG, B = 'work/re/oot/export/image.bin', 0x80000000
img = open(IMG, 'rb').read()
DATA, STK, STOP = 0x10000000, 0x20000000, 0x30000000
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xffff) & ~0xffff); uc.mem_write(B, img)
for a in (DATA, STK, STOP): uc.mem_map(a, 0x10000)
reached = set()
uc.hook_add(UC_HOOK_BLOCK, lambda uc, a, sz, ud: reached.update(range(a, a + sz, 4)), begin=0x83be2200, end=0x83be2870)
def w(a, f, *v): uc.mem_write(a, struct.pack('<' + f, *v))
def rd(a): return struct.unpack('<Q', bytes(uc.mem_read(a, 8)))[0]
def cstr(a): return bytes(uc.mem_read(a, 64)).split(b'\0')[0]

SHAPES = ['NormalNear', 'NormalMiddle', 'NormalFar', 'DegeneracyX', 'DegeneracyY']
def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 1000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    for i in range(n):
        uc.mem_write(DATA, bytes(0x2000))
        model = rng.choice(['TeraTerrain'] * 6 + ['TeraTerrai', 'TeraTerrain2', 'Other', '', 'teraTerrain'])
        shape = rng.choice(SHAPES + ['ZOnly', 'NormalNearDeformable', ''])
        if rng.random() < 0.3 and shape: shape = shape[:rng.randrange(len(shape))] + rng.choice(['', 'a', 'X']) + shape[rng.randrange(len(shape)):]
        obj, arg, opts, a8, a10, m, a18, s = [DATA + 0x100 * k for k in (0, 1, 8, 2, 3, 4, 5, 6)]
        w(arg, 'QQQQ', opts, a8, 0, a18)
        w(a8 + 0x10, 'Q', a10); w(a10 + 8, 'Q', m); w(a18 + 8, 'Q', s); w(s + 8, 'Q', s + 0x10)
        w(m, 'H', len(model)); uc.mem_write(m + 2, model.encode() + b'\0')
        w(s + 0x10, 'H', len(shape)); uc.mem_write(s + 0x12, shape.encode() + b'\0')
        uc.reg_write(UC_ARM64_REG_X0, obj); uc.reg_write(UC_ARM64_REG_X1, arg)
        uc.reg_write(UC_ARM64_REG_SP, STK + 0x8000); uc.reg_write(UC_ARM64_REG_X30, STOP)
        uc.emu_start(0x83be2200, STOP)
        count = struct.unpack('<I', bytes(uc.mem_read(opts + 8, 4)))[0]
        bit = struct.unpack('<I', bytes(uc.mem_read(obj + 0x10, 4)))[0]
        value = b''
        if count:
            assert count == 1 and cstr(rd(opts + 0x10)) == b'tera_render_type', (count, cstr(rd(opts + 0x10)))
            value = cstr(rd(opts + 0x210))
        for t in (model.encode(), shape.encode(), value): out.write(t.ljust(64, b'\0'))
        out.write(struct.pack('<I', bit))
    total = [a for a in range(0x83be2200, 0x83be286c, 4) if struct.unpack_from('<I', img, a - B)[0] not in (0, 0xd503201f)]
    print(f'coverage: {len([a for a in total if a in reached])} / {len(total)}', file=sys.stderr)
main()
