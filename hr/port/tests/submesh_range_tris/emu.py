# Runs the engine's draw_mesh_submesh_range_tris 0x83607840 (one indexed draw of the submeshes [first, first + count) of
# a LOD mesh, returning the triangles) under unicorn with its real callees (gpu_buffer_address_get 0x8002a5f0, draw_elements_instanced
# 0x8008f840 with nvn_primitive_from_g3d / nvn_index_type_from_g3d and 0x812c3500) and writes the cases with the engine's
# results for host.cpp / host_libs.cpp. Stubs: nvnBufferGetAddress (returns the case's address; logs the buffer) and
# nvnCommandBufferDrawElementsInstanced (logs its eight arguments). pacibsp / autibsp / retab patched.
# Inputs: submesh tables of 1..12 entries (offsets ascending or random, counts with bit 31 at times), first / count
# inside the table, primitives 0..9, index formats 0..2, base vertices, instance counts and base instances incl. 0
# and negative, the command holder at a1 + 8 (its +0xd0 the NVN command buffer).
# File: u32 n; per case: the inputs in host order, then the log (u32 count; per entry u32 kind, 8 x u64 arguments) and s32 the result.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/submesh_range_tris/emu.py <cases.bin> [n] [seed]
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for lo, hi in ((0x8029fef0, 0x8029ffa0), (0x83607840, 0x83607900), (0x8008f840, 0x8008f8e0), (0x8002a5f0, 0x8002a630)):
    for a in range(lo, hi, 4):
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
uc.mem_map(D, 0x10000)
uc.mem_map(STK, 0x10000)
uc.mem_map(STUB, 0x1000)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)


def run(entry, args, stop=END, sp_words=None):
    uc.reg_write(UC_ARM64_REG_SP, STK + 0x8000)
    if sp_words:
        for off, v in sp_words:
            uc.mem_write(STK + 0x8000 + off, struct.pack('<Q', v))
    for r, v in zip((UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2, UC_ARM64_REG_X3, UC_ARM64_REG_X4,
                     UC_ARM64_REG_X5, UC_ARM64_REG_X6, UC_ARM64_REG_X7), args):
        uc.reg_write(r, v & 0xffffffffffffffff)
    uc.reg_write(UC_ARM64_REG_X30, END)
    uc.ctl_flush_tb()
    uc.emu_start(entry, stop, count=100000)
    assert uc.reg_read(UC_ARM64_REG_PC) == stop, hex(uc.reg_read(UC_ARM64_REG_PC))
    return uc.reg_read(UC_ARM64_REG_X0)

S_ADDR, S_DRAW = STUB, STUB + 0x10
uc.mem_write(0x84d674a8, struct.pack('<Q', S_ADDR))
uc.mem_write(0x84d67d68, struct.pack('<Q', S_DRAW))
TABLE, MESH, WRAP, HOLDER = D, D + 0x200, D + 0x300, D + 0x400
log = []
address = [0]


def hook(uc, addr, size, ud):
    x = [uc.reg_read(r) for r in (UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2, UC_ARM64_REG_X3,
                                   UC_ARM64_REG_X4, UC_ARM64_REG_X5, UC_ARM64_REG_X6, UC_ARM64_REG_X7)]
    if addr == S_ADDR:
        log.append((0, [x[0]] + [0] * 7))
        uc.reg_write(UC_ARM64_REG_X0, address[0])
    elif addr == S_DRAW:
        # (cmd, mode, type, count, address, base vertex, base instance, instance count): the 32-bit ones as words
        log.append((1, [x[0], x[1] & 0xffffffff, x[2] & 0xffffffff, x[3] & 0xffffffff, x[4], x[5] & 0xffffffff,
                        x[6] & 0xffffffff, x[7] & 0xffffffff]))
    else:
        return
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))


uc.hook_add(UC_HOOK_CODE, hook, begin=STUB, end=STUB + 0x20)


def s32(rng):
    return rng.choice([0, 1, 2, -1, rng.randrange(0, 100), rng.getrandbits(32) - (1 << 31)])


def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 20000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    for _ in range(n):
        k = rng.randrange(1, 13)
        fmt = rng.randrange(3)
        offs = []
        pos = rng.choice([0, rng.randrange(0, 0x1000) << fmt])
        for _ in range(k):
            offs.append(pos & 0xffffffff)
            pos += rng.randrange(0, 600) << fmt
        if rng.random() < 0.1:
            offs = [rng.getrandbits(32) for _ in range(k)]
        counts = [rng.choice([rng.randrange(0, 600), rng.randrange(0, 600) | 0x80000000, rng.getrandbits(32)])
                  for _ in range(k)]
        table = b''.join(struct.pack('<II', o, c) for o, c in zip(offs, counts)) + bytes(8 * (16 - k))
        first = rng.randrange(k)
        count = rng.randrange(1, k - first + 1)
        prim = rng.randrange(10)
        base_vertex = rng.choice([0, rng.randrange(0, 70000), rng.getrandbits(32)])
        instances, base_instance = s32(rng), s32(rng)
        address[0] = rng.choice([0, rng.getrandbits(40) << 8, rng.getrandbits(64)])
        nvn_buffer = rng.getrandbits(48)
        nvn_cmd = rng.getrandbits(48)
        uc.mem_write(D, bytes(0x1000))
        uc.mem_write(TABLE, table)
        uc.mem_write(MESH, struct.pack('<Q', TABLE))
        uc.mem_write(MESH + 0x10, struct.pack('<Q', WRAP))
        uc.mem_write(MESH + 0x24, struct.pack('<IIII', prim, fmt, 0, base_vertex))
        uc.mem_write(MESH + 0x34, struct.pack('<H', k))
        uc.mem_write(WRAP + 8, struct.pack('<Q', nvn_buffer))
        uc.mem_write(HOLDER + 8 + 0xd0, struct.pack('<Q', nvn_cmd))
        log.clear()
        hi = rng.getrandbits(32) << 32
        r = run(0x83607840, (rng.getrandbits(64), HOLDER, MESH, first | hi, count | hi, instances & 0xffffffff | hi, base_instance & 0xffffffff | hi))
        out.write(struct.pack('<I', k) + table + struct.pack('<IIIiiiiQQQ', prim, fmt, base_vertex, first, count,
                                                            instances, base_instance, address[0], nvn_buffer, nvn_cmd))
        out.write(struct.pack('<I', len(log)))
        for kind, args in log:
            out.write(struct.pack('<I8Q', kind, *args))
        out.write(struct.pack('<I', r & 0xffffffff))


main()
