# Runs the engine's cull_query_block_alloc 0x8366d570, cull_query_result_read 0x8356ae30, cull_instance_lod_flush
# 0x835b21f0 and cull_arena_commit 0x81236090 under unicorn and writes the cases for host.cpp.
# The NVN procs (through their pfn words), the buffer's alignment vfunc (when not one of the two devirtualized
# ones, which run from the image), os_get_tls_value, GetCurrentCoreNumber are logging stubs returning scripted
# values; libc_memset is done in Python; pacibsp / autibsp / retab patched.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/cull_bookkeeping/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 kind (0 alloc, 1 result read, 2 LOD flush, 3 arena commit), u64 args[4], u32 n_ret,
# u64 ret[n_ret] (the stubs' return values in call order), the data region before; then the engine's u64 x0, u32
# n_log, n_log · (u32 proc, u64 a, u64 b, u64 c), the data region after.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
D, REGION = 0x10000000, 0x10000
STK, STUB = 0x20000000, 0x30000000
END = STUB + 0x800
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for a in (0x8366d570, 0x8356ae30, 0x835b21fc, 0x81236098):
    struct.pack_into('<I', img, a - B, 0xd503201f)      # pacibsp -> nop
for a in (0x835b2328, 0x8123612c):
    struct.pack_into('<I', img, a - B, 0xd503201f)      # autibsp -> nop
for a in (0x8366d7e4, 0x8356aea4):
    struct.pack_into('<I', img, a - B, 0xd65f03c0)      # retab -> ret
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
uc.mem_map(D, REGION)
uc.mem_map(STK, 0x10000)
uc.mem_map(STUB, 0x1000)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)

# the procs: (pfn word, stub) and the proc numbers of the log (host.cpp's Proc)
P_FLAGS, P_INVAL, P_FLUSH, P_FIN, P_DEV, P_DEF, P_STOR, P_INIT, P_ALIGN, P_TLS, P_CORE = range(11)
PFN = {0x84d673b8: P_FLAGS, 0x84d67398: P_INVAL, 0x84d67390: P_FLUSH, 0x84d67498: P_FIN, 0x84d67450: P_DEV,
       0x84d67458: P_DEF, 0x84d67460: P_STOR, 0x84d67488: P_INIT}
for w, p in PFN.items():
    uc.mem_write(w, struct.pack('<Q', STUB + 0x10 * p))
ALIGN_STUB = STUB + 0x10 * P_ALIGN
PLT_TLS, PLT_CORE, PLT_MEMSET = 0x83c61cf0, 0x83c61f60, 0x83c62360
DEFAULT_ALIGN, FIELD_ALIGN = 0x8002a580, 0x80365940       # [g_84cb56e0], [g_84cb4fa8]

state = {}

def ret_to_lr(uc):
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))

def hook(uc, addr, size, ud):
    x = [uc.reg_read(r) for r in (UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2, UC_ARM64_REG_X3)]
    if addr == PLT_MEMSET:
        uc.mem_write(x[0], bytes([x[1] & 0xff]) * x[2])
        ret_to_lr(uc)
        return
    if addr == PLT_TLS:
        state['log'].append((P_TLS, x[0] & 0xffffffff, 0, 0))
        uc.reg_write(UC_ARM64_REG_X0, state['ret'].pop(0))
        ret_to_lr(uc)
        return
    if addr == PLT_CORE:
        state['log'].append((P_CORE, 0, 0, 0))
        uc.reg_write(UC_ARM64_REG_X0, state['ret'].pop(0))
        ret_to_lr(uc)
        return
    p = (addr - STUB) // 0x10
    if p == P_FLAGS:
        state['log'].append((p, x[0], 0, 0))
        uc.reg_write(UC_ARM64_REG_X0, state['ret'].pop(0))
    elif p in (P_INVAL, P_FLUSH):
        state['log'].append((p, x[0], x[1], x[2]))
    elif p in (P_FIN, P_DEF):
        state['log'].append((p, x[0] if p == P_FIN else 0, 0, 0))
    elif p == P_DEV:
        state['log'].append((p, x[1], 0, 0))
    elif p == P_STOR:
        state['log'].append((p, x[1], x[2], x[3] & 0xffffffff))
    elif p == P_INIT:
        state['log'].append((p, x[0], 0, 0))
    elif p == P_ALIGN:
        state['log'].append((p, x[0], 0, 0))
        uc.reg_write(UC_ARM64_REG_X0, state['ret'].pop(0))

uc.hook_add(UC_HOOK_CODE, hook, begin=STUB, end=STUB + 0x10 * 11)
for a in (PLT_TLS, PLT_CORE, PLT_MEMSET):
    uc.hook_add(UC_HOOK_CODE, hook, begin=a, end=a)

FUNCS = ((0x8366d570, 0x8366d818), (0x8356ae30, 0x8356aed8), (0x835b21f0, 0x835b2440), (0x81236090, 0x81236144))
seen = set()

def cover(uc, addr, size, ud):
    seen.add(addr)

for lo, hi in FUNCS:
    uc.hook_add(UC_HOOK_CODE, cover, begin=lo, end=hi - 4)

def run(pc, args):
    for r, v in zip((UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2, UC_ARM64_REG_X3), args):
        uc.reg_write(r, v)
    uc.reg_write(UC_ARM64_REG_SP, STK + 0x8000)
    uc.reg_write(UC_ARM64_REG_X30, END)
    uc.ctl_flush_tb()
    uc.emu_start(pc, END, count=100000)
    assert uc.reg_read(UC_ARM64_REG_PC) == END, hex(uc.reg_read(UC_ARM64_REG_PC))
    return uc.reg_read(UC_ARM64_REG_X0)

def u32(rng, lo=0, hi=0xffffffff):
    return rng.randint(lo, hi)

def put(mem, off, fmt, *v):
    struct.pack_into('<' + fmt, mem, off, *v)

def fill(rng):
    return bytearray(rng.getrandbits(8 * REGION).to_bytes(REGION, 'little')) if rng.random() < 0.7 else \
        bytearray(b'\xa5' * REGION)

def pick(rng, *choices):
    return rng.choice(choices)

# ---- 0: cull_query_block_alloc (pool D, blocks D+0x200 (8 · 0x80), flags D+0x800 (0x800), memory pool D+0x1000,
# its base D+0x1200, device holder D+0x1300, live counter object D+0x1400 (+0xd34), frame object D+0x2200)
def case_alloc(rng):
    mem = fill(rng)
    n = pick(rng, 1, 2, 2, 3, 32, rng.randint(0, 0x200), rng.randint(1, 8), 0)
    cap = pick(rng, rng.randint(0, 0x400), rng.randint(0, 16), 0xffffffff, 0)
    cursor = pick(rng, rng.randint(0, 0x400), rng.randint(0, cap) if cap < 0x1000 else 0, 0xfffffff0, cap)
    put(mem, 0x08, 'I', cap)
    for i in range(3):
        put(mem, 0x0c + 4 * i, 'I', pick(rng, u32(rng), rng.randint(0, 0x400), (cursor + rng.randint(-4, 40)) & 0xffffffff,
                                          rng.randint(0, n + 2)))
    put(mem, 0x18, 'I', cursor)
    ring = pick(rng, rng.randint(1, 10), 0, rng.randint(1, 3), 0xffffffff)
    index = pick(rng, rng.randint(0, 12), u32(rng))
    for i in range(3):
        put(mem, 0xdc + 4 * i, 'I', pick(rng, index, u32(rng), rng.randint(0, 12)))
    put(mem, 0xd8, 'I', ring)
    put(mem, 0xe8, 'I', index)
    put(mem, 0x138, 'I', pick(rng, rng.randint(0, 5), u32(rng)))
    put(mem, 0x128, 'I', pick(rng, rng.randint(0, 8), 8, 0))
    put(mem, 0x130, 'Q', D + 0x200)
    put(mem, 0x68, 'I', pick(rng, rng.randint(0, 0x600), 0, 0x600))
    put(mem, 0x70, 'Q', pick(rng, D + 0x800, D + 0x800, 0))
    mp = pick(rng, D + 0x1000, D + 0x1000, 0)
    put(mem, 0x38, 'Q', mp)
    put(mem, 0x30, 'Q', rng.getrandbits(64))
    put(mem, 0x1110, 'Q', pick(rng, D + 0x1200, 0))
    for b in range(8):
        put(mem, 0x200 + 0x80 * b + 0x20, 'Q', D + 0x800 + rng.randint(0, 0x600))
    put(mem, 0x1300, 'Q', D + 0x1300)                     # [[g_84cacc98]] = D+0x1300 (+0x170: the device)
    uc.mem_write(0x84e9f6c8, struct.pack('<Q', D + 0x1300))
    uc.mem_write(0x84e9fca8, struct.pack('<Q', D + 0x1400))
    uc.mem_write(0x84e9fc78, struct.pack('<Q', D + 0x2200))
    uc.mem_write(D, bytes(mem))
    state['log'], state['ret'] = [], []
    x0 = run(0x8366d570, (D, n))
    return (0, (D, n, 0, 0), [], mem, x0)

# ---- 1: cull_query_result_read (block D, sources D+0x100 / D+0x180, memory pools D+0x200 / D+0x300, reports
# D+0x1000.., res D+0x8000)
def case_read(rng):
    mem = fill(rng)
    a2 = pick(rng, rng.randint(0, 8), rng.randint(-8, 8), u32(rng) - (1 << 31))
    a3 = pick(rng, rng.randint(0, 40), rng.randint(-40, 40), u32(rng) - (1 << 31))
    spr = pick(rng, rng.randint(0, 64), rng.getrandbits(16))
    put(mem, 0x0c, 'H', spr)
    mem_b = pick(rng, 0, D + 0x200, D + 0x300)
    src = pick(rng, 0, D + 0x100, D + 0x180)
    put(mem, 0x40, 'Q', mem_b)
    put(mem, 0x48, 'Q', src)
    put(mem, 0x110, 'Q', pick(rng, 0, D + 0x200, D + 0x300))
    put(mem, 0x190, 'Q', pick(rng, 0, D + 0x200, D + 0x300))
    put(mem, 0x300, 'Q', D + 0x1000)
    put(mem, 0x400, 'Q', pick(rng, D + 0x1000, 0))
    base = 0
    if src:
        m = struct.unpack_from('<Q', mem, src - D + 0x10)[0]
        if m:
            base = struct.unpack_from('<Q', mem, m - D + 0x100)[0]
    slot = (a2 * spr + a3) & 0xffffffff
    target = D + 0x1000 + rng.randint(0, 0x6ff8 // 8) * 8 if rng.random() < 0.9 else D + 0x1000 + rng.randint(0, 0x6ff8)
    put(mem, 0x30, 'Q', (target - base - (slot << 5)) & 0xffffffffffffffff)
    if rng.random() < 0.2:
        put(mem, target - D, 'Q', 0)
    uc.mem_write(D, bytes(mem))
    ret = [pick(rng, 0, 4, 0xffffffff, 0xfffffffb, u32(rng))]
    state['log'], state['ret'] = [], list(ret)
    x0 = run(0x8356ae30, (D, D + 0x8000, a2 & 0xffffffff, a3 & 0xffffffff))
    return (1, (D, D + 0x8000, a2 & 0xffffffff, a3 & 0xffffffff), ret[:len(ret) - len(state['ret'])], mem, x0)

# ---- 2: cull_instance_lod_flush (instance D, buffer D+0x100, vtable D+0x200, memory pool D+0x300, the member
# layout chain D+0x400 / D+0x500 / D+0x600 (+0x64), the CPU mapping D+0x4000)
def case_flush(rng):
    mem = fill(rng)
    put(mem, 0x10, 'Q', D + 0x100)
    fl = rng.getrandbits(16)
    if rng.random() < 0.85: fl |= 0x20
    put(mem, 0x86, 'H', fl)
    put(mem, 0x84, 'H', rng.randint(0, 3))
    put(mem, 0x88, 'H', rng.getrandbits(16))
    put(mem, 0x100, 'Q', D + 0x200)
    put(mem, 0x118, 'Q', D + 0x4000)
    put(mem, 0x120, 'Q', rng.getrandbits(64))
    put(mem, 0x130, 'Q', pick(rng, D + 0x300, D + 0x300, 0))
    put(mem, 0x140, 'I', pick(rng, rng.randint(1, 0x200), rng.randint(1, 0x40), 1))   # >= 1: size + 0 - 1 does not wrap
                                                                                  # (the store would leave the region)
    put(mem, 0x148, 'H', rng.getrandbits(16))
    mem[0x14a] = rng.getrandbits(8)
    put(mem, 0x188, 'I', pick(rng, 1 << rng.randint(0, 9), rng.randint(0, 0x200), 0))
    fn = pick(rng, DEFAULT_ALIGN, FIELD_ALIGN, ALIGN_STUB)
    put(mem, 0x228, 'Q', fn)
    uc.mem_write(0x84ea25f0, struct.pack('<Q', D + 0x400))
    put(mem, 0x4a0, 'Q', D + 0x500)
    put(mem, 0x500, 'Q', D + 0x600)
    put(mem, 0x664, 'I', rng.randint(0, 0x100))
    uc.mem_write(D, bytes(mem))
    # in call order: the stub vfunc's four alignment calls (two per computation), then nvnMemoryPoolGetFlags
    ret = [pick(rng, 1 << rng.randint(0, 9), rng.randint(0, 0x200), 0, 0x100) for _ in range(4 if fn == ALIGN_STUB
                                                                                           else 0)]
    ret.append(pick(rng, 0, 4, u32(rng)))
    state['log'], state['ret'] = [], list(ret)
    x0 = run(0x835b21f0, (D, 0, 0, 0))
    used = len(ret) - len(state['ret'])
    return (2, (D, 0, 0, 0), ret[:used], mem, x0)

# ---- 3: cull_arena_commit (list D, the arena slots D+0x100 (10 · 0x18))
def case_commit(rng):
    mem = fill(rng)
    put(mem, 0, 'i', pick(rng, rng.randint(0, 2000), rng.randint(-2000, 2000), u32(rng) - (1 << 31)))
    put(mem, 8, 'Q', pick(rng, 0, rng.getrandbits(64), D + 0x2000))
    arena = rng.randint(0, 8)
    uc.mem_write(0x84ea2998, struct.pack('<Q', D + 0x100))
    tls_slot = u32(rng)
    uc.mem_write(0x84e9f7ac, struct.pack('<I', tls_slot))
    for s in range(10):
        if rng.random() < 0.5:   # small words: the low-water compare goes both ways
            put(mem, 0x100 + 0x18 * s, 'IIIIQ', rng.randint(0, 100), rng.randint(0, 300), rng.randint(0, 100),
                rng.getrandbits(32), rng.randint(0, 100) | (rng.getrandbits(32) << 32))
    t = pick(rng, 0, rng.randint(1, 9), rng.randint(1, 9) | (rng.getrandbits(32) << 32))
    ret = [t] + ([rng.randint(0, 8)] if t == 0 else [])
    if rng.random() < 0.4:   # the low-water word equal to the value (or one off): the unsigned compare's edge
        core = ((t & 0xffffffff) - 1) if t else ret[1]
        cnt = struct.unpack_from('<i', mem, 0)[0]
        cur = [struct.unpack_from('<Q', mem, 0x110 + 0x18 * k)[0] for k in range(10)]
        if struct.unpack_from('<Q', mem, 8)[0]:
            cur[arena] = ((cur[arena] + cnt * 0x28 + 0x3f) & ~0x3f) & 0xffffffffffffffff
        a0 = struct.unpack_from('<I', mem, 0x100 + 0x18 * (core + 1))[0]
        a8 = struct.unpack_from('<I', mem, 0x108 + 0x18 * core)[0]
        v = (a0 + a8 - (cur[core] & 0xffffffff)) & 0xffffffff
        put(mem, 0x104 + 0x18 * (core + 1), 'I', (v + rng.choice((0, 0, 1, -1))) & 0xffffffff)
    uc.mem_write(D, bytes(mem))
    state['log'], state['ret'] = [], list(ret)
    x0 = run(0x81236090, (D, arena, 0, 0))
    used = len(ret) - len(state['ret'])
    return (3, (D, arena, tls_slot, 0), ret[:used], mem, x0)

def main():
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 4000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out = open(sys.argv[1], 'wb')
    out.write(struct.pack('<I', n))
    cases = (case_alloc, case_read, case_flush, case_commit)
    for c in range(n):
        kind, args, ret, before, x0 = cases[c % 4](rng)
        out.write(struct.pack('<I4QI', kind, *args, len(ret)))
        for r in ret:
            out.write(struct.pack('<Q', r & 0xffffffffffffffff))
        out.write(bytes(before))
        out.write(struct.pack('<QI', x0, len(state['log'])))
        for e in state['log']:
            out.write(struct.pack('<IQQQ', *e))
        out.write(bytes(uc.mem_read(D, REGION)))
    for lo, hi in FUNCS:   # the instructions not reached (alignment nops past the end included)
        miss = [a for a in range(lo, hi, 4) if a not in seen]
        print('%x: %d of %d not reached %s' % (lo, len(miss), (hi - lo) // 4, ' '.join('%x' % a for a in miss[:24])),
              file=sys.stderr)

main()
