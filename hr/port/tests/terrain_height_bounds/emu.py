# Runs the engine's height bound functions under unicorn and writes the cases for host.cpp:
#   0 f_83a71270 (the pyramid's layout), 1 f_802fa780 (the CPU image header), 2 f_802fa900 (with the pyramid levels),
#   3 f_83a71300 (the pyramid, every format; the type's offsets from f_83a71270 run first), 4 f_83a72dc0 (a range from
#   a file record), 5 f_83a72a40 (a range from the pyramid top and the children).
# Inputs: random descriptors (n 0..300 and random u16, borders 0..3, formats 0x14 / random / 0x30..0x59, layer bits),
# texels of random floats with NaN, +-inf, negatives, values above 1 and +-0; random records (special floats, values
# past the int16 range); nodes with 0..4 children with or without the slot, null resources, random slots and masks,
# the job block's +0x10 zero or not. f_83ac87d0 and f_8093dc50 are logging stubs (the first returns a random bit);
# pacibsp / retab patched; [g_84eb0cf8] points into the region.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/terrain_height_bounds/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 kind, u32 region size R, the region before (R bytes), u64 x0..x5, then the engine's: u64
# x0 (w0), u32 log count, per entry u32 id (1 f_83ac87d0, 2 f_8093dc50), u64 a, u64 b, 32 bytes, then the region
# after (R bytes).
import math, random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
D, RMAX = 0x10000000, 0x200000
STK, STUB = 0x20000000, 0x30000000
END = STUB + 0x800
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for lo, hi in ((0x802fa780, 0x802fa9f4), (0x83a71270, 0x83a712f8), (0x83a71300, 0x83a72a30), (0x83a72a40, 0x83a72d90),
               (0x83a72dc0, 0x83a72e48)):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff):
            struct.pack_into('<I', img, a - B, 0xd503201f)
        elif w == 0xd65f0fff:
            struct.pack_into('<I', img, a - B, 0xd65f03c0)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
uc.mem_map(D, RMAX)
uc.mem_map(STK, 0x10000)
uc.mem_map(STUB, 0x1000)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
uc.mem_write(0x84eb0cf8, struct.pack('<Q', D + 0x3000))

RESIDENT, JOB = 0x83ac87d0, 0x8093dc50
state = {}

def hook(uc, addr, size, ud):
    lr = uc.reg_read(UC_ARM64_REG_X30)
    if addr == RESIDENT:
        x1 = uc.reg_read(UC_ARM64_REG_X1)
        v = state['bit']
        state['log'].append((1, x1, v, b'\0' * 32))
        uc.reg_write(UC_ARM64_REG_X0, v)
    else:
        x0 = uc.reg_read(UC_ARM64_REG_X0)
        blk = bytearray(uc.mem_read(x0, 32))
        blk[0xc:0x10] = b'\0\0\0\0'          # the stack's word
        state['log'].append((2, 0, 0, bytes(blk)))
    uc.reg_write(UC_ARM64_REG_PC, lr)

def powf(uc, addr, size, ud):
    a, b = (struct.unpack('<f', struct.pack('<I', uc.reg_read(r)))[0] for r in (UC_ARM64_REG_S0, UC_ARM64_REG_S1))
    uc.reg_write(UC_ARM64_REG_S0, struct.unpack('<I', struct.pack('<f', a ** b))[0])
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))

uc.mem_write(0x85751000, struct.pack('<I', 0xd65f03c0))
uc.hook_add(UC_HOOK_CODE, powf, begin=0x85751000, end=0x85751000)
uc.hook_add(UC_HOOK_CODE, hook, begin=RESIDENT, end=RESIDENT)
uc.hook_add(UC_HOOK_CODE, hook, begin=JOB, end=JOB)

def run(pc, args):
    for r, v in zip((UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2, UC_ARM64_REG_X3, UC_ARM64_REG_X4,
                     UC_ARM64_REG_X5), args):
        uc.reg_write(r, v)
    uc.reg_write(UC_ARM64_REG_SP, STK + 0x8000)
    uc.reg_write(UC_ARM64_REG_X30, END)
    uc.ctl_flush_tb()
    uc.emu_start(pc, END)
    assert uc.reg_read(UC_ARM64_REG_PC) == END, hex(uc.reg_read(UC_ARM64_REG_PC))
    return uc.reg_read(UC_ARM64_REG_X0)

def special(rng):
    r = rng.random()
    if r < 0.05: return float('nan')
    if r < 0.08: return math.inf
    if r < 0.11: return -math.inf
    if r < 0.15: return rng.choice((0.0, -0.0, 1.0, 1.0000001, 0.99999994))
    if r < 0.3: return rng.uniform(-2, 3)
    if r < 0.35: return rng.uniform(-3, 3) * rng.choice((1, 1e3, 1e-6, 1e30))
    return rng.random()

def f32(v):
    return struct.pack('<f', v)

def desc(rng, n=None, fmt=None):
    d = bytearray(rng.getrandbits(8) for _ in range(0x40))
    if n is None:
        n = rng.choice((0, 1, 2, 3, 4, 5, 7, 8, 16, 17, 31, 64, 256, 300, rng.getrandbits(16)))
    struct.pack_into('<H', d, 2, n)
    d[4] = rng.randint(0, 3)
    d[5] = fmt if fmt is not None else rng.choice((0x14, rng.getrandbits(8), rng.randint(0x30, 0x59), 0x40, 0x1e))
    return d, n

def case(rng, kind):
    R = 0x4000
    mem = bytearray(rng.getrandbits(8) for _ in range(R)) if rng.random() < 0.5 else bytearray(b'\xa5' * R)
    args = [0] * 6
    if kind == 0:
        d, n = desc(rng)
        mem[0x40:0x80] = d
        args = [D + 0x100, D, D + 0x40]
        pc = 0x83a71270
    elif kind in (1, 2):
        d, n = desc(rng)
        mem[0x40:0x80] = d
        struct.pack_into('<Q', mem, 0x800 + 0x4c0, rng.getrandbits(64))
        struct.pack_into('<Q', mem, 0x800 + 0x4c8, rng.getrandbits(48))
        args = [D + 0x100, D + 0x200, D + 0x800, D + 0x40]
        pc = 0x802fa780 if kind == 1 else 0x802fa900
    elif kind == 3:
        n = rng.choice((2, 3, 4, 5, 6, 8, 9, 16, 17, 32, 33, 64)) if rng.random() < 0.97 else 256
        d, n = desc(rng, n, 0x14 if rng.random() < 0.4 else rng.randrange(0x60))
        b = d[4]
        dim = n + 2 * b
        tex = 0x1000
        out = (tex + dim * dim * 16 + 0xff) & ~0xff
        size = 4 * sum((n >> k) ** 2 for k in range(1, 17))
        R = (out + size + 0x100 + 0xfff) & ~0xfff
        mem = bytearray(b'\xa5' * R)
        mem[0x40:0x80] = d
        for i in range(dim * dim):
            mem[tex + 4 * i:tex + 4 * i + 4] = f32(special(rng))
        if d[5] != 0x14:
            for i in range(tex + (0 if rng.random() < 0.6 else dim * dim * 4), tex + dim * dim * 16): mem[i] = rng.getrandbits(8)
            for i in range(tex, tex + dim * dim * 16, 4):
                mem[i + 3] &= 0xbf if rng.random() < 0.97 else 0x3f
        uc.mem_write(D, bytes(mem))
        run(0x83a71270, (D + 0x100, D, D + 0x40))            # the type's level offsets
        mem = bytearray(uc.mem_read(D, R))
        args = [D + 0x100, D + out, size, D + tex, dim * dim * 4, D + 0x40]
        pc = 0x83a71300
    elif kind == 4:
        for o in (0x220, 0x224):
            v = special(rng)
            if rng.random() < 0.2: v = rng.uniform(-4, 4)
            mem[o:o + 4] = f32(v)
        args = [D + 0x100, D + 0x180, D + 0x200]
        pc = 0x83a72dc0
    else:
        slot = rng.choice((0, 1, 2, 5, rng.getrandbits(8)))
        d = bytearray(rng.getrandbits(8) for _ in range(0x40))
        d[1] = slot
        mem[0x40:0x80] = d
        bit = 1 << (slot & 31)

        def node(at, res_at, has):
            mask = rng.getrandbits(16) & rng.getrandbits(16)
            mask = (mask | bit) if has else (mask & ~bit)
            struct.pack_into('<I', mem, at + 0xc, mask)
            struct.pack_into('<Q', mem, at + 0x10, D + res_at)
            for j in range(17):
                struct.pack_into('<Q', mem, res_at + 8 * j, 0)
            return mask

        def res(at, lo, hi):
            struct.pack_into('<hh', mem, at + 0x1c, lo, hi)

        mask = node(0x100, 0x400, True)
        own = 0x600
        idx = bin(mask & ~((-1 << (slot & 31)) & 0xffffffff)).count('1')
        struct.pack_into('<Q', mem, 0x400 + 8 * idx, D + own)
        struct.pack_into('<Q', mem, own + 8, D + 0x800)                  # the data object
        struct.pack_into('<Q', mem, 0x800 + 0x4c8, D + 0x2000)           # its pyramid
        total = rng.choice((4, 8, 0x100, 0x1554, rng.randint(4, 0x800)))
        struct.pack_into('<I', mem, 0x1000 + 0x40, total)               # the type's +0x40
        struct.pack_into('<HH', mem, 0x2000 + total - 4, rng.getrandbits(16), rng.getrandbits(16))
        for c in range(4):
            if rng.random() < 0.2:
                struct.pack_into('<Q', mem, 0x100 + 0x20 + 8 * c, 0)
                continue
            at = 0x2800 + 0x100 * c
            struct.pack_into('<Q', mem, 0x100 + 0x20 + 8 * c, D + at)
            m = node(at, at + 0x40, rng.random() < 0.8)
            if m & bit and rng.random() < 0.9:
                i = bin(m & ~((-1 << (slot & 31)) & 0xffffffff)).count('1')
                r = at + 0xc8
                struct.pack_into('<Q', mem, at + 0x40 + 8 * i, D + r)
                res(r, rng.randint(-0x8000, 0x7fff), rng.randint(-0x8000, 0x7fff))
        # x3: +0 base, +8 word, +0x10 nonzero or 0, +0x18 -> {+8 offset}
        struct.pack_into('<QIIQQ', mem, 0x3800, rng.getrandbits(40), rng.getrandbits(32), rng.getrandbits(32),
                         0 if rng.random() < 0.3 else rng.getrandbits(48) | 1, D + 0x3900)
        struct.pack_into('<Q', mem, 0x3908, rng.getrandbits(40))
        state['bit'] = rng.getrandbits(64) if rng.random() < 0.5 else 0
        args = [D + 0x1000, D + 0x100, D + 0x40, D + 0x3800]
        pc = 0x83a72a40
    while len(args) < 6: args.append(0)
    uc.mem_write(D, bytes(mem))
    state['log'] = []
    x0 = run(pc, args)
    return R, bytes(mem), args, x0

def main():
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 3000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out = open(sys.argv[1], 'wb')
    out.write(struct.pack('<I', n))
    for c in range(n):
        kind = c % 6
        R, before, args, x0 = case(rng, kind)
        out.write(struct.pack('<II', kind, R) + before + struct.pack('<6Q', *args))
        out.write(struct.pack('<QI', x0, len(state['log'])))
        for i, a, b, blk in state['log']:
            out.write(struct.pack('<IQQ', i, a, b) + blk)
        out.write(bytes(uc.mem_read(D, R)))

main()
