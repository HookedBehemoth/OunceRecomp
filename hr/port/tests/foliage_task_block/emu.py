# Runs the engine's cull_task_block_fill 0x80cb2a40 (with cull_task_block_create 0x80c5da90, f_803616d0 and the name
# lookups) and cull_task_block_create alone for the dynamic units (mode 0) under unicorn, and writes the record and its
# blocks for host_libs.cpp. Cases without a file, and records whose blocks exist already (f_80a31030, counted) too. Stubbed: the file handle's calls, the allocations (zeroed), ubo_object_pool_alloc (the
# block's CPU and GPU addresses set), the type static's guard, the file's cast, memcpy. No memory pool: no flush.
# File: u32 n; per case: u32 dynamic, u32 kind, u32 unk14, u32 flags, u32 hasFile, u32 args[3], u32 fileSize, the file,
# u32 cap, the id map's slots; after: u32 destroyed, u32 released, the record's words +0x08..+0x27, headerCount, listCount;
# per block set the list's words +0x08, +0x0c, +0x10, +0x18, then the block and the header: u32 size, u16 elements,
# u8 copies, u8 flags, u32 alignment, u32 members, the members (12 bytes each), u32 the pointer check, the data.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/foliage_task_block/emu.py <cases.bin> [n] [seed]
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG, B = 'work/re/oot/export/image.bin', 0x80000000
img = bytearray(open(IMG, 'rb').read())
for lo, hi in ((0x80cb2000, 0x80cb3200), (0x80c5da00, 0x80c5f200), (0x80361000, 0x80362000), (0x80193000, 0x80194000),
               (0x80c58000, 0x80c59000)):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w == 0xd503237f: struct.pack_into('<I', img, a - B, 0xd503201f)
        if w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
def rimg(a): return struct.unpack_from('<Q', img, a - B)[0]
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (max(len(img), 0x05800000) + 0xffff) & ~0xffff); uc.mem_write(B, bytes(img))
D, STK, STOP = 0x10000000, 0x20000000, 0x30000000
uc.mem_map(D, 0x400000); uc.mem_map(STK, 0x20000); uc.mem_map(STOP, 0x1000)
CAST = STOP + 0x10
top = [0]
calls = [0, 0, 1]   # destroyed, released, has a file
def take(n):
    a = D + 0x100000 + top[0]
    top[0] += (n + 63) & ~63
    assert top[0] < 0x300000
    return a
FILEOBJ = D + 0x800
def x(n): return uc.reg_read(UC_ARM64_REG_X0 + n)
def rq(a): return struct.unpack('<Q', bytes(uc.mem_read(a, 8)))[0]
blocks = []
def stub(uc, a, sz, ud):
    r = x(0)
    if a == 0x83c62370: uc.mem_write(x(0), bytes(uc.mem_read(x(1), x(2) & 0xffffffff)))
    elif a == 0x83c61ca0: r = 0
    elif a == 0x801b13c0: r = calls[2]
    elif a == 0x80a31030: calls[0] += 1
    elif a == 0x801b4090: calls[1] += 1
    elif a == 0x801b1520: r = FILEOBJ
    elif a == 0x8005eca0: r = take(x(1))
    elif a == 0x805215b0:
        size = struct.unpack('<I', bytes(uc.mem_read(x(0) + 0x40, 4)))[0]
        p = take(size)
        uc.mem_write(x(0) + 0x18, struct.pack('<Q', p)); uc.mem_write(x(0) + 0x80, struct.pack('<Q', p + 0x77000000))
        blocks.append(x(0))
    uc.reg_write(UC_ARM64_REG_X0, r)
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
for a in (0x83c62370, 0x83c61ca0, 0x83c61cb0, 0x801b13c0, 0x801b1520, 0x8005eca0, 0x805215b0, 0x8080c610, 0x80383bc0, 0x801b4090, 0x80a31030, CAST):
    uc.hook_add(UC_HOOK_CODE, stub, begin=a, end=a)
FN = ((0x80cb2a40, 0x80cb30b8), (0x80c5da90, 0x80c5e62c), (0x803616d0, 0x803619f4), (0x80cb30c0, 0x80cb3148))
reached = set()
for lo, hi in FN: uc.hook_add(UC_HOOK_BLOCK, lambda uc, a, sz, ud: reached.update(range(a, a + sz, 4)), begin=lo, end=hi - 1)
def run(fn, *args):
    for k, v in enumerate(args): uc.reg_write(UC_ARM64_REG_X0 + k, v & 0xffffffffffffffff)
    uc.reg_write(UC_ARM64_REG_SP, STK + 0x18000); uc.reg_write(UC_ARM64_REG_X30, STOP)
    try: uc.emu_start(fn, STOP, count=20000000)
    except UcError:
        print(hex(uc.reg_read(UC_ARM64_REG_PC)), hex(uc.reg_read(UC_ARM64_REG_X30)), file=sys.stderr); raise
    assert uc.reg_read(UC_ARM64_REG_PC) == STOP
    return x(0)
def key(name):
    s = D + 0xc000
    uc.mem_write(s, struct.pack('<QI', s + 0xc, 0x100) + name[:0xff].ljust(0x100, b'\0'))
    run(0x80cb2320, s, s + 0x200, s + 0x208, s + 0x210)
    return run(0x801939e0, rq(s + 0x208), 0) & 0xffffffff
def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 400
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    names = [b'Work/F/' + bytes(rng.choice(b'abcdeF_') for _ in range(rng.randrange(1, 9))) + b'.x.gyml' for _ in range(10)]
    keys = [key(nm) for nm in names]
    heap = rimg(0x84c9dff0)
    if B <= heap: uc.mem_write(heap, bytes(8))   # no current heap: aligned_alloc
    out.write(struct.pack('<I', n))
    for case in range(n):
        uc.mem_write(D, bytes(0x100000)); uc.mem_write(D + 0x100000, bytes(top[0] + 64)); top[0] = 0; blocks.clear()
        dyn = rng.random() < 0.1
        rec, F, M, file = D + 0x100, D + 0x400, D + 0x1000, D + 0x10000
        ver, kinds, cnt = rng.choice((0, 1, 2, 2, 2, 3)), rng.choice((0, 1, 3, 9, 40)), rng.choice((0, 1, 2, 5, 30, 200))
        bb, sw = rng.choice((0, 1, 2, 4, 5, 33)), rng.choice((0, 1, 2, 7, 20))
        raw = struct.pack('<IIII', kinds, cnt, ver, rng.getrandbits(32))
        if ver >= 2: raw += struct.pack('<IIQ', bb, sw, rng.getrandbits(64))
        for _ in range(kinds):
            c = rng.random()
            nm = rng.choice(names) if c < 0.7 else b'' if c < 0.8 else b'Work/none.x'
            raw += bytes([rng.getrandbits(8)]) + nm.ljust(0xff, b'\0')
        raw += rng.randbytes(cnt * 0x44 + 4 * sw + bb + 8)
        kind = rng.getrandbits(1)
        cap = rng.choice((0, 20, 21))
        slots = [[0, 0] for _ in range(cap)]
        for k in keys:
            if not cap or rng.random() < 0.2: continue
            i = k % cap
            while slots[i][0] not in (0, k): i = (i + 1) % cap
            slots[i] = [k, rng.choice((rng.randrange(0x90), 0xffffffff, 0x80000001))]
        sb = b''.join(struct.pack('<II', *s) for s in slots)
        uc.mem_write(D + 0x8000, sb)
        uc.mem_write(M + (0x880 if kind else 0x820), struct.pack('<QII', D + 0x8000, 0, cap))
        uc.mem_write(rimg(0x84c9f2c8), struct.pack('<Q', F)); uc.mem_write(F + 0x120, struct.pack('<Q', M))
        uc.mem_write(file, raw)
        uc.mem_write(FILEOBJ, struct.pack('<QQ', D + 0x900, file)); uc.mem_write(D + 0x900, struct.pack('<Q', CAST))
        fl, un14 = rng.choice((0, 0, 0, 1, 2)), rng.choice((0, 0, 1, -1))
        calls[:] = [0, 0, 0 if rng.random() < 0.1 else 1]
        uc.mem_write(rec + 8, struct.pack('<IIIi', fl, kind, 0 if dyn else 1, un14))
        uc.mem_write(rec + 0x18, struct.pack('<III', 7, 7, 7))
        if dyn: run(0x80c5da90, rec, 0, cnt, sw, bb)
        else: run(0x80cb2a40, rec, D + 0x700, 0)
        out.write(struct.pack('<IIiI', int(dyn), kind, un14, fl) + struct.pack('<IIII', calls[2], cnt, sw, bb))
        out.write(struct.pack('<I', len(raw)) + raw + struct.pack('<I', cap) + sb)
        ru = lambda a: struct.unpack('<I', bytes(uc.mem_read(a, 4)))[0]
        nh, nl = ru(rec + 0x28), ru(rec + 0x38)
        if rq(rec + 0x40) == 0: nh = nl = 0
        out.write(struct.pack('<II', calls[0], calls[1]) + bytes(uc.mem_read(rec + 8, 0x20)) + struct.pack('<II', nh, nl))
        for i in range(nl):
            lst = rq(rec + 0x40) + 0x28 * i
            out.write(bytes(uc.mem_read(lst + 8, 12)) + bytes(uc.mem_read(lst + 0x18, 4)))
            blk = rq(lst + 0x20)
            for b in (blk, rq(rec + 0x30) + 0x90 * i):
                lay = rq(b + 0x10)
                size, nm, mc = ru(b + 0x40), *struct.unpack('<HH', bytes(uc.mem_read(lay + 8, 4)))
                assert nm == mc
                data = bytearray(uc.mem_read(rq(b + 0x18), size))
                same = 0
                if b != blk:   # the header holds the block's GPU address
                    same = int(struct.unpack_from('<Q', data)[0] == rq(blk + 0x80))
                    data[:8] = bytes(8)
                out.write(struct.pack('<I', size) + bytes(uc.mem_read(b + 0x48, 4)) + bytes(uc.mem_read(b + 0x88, 4)))
                ms = bytearray(uc.mem_read(rq(lay), 12 * nm))
                for m in range(nm): ms[12 * m + 11] = 0
                out.write(struct.pack('<I', nm) + ms + struct.pack('<I', same) + data)
    tot = [a for lo, hi in FN for a in range(lo, hi, 4) if struct.unpack_from('<I', img, a - B)[0] not in (0, 0xd503201f)]
    print(f'coverage: {len([a for a in tot if a in reached])} / {len(tot)}', file=sys.stderr)
main()
