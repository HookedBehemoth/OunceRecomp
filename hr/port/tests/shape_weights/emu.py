# Runs the engine's shape_weights_write 0x814e7dc0 under unicorn with its real callees (gfx_buffer_map 0x800a8df0,
# gfx_buffer_invalidate_cached 0x812bd450, gfx_buffer_flush_cached 0x800a9510, f_80021a00, vertex_format_components
# 0x814e6ec0, the dispatchers 0x814e8060 / 0x814e8270 and their kernels) and writes the cases with the engine's
# results for host.cpp. The NVN procs (map, invalidate, flush) are logging stubs; the map returns the buffer's own
# 0x400-byte region. Every case's formats are known ones (UnexpectedDefaultImpl is not reached); strides are
# positive. pacibsp / autibsp / retab patched over 0x814e6ec0..0x814e9f90.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/shape_weights/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: the inputs (host.cpp reads them in this order), the regions after, u32 n_log,
# n_log · (u32 kind, u64 nvn, u64 off, u64 size).
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for a in range(0x814e6ec0, 0x814e9f90, 4):
    w = struct.unpack_from('<I', img, a - B)[0]
    if w in (0xd503237f, 0xd50323ff):
        struct.pack_into('<I', img, a - B, 0xd503201f)
    elif w == 0xd65f0fff:
        struct.pack_into('<I', img, a - B, 0xd65f03c0)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
D, STK, STUB = 0x10000000, 0x20000000, 0x30000000
END = STUB + 0x800
uc.mem_map(D, 0x20000)
uc.mem_map(STK, 0x10000)
uc.mem_map(STUB, 0x1000)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
S_MAP, S_INV, S_FLUSH = STUB, STUB + 0x10, STUB + 0x20
uc.mem_write(0x84d674a0, struct.pack('<Q', S_MAP))
uc.mem_write(0x84d674b8, struct.pack('<Q', S_INV))
uc.mem_write(0x84d674b0, struct.pack('<Q', S_FLUSH))

ITEM, RES, V, ATTRS, TABLE, WEIGHTS, OUTS, SRCS, SIZES, STRIDES, RECS, REG = (
    D, D + 0x100, D + 0x200, D + 0x300, D + 0x400, D + 0x500, D + 0x600, D + 0x900, D + 0x1000, D + 0x1800,
    D + 0x2000, D + 0x4000)
NBI, NC, NBX, NA, NK, RSZ = 5, 3, 80, 8, 5, 0x400
NREG = NBI * NC + NBI          # out regions (slot j, copy c) at j * NC + c, then the sources at NBI * NC + j
NVN0 = 0x1000
FORMATS = [0x201, 0x202, 0x203, 0x901, 0x902, 0x903, 0xa01, 0xa05, 0xb01, 0xb02, 0xb03, 0xe02, 0x1201, 0x1202,
           0x1205, 0x1405, 0x1501, 0x1505, 0x1705, 0x1805, 0x1905]

log = []

def hook(uc, addr, size, ud):
    x = [uc.reg_read(r) for r in (UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2)]
    if addr == S_MAP:
        k = x[0] - NVN0
        assert 0 <= k < NREG, hex(x[0])
        log.append((0, x[0], 0, 0))
        uc.reg_write(UC_ARM64_REG_X0, REG + RSZ * k)
    elif addr == S_INV:
        log.append((1, x[0], x[1], x[2]))
    elif addr == S_FLUSH:
        log.append((2, x[0], x[1], x[2]))
    else:
        return
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
uc.hook_add(UC_HOOK_CODE, hook, begin=STUB, end=STUB + 0x30)

def rand_weight(rng):
    k = rng.random()
    if k < 0.15: return struct.unpack('<f', struct.pack('<I', rng.getrandbits(32)))[0], None
    if k < 0.25: return None, rng.choice([0x7fc00000, 0x7f800001, 0xffc00001, 0x7f800000, 0x80000000, 0x3a83126f,
                                          0x3a83126e, 0xba83126f, 0x00000001])
    if k < 0.35: return rng.uniform(-0.002, 0.002), None
    return rng.choice([1.0, 0.5, -1.0, rng.uniform(-2, 2), rng.uniform(-300, 300)]), None

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 4000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    for _ in range(n):
        log.clear()
        flags = rng.choice([2, 2, 2, 0, rng.getrandbits(8)])
        copy = rng.randrange(NC)
        nkeys = rng.choice([0, 1, 2, 3, 4, 4])
        count = rng.choice([0, 1, 2, rng.randrange(1, 7)])
        bidx = [0, 1, 2, 3, rng.randrange(64, NBX)]
        nb = rng.choice([0, 1, 4, 5, rng.randrange(0, NBX + 1), NBX])
        out_present = [rng.random() < 0.85 for _ in range(NBI)]
        out_flags = [[rng.choice([0, 2, rng.getrandbits(8)]) for _ in range(NC)] for _ in range(NBI)]
        src_flags = [rng.getrandbits(8) for _ in range(NBI)]
        sizes = [rng.getrandbits(32) for _ in range(NBI)]
        strides = [rng.randrange(16, 49) for _ in range(NBI)]
        nattr = NA
        attrs = [(rng.choice(FORMATS), rng.randrange(0, 17), rng.randrange(NBI)) for _ in range(nattr)]
        table = bytes(rng.choice([0, 0, rng.randrange(1, nattr + 1)]) for _ in range(20 * NK))
        wts = []
        for _ in range(4):
            f, bits = rand_weight(rng)
            wts.append(struct.pack('<f', f) if bits is None else struct.pack('<I', bits))
        regions = bytes(rng.getrandbits(8) for _ in range(NREG * RSZ))

        uc.mem_write(D, bytes(0x4000))
        uc.mem_write(ITEM, struct.pack('<Q', RES) + bytes([flags]) + bytes(0x1f) + struct.pack('<Q', WEIGHTS) +
                     bytes(0x18) + struct.pack('<Q', OUTS))
        uc.mem_write(RES + 0x10, struct.pack('<Q', V))
        uc.mem_write(RES + 0x28, struct.pack('<Q', TABLE))
        uc.mem_write(RES + 0x5c, bytes([nkeys]))
        uc.mem_write(V + 0x08, struct.pack('<Q', ATTRS))
        uc.mem_write(V + 0x28, struct.pack('<QQQ', SRCS, SIZES, STRIDES))
        uc.mem_write(V + 0x4d, bytes([nb]))
        uc.mem_write(V + 0x50, struct.pack('<I', count))
        for i, (fmt, off, js) in enumerate(attrs):
            uc.mem_write(ATTRS + 0x10 * i + 8, struct.pack('<IHB', fmt, off, bidx[js]))
        uc.mem_write(TABLE, table)
        uc.mem_write(WEIGHTS, b''.join(wts))
        for j in range(NBI):
            bi = bidx[j]
            outrec = RECS + 0x200 * j
            if out_present[j]:
                uc.mem_write(OUTS + 8 * bi, struct.pack('<Q', outrec))
            for c in range(NC):
                uc.mem_write(outrec + 0x48 * c, bytes([0, out_flags[j][c]]) + bytes(6) + struct.pack('<Q', NVN0 + j * NC + c))
            srec = RECS + 0x200 * j + 0x180
            uc.mem_write(SRCS + 8 * bi, struct.pack('<Q', srec))
            uc.mem_write(srec, bytes([0, src_flags[j]]) + bytes(6) + struct.pack('<Q', NVN0 + NBI * NC + j))
            uc.mem_write(SIZES + 0x10 * bi, struct.pack('<I', sizes[j]))
            uc.mem_write(STRIDES + 0x10 * bi, struct.pack('<i', strides[j]))
        uc.mem_write(REG, regions)

        uc.reg_write(UC_ARM64_REG_SP, STK + 0x8000)
        uc.reg_write(UC_ARM64_REG_X0, ITEM)
        uc.reg_write(UC_ARM64_REG_X1, copy | (rng.getrandbits(32) << 32))   # w1: the upper half not read
        uc.reg_write(UC_ARM64_REG_X30, END)
        uc.ctl_flush_tb()
        try:
            uc.emu_start(0x814e7dc0, END, count=2000000)
        except UcError:
            print(hex(uc.reg_read(UC_ARM64_REG_PC)), file=sys.stderr)
            raise
        assert uc.reg_read(UC_ARM64_REG_PC) == END, hex(uc.reg_read(UC_ARM64_REG_PC))

        out.write(struct.pack('<BIBBI', flags, copy, nkeys, nb, count) + bytes(bidx) + bytes(out_present))
        out.write(b''.join(bytes(f) for f in out_flags) + bytes(src_flags))
        out.write(struct.pack('<5I', *sizes) + struct.pack('<5i', *strides))
        for fmt, off, js in attrs:
            out.write(struct.pack('<IHB', fmt, off, js))
        out.write(table + b''.join(wts) + regions)
        out.write(bytes(uc.mem_read(REG, NREG * RSZ)))
        out.write(struct.pack('<I', len(log)))
        for e in log:
            out.write(struct.pack('<IQQQ', *e))

main()
