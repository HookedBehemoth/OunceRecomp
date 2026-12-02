# Runs the engine's water_volume_view_list_build 0x8034cea0 (kind 0) and instance_scaled_matrix_get 0x8034d670 (kind 1)
# under unicorn, with math_sincosf and the two blocks' alignment functions from the image. Stubbed: libc_memcpy (done
# here), nvnMemoryPoolGetFlags (the pool's flags word at +0x108), nvnMemoryPoolFlushMappedRange (logged), a model's world
# matrix (logged; the 0x30 bytes at model+0x70), a third alignment function (returns the block's +0x88, as the storage
# block's does, but the code calls it instead of reading the field).
# The case: three view lists, up to 8 items (an actor's or a model's, with or without instances), a block per item.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/water_volume_list/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 kind, view, has post; u32 blocks (addresses + classes: u64, u64 0 uniform 1 storage), u32
# models (u64 each); the structs S 0x2000 before and after; the memory M 0x3400 after (it starts as zeros); u32 log entries
# (3 x u64: a flush's pool, offset, size; a matrix call's model, 0, 1).
import math, random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for lo, hi in ((0x8034cea0, 0x8034d784), (0x85751000, 0x85752000)):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
        if w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
MEMCPY = 0x83c62370
struct.pack_into('<I', img, MEMCPY - B, 0xd65f03c0)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
S, M, STK, END = 0x10000000, 0x10010000, 0x20000000, 0x30000000
uc.mem_map(S, 0x20000); uc.mem_map(STK, 0x10000); uc.mem_map(END, 0x1000)
uc.mem_write(END, struct.pack('<I', 0xd65f03c0) * 0x400)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
OBJ, LISTS, ITEMS, BLOCKS, PTRS, LISTED, MODELS, INSTS, FRUS, POOLS, MEMS, LAY = (
    S, S + 0x300, S + 0x580, S + 0xc80, S + 0x1100, S + 0x1400, S + 0x1500, S + 0x1780, S + 0x1a00, S + 0x1c80, S + 0x1f00, S + 0x1f80)
VT_UBO, VT_SSB, VT_STUB, VT_MODEL = (0x10008000 + 0x100 * i for i in range(4))
S_FLAGS, S_FLUSH, S_ALIGN, S_MODEL = (END + 0x100 * i for i in range(1, 5))
X = [UC_ARM64_REG_X0 + i for i in range(3)]
log = []
def on(addr, f): uc.hook_add(UC_HOOK_CODE, lambda u, a, s, d: f(*(u.reg_read(x) for x in X)), begin=addr, end=addr)
on(MEMCPY, lambda d, s, n: uc.mem_write(d, bytes(uc.mem_read(s, n))))
on(S_FLAGS, lambda p, *_: uc.reg_write(X[0], struct.unpack('<I', uc.mem_read(p + 0x108, 4))[0]))
on(S_FLUSH, lambda *a: log.append(a))
on(S_ALIGN, lambda b, *_: uc.reg_write(X[0], struct.unpack('<I', uc.mem_read(b + 0x88, 4))[0]))
def model(m, out, post):
    log.append((m, post, 1)); uc.mem_write(out, bytes(uc.mem_read(m + 0x70, 0x30)))
on(S_MODEL, model)
RANGES = ((0x8034cea0, 0x8034d66c), (0x8034d670, 0x8034d784))
seen = set()
def block(u, a, size, d):
    for x in range(a, a + size, 4):
        if any(lo <= x < hi for lo, hi in RANGES): seen.add(x)
uc.hook_add(UC_HOOK_BLOCK, block)
uc.mem_write(0x84d673b8, struct.pack('<Q', S_FLAGS)); uc.mem_write(0x84d67390, struct.pack('<Q', S_FLUSH))
for vt, fn in ((VT_UBO, 0x8002a580), (VT_SSB, 0x80365940), (VT_STUB, S_ALIGN)): uc.mem_write(vt + 0x28, struct.pack('<Q', fn))
uc.mem_write(VT_MODEL + 0x78, struct.pack('<Q', S_MODEL))

def fl(*x): return struct.pack('<%df' % len(x), *x)
def matrix(rng):
    return fl(*(v for _ in range(3) for v in (*(rng.uniform(-3, 3) for _ in range(3)), rng.uniform(-100, 100))))
def sphere(rng):
    # (the frustum looks down -z from the origin of a shifted, turned view: about half are seen)
    if rng.random() < 0.02: return fl(float('nan'), 0, -5, 1)
    return fl(rng.uniform(-40, 40), rng.uniform(-40, 40), rng.uniform(-70, 15), rng.choice([0.0, rng.uniform(0, 8), rng.uniform(0, 40)]))

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 2000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    for _ in range(n):
        kind = int(rng.random() < 0.1)
        s = bytearray(0x2000)
        def q(a, *v): struct.pack_into('<%dQ' % len(v), s, a - S, *v)
        def w(a, *v): struct.pack_into('<%dI' % len(v), s, a - S, *(x & 0xffffffff for x in v))
        def put(a, b): s[a - S:a - S + len(b)] = b
        view = rng.choice([0, 1, 2, 2, 3, 7, 33, 0xffffffff])
        vcount = rng.choice([1, 2, 3, 3])
        items = rng.choice([0, 1, 4, 8, 8])
        w(OBJ + 8, vcount); q(OBJ + 0x10, LISTS); w(OBJ + 0xb8, items); q(OBJ + 0xc0, PTRS + 0x2c0)
        s[0x290] = rng.getrandbits(8) | 1 if rng.random() < 0.95 else rng.getrandbits(8) & 0xfe
        blocks, models = [], []
        def ubo(a, size, base, pool_i):
            cls = rng.choice([0, 0, 1, 2])
            q(a, (VT_UBO, VT_SSB, VT_STUB)[cls], rng.getrandbits(64), LAY + 8 * rng.randrange(2))
            q(a + 0x20, rng.choice([0, 0x40, 0x30]), 0, 0 if rng.random() < 0.3 else POOLS + 0x118 * rng.randrange(2), MEMS)
            w(a + 0x40, size); struct.pack_into('<HB', s, a - S + 0x48, rng.choice([1, 1, 2]), rng.choice([2, 0x12, 2, 0x12, rng.getrandbits(8)]))
            w(a + 0x88, rng.choice([1, 0x10, 0x40, 0x100]))
            blocks.append((a, 1 if cls else 0))
        # (the memory block's pool is MEMS + 8's object: a MemoryPool at POOLS, whose mapping is M)
        q(MEMS + 0x10, POOLS)
        for i in range(2):
            q(POOLS + 0x118 * i + 0x100, M); w(POOLS + 0x118 * i + 0x108, rng.choice([0, 4, 0x24, 0x40]))
        q(LAY, LAY + 0x10, LAY + 0x20)
        w(LAY + 0x14, 0); w(LAY + 0x24, 0x10)
        for v in range(3):
            l = LISTS + 0xc8 * v
            w(l, rng.getrandbits(8), rng.choice([0x60, 0x60, 8, 1, 0, 3])); q(l + 8, LISTED + 0x40 * v)
            q(l + 0x18, PTRS); s[l + 0xc0 - S:l + 0xc2 - S] = bytes([rng.getrandbits(8), rng.getrandbits(8)])
            ubo(l + 0x30, 0x600, M, 0)
        indices = rng.sample(range(0x60), 8)
        if rng.random() < 0.2: indices[1] = indices[0]
        for i in range(8):
            it, ix = ITEMS + 0xe0 * i, indices[i]
            m = MODELS + 0xa0 * (i % 4); inst = INSTS + 0xa0 * (i % 4)
            w(it + 8, ix - 0x40 if ix >= 0x40 else ix); q(it + 0x18, 0x1234 if ix >= 0x40 else 0)
            put(it + 0x20, matrix(rng)); put(it + 0x50, sphere(rng))
            w(it + 0x74, rng.randrange(-3, 20)); put(it + 0x78, fl(rng.uniform(0, 2)))
            q(it + 0xb8, m, inst)
            struct.pack_into('<H', s, it + 0xd8 - S, rng.getrandbits(16))
            # (a block of the item's index: its memory offset takes it into its own part of M)
            b = BLOCKS + 0x90 * i
            ubo(b, 0x70, M, 1)
            q(b + 0x20, 0x1400 + 0x400 * i + rng.choice([0, 0x40, 0x30]))
            q(PTRS + 8 * ix, b)
        for i in range(8): q(OBJ + 0x200 + 8 * i, ITEMS + 0xe0 * i)
        q(OBJ + 0xc0, OBJ + 0x200)
        for i in range(4):
            m, inst = MODELS + 0xa0 * i, INSTS + 0xa0 * i
            q(m, VT_MODEL); w(m + 8, rng.choice([0xffffffff, 1, 0, 6]), rng.choice([0xffffffff, 0xffffffff, 1, 4]))
            q(m + 0x48, rng.choice([0, 0, 0x5678]))
            put(m + 0x70, matrix(rng))
            q(inst + 0x28, FRUS + 0x1e0 + 0x10 * i); q(m + 0x60, FRUS + 0x220 + 0x10 * i)
            put(FRUS + 0x1e0 + 0x10 * i, sphere(rng)); put(FRUS + 0x220 + 0x10 * i, sphere(rng))
            put(inst + 0x30, matrix(rng)); put(inst + 0x60, fl(*(rng.uniform(0.2, 4) for _ in range(3))))
            w(inst + 0x70, rng.choice([0xffffffff, 0xffffffff, 2, 5])); struct.pack_into('<H', s, inst + 0x86 - S, rng.getrandbits(16))
            models.append(m)
        # the frustum: 45 degrees around -z of a view turned around y and shifted
        a = rng.uniform(-0.5, 0.5); c, sn = math.cos(a), math.sin(a); k = 0.5 ** 0.5
        put(FRUS + 8, fl(k, 0, k, 0, -k, 0, k, 0, 0, k, k, 0, 0, -k, k, 0))
        put(FRUS + 0x108, fl(c, 0, sn, 0, 0, 1, 0, 0, -sn, 0, c, 0, rng.uniform(-5, 5), rng.uniform(-5, 5), rng.uniform(-5, 5), 1))
        put(FRUS + 0x1c8, fl(rng.uniform(0.1, 5), rng.uniform(20, 100)))
        post = int(rng.random() < 0.5)
        uc.mem_write(M, bytes(0x3400)); uc.mem_write(S, bytes(s))
        log.clear()
        uc.reg_write(UC_ARM64_REG_SP, STK + 0x8000); uc.reg_write(UC_ARM64_REG_LR, END)
        args = (OBJ, view, FRUS) if kind == 0 else (INSTS, M, MODELS + 0x70 if post else 0)
        for r, v in zip(X, args): uc.reg_write(r, v)
        uc.ctl_flush_tb()
        uc.emu_start(0x8034cea0 if kind == 0 else 0x8034d670, END, count=200000)
        assert uc.reg_read(UC_ARM64_REG_PC) == END
        out.write(struct.pack('<4I', kind, view, post, len(blocks)))
        for b in blocks: out.write(struct.pack('<QQ', *b))
        out.write(struct.pack('<I', len(models))); out.write(struct.pack('<%dQ' % len(models), *models))
        out.write(bytes(s)); out.write(bytes(uc.mem_read(S, 0x2000))); out.write(bytes(uc.mem_read(M, 0x3400)))
        out.write(struct.pack('<I', len(log)))
        for e in log: out.write(struct.pack('<3Q', *e))
    out.close()
    total = [x for lo, hi in RANGES for x in range(lo, hi, 4)]
    print('coverage: %d / %d' % (sum(x in seen for x in total), len(total)), file=sys.stderr)
    print('unreached: ' + ' '.join('%x' % x for x in total if x not in seen), file=sys.stderr)

main()
