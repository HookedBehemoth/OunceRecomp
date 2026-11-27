# Runs the node setup functions under unicorn and writes the cases for host.cpp:
#   kind 0: f_80a36ff0 whole (x0 the node, x1 the arguments); f_80062b70 is a stub that logs its arguments (the
#           format string read from the image) and writes a random byte string into the buffer (0..0x1f bytes and a
#           terminator, or 0x20 bytes without one; now and then lengths of 7..11 around the crc steps); in 8% of the
#           calls it also rewrites the {pointer, size} block, which f_80062b70 itself never does but f_80a36ff0 reloads
#           after the call: the pointer to the node's name (+0x40, so B19 runs) with a size 1..0x20, or the size alone;
#           libc_memcpy (0x83c62370) is done in Python.
#   kind 1: f_83a6a4e0 whole (x0 the parent, w1 the index -1..4 with a junk upper half, x2 the child or null).
# Inputs: nodes with random bytes, chains of 0..20 ancestors (the path shift wraps mod 32), parents whose slot is taken
# or free, child indices -1..7 (the sign-extended slot), random serials (now and then 0..3) / levels / lz words.
# pacibsp / retab patched.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/terrain_node_init/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 kind, u64 x0, u64 x1, u64 x2, u32 the engine's w0, u32 region length R, the region
# before (R bytes) and after; u32 format calls (0 or 1): the format string (16 bytes), u32 w2, w3, w4, u32 the
# bytes written count, the bytes, u64 the rewritten pointer (0: none), i32 the rewritten size (0: none).
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
D, RSIZE = 0x10000000, 0x4000
STK, STUB = 0x20000000, 0x30000000
END = STUB + 0x800
FNS = [(0x80a36ff0, 0x80a371c8), (0x83a6a4e0, 0x83a6a51c)]
FMT, MEMCPY = 0x80062b70, 0x83c62370
ARGS = D + 0x3000

img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for lo, hi in FNS:
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff):
            struct.pack_into('<I', img, a - B, 0xd503201f)
        elif w == 0xd65f0fff:
            struct.pack_into('<I', img, a - B, 0xd65f03c0)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
uc.mem_map(D, RSIZE)
uc.mem_map(STK, 0x10000)
uc.mem_map(STUB, 0x1000)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)

RANGE = set()
for lo, hi in FNS:
    RANGE.update(range(lo, hi, 4))
hits = set()
state = {}

def code(uc, addr, size, ud):
    hits.add(addr)

for lo, hi in FNS:
    uc.hook_add(UC_HOOK_CODE, code, begin=lo, end=hi - 4)

def ret(uc):
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))

def fmt(uc, addr, size, ud):
    rng = state['rng']
    x0 = uc.reg_read(UC_ARM64_REG_X0)
    ptr, sz = struct.unpack('<Qi', uc.mem_read(x0, 12))
    f = bytes(uc.mem_read(uc.reg_read(UC_ARM64_REG_X1), 16))
    r = rng.random()
    if r < 0.4:
        n = rng.choice((7, 8, 9, 10, 11))
    else:
        n = rng.randrange(0, sz + 1)
    if n < sz and rng.random() < 0.1:
        n = sz                           # unterminated: the whole buffer (f_80a36ff0 clears its last byte)
    data = bytes(rng.choice(b'0123456789ABCDEF') if rng.random() < 0.9 else rng.randrange(1, 256) for _ in range(n))
    if n < sz:
        data += b'\0'
    uc.mem_write(ptr, data)
    # the {pointer, size} rewritten (f_80062b70 never does: f_80a36ff0 reloads both after the call): the node's name
    # (+0x40, B19) or a size 1..0x20 over the same buffer
    nptr = nsz = 0
    r = rng.random()
    if r < 0.04:
        nptr = state['node'] + 0x40
        nsz = rng.randrange(1, 0x21)
    elif r < 0.08:
        nsz = rng.randrange(1, 0x21)
    if nptr or nsz:
        uc.mem_write(x0, struct.pack('<Q', nptr or ptr) + struct.pack('<i', nsz or sz))
    state['fmt'].append((f, uc.reg_read(UC_ARM64_REG_X2) & 0xffffffff, uc.reg_read(UC_ARM64_REG_X3) & 0xffffffff,
                         uc.reg_read(UC_ARM64_REG_X4) & 0xffffffff, data, nptr, nsz))
    ret(uc)

def memcpy(uc, addr, size, ud):
    x0, x1, x2 = (uc.reg_read(r) for r in (UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2))
    if x2:
        uc.mem_write(x0, bytes(uc.mem_read(x1, x2)))
    ret(uc)

uc.hook_add(UC_HOOK_CODE, fmt, begin=FMT, end=FMT)
uc.hook_add(UC_HOOK_CODE, memcpy, begin=MEMCPY, end=MEMCPY)

def run(pc, regs):
    for r in range(UC_ARM64_REG_X0, UC_ARM64_REG_X28 + 1):
        uc.reg_write(r, state['rng'].getrandbits(64))
    for r, v in regs:
        uc.reg_write(r, v)
    uc.reg_write(UC_ARM64_REG_SP, STK + 0x8000)
    uc.reg_write(UC_ARM64_REG_X30, END)
    uc.ctl_flush_tb()
    uc.emu_start(pc, END)
    assert uc.reg_read(UC_ARM64_REG_PC) == END, hex(uc.reg_read(UC_ARM64_REG_PC))

def node(i): return D + 0x100 + i * 0x60

def build(rng, mem):
    for i in range(40):
        a = node(i) - D
        mem[a:a + 0x58] = bytes(rng.getrandbits(8) for _ in range(0x58))
        struct.pack_into('<QQQQQ', mem, a + 0x18, 0, 0, 0, 0, 0)
    # a chain 1..20 above node 1 (node 0 is the subject)
    depth = rng.choice((0, 1, 2, 3, rng.randrange(0, 21), rng.randrange(15, 21)))
    for k in range(1, depth + 1):
        parent = node(k + 1) if k < depth else 0
        struct.pack_into('<Q', mem, node(k) - D + 0x18, parent)
    return depth

def main():
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 1000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    state['rng'] = rng
    out = open(sys.argv[1], 'wb')
    out.write(struct.pack('<I', n))
    for k in range(n):
        kind = 0 if k % 4 else 1
        mem = bytearray(RSIZE)
        depth = build(rng, mem)
        state['fmt'] = []
        state['node'] = node(0)
        if kind == 0:
            parent = node(1) if depth and rng.random() < 0.9 else 0
            idx = rng.choice((0, 1, 2, 3, -1, 4, 7, rng.randrange(0, 4)))
            if parent and (rng.random() < 0.2 or idx == -1):
                # (index -1 is the parent's own parent slot: linked into it, the node would be its parent's parent)
                struct.pack_into('<Q', mem, parent - D + 0x20 + 8 * idx, node(30))
            # the serial now and then 0..3 (a slot index too: the arguments' words told apart)
            struct.pack_into('<QiIIB', mem, ARGS - D, parent, idx, rng.getrandbits(32),
                             rng.getrandbits(32) if rng.random() < 0.8 else rng.randrange(4), rng.getrandbits(8))
            regs = [(UC_ARM64_REG_X0, node(0)), (UC_ARM64_REG_X1, ARGS)]
            x = (node(0), ARGS, 0)
            pc = FNS[0][0]
        else:
            idx = rng.choice((0, 1, 2, 3, -1, 4))
            parent = node(1)
            if rng.random() < 0.3:
                struct.pack_into('<Q', mem, parent - D + 0x20 + 8 * idx, node(30))
            child = node(0) if rng.random() < 0.85 else 0
            w1 = (rng.getrandbits(32) << 32) | (idx & 0xffffffff)
            regs = [(UC_ARM64_REG_X0, parent), (UC_ARM64_REG_X1, w1), (UC_ARM64_REG_X2, child)]
            x = (parent, w1, child)
            pc = FNS[1][0]
        uc.mem_write(D, bytes(mem))
        run(pc, regs)
        after = bytes(uc.mem_read(D, RSIZE))
        out.write(struct.pack('<IQQQII', kind, *x, uc.reg_read(UC_ARM64_REG_X0) & 0xffffffff, RSIZE))
        out.write(bytes(mem))
        out.write(after)
        out.write(struct.pack('<I', len(state['fmt'])))
        for f, w2, w3, w4, data, nptr, nsz in state['fmt']:
            out.write(f + struct.pack('<IIII', w2, w3, w4, len(data)) + data + struct.pack('<Qi', nptr, nsz))
    miss = sorted(RANGE - hits)
    print('coverage: %d / %d' % (len(RANGE & hits), len(RANGE)), file=sys.stderr)
    print('unreached: ' + (' '.join('%x' % a for a in miss) or 'none'), file=sys.stderr)

main()
