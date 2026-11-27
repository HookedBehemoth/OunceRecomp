# Runs the engine's f_80a36390 (the texture descriptor list's get or add) and f_80a364e0 (one node's resources by slot)
# under unicorn and writes the cases for host.cpp.
# f_80a36390: random lists (counts 0..20 against capacities 0..24, duplicate kinds, a free list of 1..4 descriptors
# over a 0xa5 / random fill), the queried kind present or not.
# f_80a364e0: random descriptor lists (0..16 entries, duplicate kinds), 0..20 records whose resources have a listed
# kind or are null, a node with prior mask bits; the callback (vfunc +0) and the allocator's vfunc +0x30 are logging
# stubs ([g_84e9f498] nonzero, x1 the allocator object), libc_memset done in Python, pacibsp / retab patched.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/terrain_resource_slots/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 kind (0 get or add, 1 resources), the data region before (kRegion bytes), the
# arguments, then the engine's result: u64 x0, the call log, the data region after.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
D, REGION = 0x10000000, 0x4000
STK, STUB = 0x20000000, 0x30000000
CB, AL = STUB, STUB + 0x10
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for a in (0x80a36390, 0x80a364e0):
    struct.pack_into('<I', img, a - B, 0xd503201f)      # pacibsp -> nop
for a in (0x80a364d4, 0x80a36660):
    struct.pack_into('<I', img, a - B, 0xd65f03c0)      # retab -> ret
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
uc.mem_map(D, REGION)
uc.mem_map(STK, 0x10000)
uc.mem_map(STUB, 0x1000)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
uc.mem_write(0x84e9f498, struct.pack('<Q', D + 0x3f00))  # [g_84e9f498] nonzero: the allocator object's vfunc

MEMSET = 0x83c62360
END = 0x30000800
state = {}

def hook(uc, addr, size, ud):
    if addr == MEMSET:
        x0, w1, x2 = (uc.reg_read(r) for r in (UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2))
        uc.mem_write(x0, bytes([w1 & 0xff]) * x2)
        uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
    elif addr == CB:
        i = uc.reg_read(UC_ARM64_REG_X1) & 0xffffffff
        v = state['res'][i] if i < len(state['res']) else 0
        state['log'].append((1, i, v))
        uc.reg_write(UC_ARM64_REG_X0, v)
    elif addr == AL:
        w1, w2 = uc.reg_read(UC_ARM64_REG_X1) & 0xffffffff, uc.reg_read(UC_ARM64_REG_X2) & 0xffffffff
        state['log'].append((2, w1, w2))
        uc.reg_write(UC_ARM64_REG_X0, D + 0x3000)

uc.hook_add(UC_HOOK_CODE, hook, begin=MEMSET, end=MEMSET)
uc.hook_add(UC_HOOK_CODE, hook, begin=STUB, end=STUB + 0x20)

def run(pc, args):
    for r, v in zip((UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2, UC_ARM64_REG_X3, UC_ARM64_REG_X4), args):
        uc.reg_write(r, v)
    uc.reg_write(UC_ARM64_REG_SP, STK + 0x8000)
    uc.reg_write(UC_ARM64_REG_X30, END)
    uc.ctl_flush_tb()
    uc.emu_start(pc, END)
    assert uc.reg_read(UC_ARM64_REG_PC) == END, hex(uc.reg_read(UC_ARM64_REG_PC))
    return uc.reg_read(UC_ARM64_REG_X0)

def fill(rng):
    return bytes(rng.getrandbits(8) for _ in range(REGION)) if rng.random() < 0.5 else b'\xa5' * REGION

def kinds(rng, n):
    pool = [rng.getrandbits(8) for _ in range(rng.randint(1, 8))] + [0, 1, 7, 8, 0x8a, 0x92, 0x9a]
    return [rng.choice(pool) for _ in range(n)]

def case_get(rng):
    mem = bytearray(fill(rng))
    cap = rng.randint(0, 24)
    cnt = rng.randint(0, 20) if rng.random() < 0.15 else rng.randint(0, min(cap, 20))
    ks = kinds(rng, cnt)
    ent = lambda k: D + 0x400 + k * 0x1d0              # 24 descriptors of 0x1d0 bytes from D+0x400 (to D+0x2fc0)
    items = list(range(cnt))
    rng.shuffle(items)
    for j, e in enumerate(items):
        struct.pack_into('<Q', mem, 0x100 + 8 * j, ent(e))
        mem[ent(e) - D] = ks[j]
    nfree = rng.randint(1, 4)
    free = [ent(20 + k) for k in range(nfree)]
    for k, a in enumerate(free):
        struct.pack_into('<Q', mem, a - D, free[k + 1] if k + 1 < nfree else (0 if rng.random() < 0.5 else ent(23)))
    struct.pack_into('<iiQQ', mem, 0, cnt, cap, D + 0x100, free[0])
    kind = rng.choice(ks) if ks and rng.random() < 0.4 else rng.choice(kinds(rng, 1) + [rng.getrandbits(8)])
    mem[0x80] = kind
    uc.mem_write(D, bytes(mem))
    state['log'] = []
    x0 = run(0x80a36390, (D, D + 0x80))
    return struct.pack('<I', 0) + bytes(mem) + struct.pack('<B', kind), x0

def case_res(rng):
    mem = bytearray(fill(rng))
    cnt = rng.randint(0, 16)
    ks = kinds(rng, cnt)
    for j in range(cnt):
        struct.pack_into('<Q', mem, 0x80 + 8 * j, D + 0x200 + 0x10 * j)
        mem[0x200 + 0x10 * j] = ks[j]
    struct.pack_into('<iiQ', mem, 0x40, cnt, rng.randint(cnt, 32), D + 0x80)
    mask = 0 if rng.random() < 0.5 else rng.getrandbits(16) & rng.getrandbits(16)
    struct.pack_into('<I', mem, 0xc, mask)
    n = rng.randint(0, 20)
    res = []
    for i in range(n):
        if not ks or rng.random() < 0.2:
            res.append(0)
        else:
            a = D + 0x800 + 0x20 * i
            mem[a - D + 0x10] = rng.choice(ks)
            res.append(a)
    struct.pack_into('<Q', mem, 0x1000, D + 0x1010)        # the callback object and its vtable
    struct.pack_into('<Q', mem, 0x1010, CB)
    struct.pack_into('<Q', mem, 0x1100, D + 0x1110)        # the allocator object
    struct.pack_into('<Q', mem, 0x1110 + 0x30, AL)
    uc.mem_write(D, bytes(mem))
    state['log'], state['res'] = [], res
    run(0x80a364e0, (D, D + 0x1100, n, D + 0x40, D + 0x1000))
    return struct.pack('<I', 1) + bytes(mem) + struct.pack('<I', n), 0

def main():
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 2000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out = open(sys.argv[1], 'wb')
    out.write(struct.pack('<I', n))
    for c in range(n):
        head, x0 = (case_get if c % 2 == 0 else case_res)(rng)
        out.write(head + struct.pack('<QI', x0, len(state['log'])))
        for e in state['log']:
            out.write(struct.pack('<IQQ', *e))
        out.write(bytes(uc.mem_read(D, REGION)))

main()
