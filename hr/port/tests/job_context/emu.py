# Runs render_job_record's job context setup 0x80085560..0x80085b90 under unicorn and writes the cases for host.cpp.
# Entered at 0x80085560 (x8 = the scissor proc, x0..x2 its first arguments as 0x80085510..0x80085544 set them, w19 / w24 / w28 / w23 = the rectangle, x27 = the command buffer,
# x25 = K, the frame's [sp+0x88] / [sp+0x98] / [sp+0xc0] / [sp+0xc8]); stopped at 0x80085b90 (the observer test).
# The NVN procs (through their pfn words), os_get_tls_value and GetCurrentCoreNumber are logging stubs returning
# scripted values. The emulator asserts that the data region changes only at the views' +0x46a bytes and the stack
# only at ctx = sp+0x108..+0x288.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/job_context/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 n_writes, n_writes · (u32 offset, u32 size, bytes) (the region before, from zero),
# ctx before (0x180), u32 x, y, w, h, u64 cmd, holder, unk_c0, u32 tls slot, u32 n_ret, u64 ret[n_ret]; then the
# engine's u64 x20, ctx after (0x180), the four views' +0x46a bytes, u32 n_log, n_log · (u32 proc, u64 a[5]).
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
D, REGION = 0x10000000, 0x10000
STK, STUB = 0x20000000, 0x30000000
SP = STK + 0x4000
K, P, VIEWS, TABLE, ITEMS, SLOTS = 0x0, 0x1000, 0x2000, 0x3800, 0x4000, 0x5000
NVIEW = 4
img = open('work/re/oot/export/image.bin', 'rb').read()
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, img)
uc.mem_map(D, REGION)
uc.mem_map(STK, 0x8000)
uc.mem_map(STUB, 0x1000)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
P_SCISSOR, P_VIEWPORT, P_DEPTH, P_TLS, P_CORE = range(5)
for w, p in ((0x84d67e08, P_VIEWPORT), (0x84d67e30, P_DEPTH)):
    uc.mem_write(w, struct.pack('<Q', STUB + 0x10 * p))
PLT_TLS, PLT_CORE = 0x83c61cf0, 0x83c61f60
TLS_SLOT_WORD, SLOTS_WORD = 0x84e9f7ac, 0x84ea2998
LO, HI = 0x80085560, 0x80085b90
OOL = [(0x8008666c, 0x80086678), (0x800865dc, 0x800865e8), (0x8008699c, 0x800869b0), (0x80086c68, 0x80086c90),
       (0x80086d2c, 0x80086d5c), (0x80086d94, 0x80086db0), (0x80086ebc, 0x80086f68), (0x80086ff0, 0x80087000)]
state = {}
seen = set()

def hook(uc, addr, size, ud):
    x = [uc.reg_read(r) for r in (UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2, UC_ARM64_REG_X3,
                                  UC_ARM64_REG_X4)]
    if addr == PLT_TLS:
        state['log'].append((P_TLS, x[0] & 0xffffffff, 0, 0, 0, 0))
        uc.reg_write(UC_ARM64_REG_X0, state['ret'].pop(0))
    elif addr == PLT_CORE:
        state['log'].append((P_CORE, 0, 0, 0, 0, 0))
        uc.reg_write(UC_ARM64_REG_X0, state['ret'].pop(0))
    else:
        p = (addr - STUB) // 0x10
        if p == P_DEPTH:
            s = [uc.reg_read(r) & 0xffffffff for r in (UC_ARM64_REG_S0, UC_ARM64_REG_S1)]
            state['log'].append((p, x[0], s[0], s[1], 0, 0))
        else:
            state['log'].append((p, x[0], x[1] & 0xffffffff, x[2] & 0xffffffff, x[3] & 0xffffffff,
                                 x[4] & 0xffffffff))
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))

uc.hook_add(UC_HOOK_CODE, hook, begin=PLT_TLS, end=PLT_TLS)
uc.hook_add(UC_HOOK_CODE, hook, begin=PLT_CORE, end=PLT_CORE)
uc.hook_add(UC_HOOK_CODE, hook, begin=STUB, end=STUB + 0xfff)
uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, u: seen.add(a), begin=LO, end=0x80087000)

def f32(rng):
    r = rng.random()
    if r < 0.5: return struct.unpack('<I', struct.pack('<f', rng.uniform(-1e3, 1e3)))[0]
    if r < 0.6: return struct.unpack('<I', struct.pack('<f', rng.uniform(-2, 2)))[0]
    return rng.choice((0, 0x80000000, 0x3f800000, 0x7f800000, 0xff800000, 0x7fc00000, 0x7fa00001, 0xffc12345,
                       0x4f800000, 0x4f7fffff, 0xbf7fffff, 0xbf800000, 1, rng.getrandbits(32)))

BITS = (1, 6, 7, 8, 9, 11, 13, 14, 15, 16, 19, 20, 21, 22, 28, 31, 32)

def case(rng):
    w = []
    def put(off, fmt, *v):
        w.append((off, struct.pack('<' + fmt, *v)))
    flags = rng.getrandbits(64) if rng.random() < 0.2 else sum(1 << b for b in BITS if rng.random() < 0.3)
    nview = rng.randint(0, NVIEW)
    vi = rng.choice((0, 1, 2, 3, 4, 5, 0xff, 0xff, 0x101, 0x100, 0x1ff, rng.getrandbits(32)))
    put(K + 0, 'I', rng.getrandbits(32))
    put(K + 4, 'I', rng.choice((0, 1, 2, 3, 4, 5, 8, 9, 0x104, rng.getrandbits(32))))
    put(K + 8, 'I', vi)
    put(K + 0x10, 'I', rng.getrandbits(32))
    put(K + 0x14, 'i', rng.choice((-1, -1, 0, 1, 2, 3, 4, 5, -2, rng.getrandbits(31))))
    put(K + 0x18, 'Q', flags)
    put(K + 0x20, 'Q', rng.getrandbits(64) | (1 << 32 if rng.random() < 0.5 else 0))
    for o in (0x28, 0x2c, 0x30, 0x34, 0x38, 0x4c):
        put(K + o, 'I', rng.getrandbits(32))
    for i in range(4):
        put(K + 0x3c + 4 * i, 'I', f32(rng))
        put(P + 0x550 + 4 * i, 'I', f32(rng))
        put(K + 0x78 + 4 * i, 'I', f32(rng))
    if rng.random() < 0.5:   # an ordered rectangle
        a, b = sorted(rng.uniform(-10, 2000) for _ in range(2))
        c, d = sorted(rng.uniform(-10, 2000) for _ in range(2))
        put(K + 0x78, 'ffff', a, c, b, d)
    put(K + 0xa4, 'II', f32(rng), f32(rng))
    w.append((P + 8, bytes([rng.getrandbits(8), rng.choice((0, 1, 2, 3, rng.getrandbits(8))), rng.getrandbits(8)])))
    put(P + 0xc, 'H', rng.getrandbits(16))
    put(P + 0x10, 'I', nview)
    put(P + 0x18, 'Q', D + VIEWS)
    put(P + 0x448, 'I', rng.randint(0, 4))
    put(P + 0x450, 'Q', D + TABLE)
    put(P + 0x4c0, 'H', rng.getrandbits(16))
    put(P + 0x5c8, 'Q', rng.getrandbits(64))
    for v in range(NVIEW):
        base = VIEWS + 0x480 * v
        put(base + 0x2d0, 'Q', rng.getrandbits(64))
        put(base + 0x2e8, 'I', rng.getrandbits(32))
        put(base + 0x468, 'H', rng.getrandbits(16))
        w.append((base + 0x46a, bytes([rng.getrandbits(8)])))
    for e in range(4):
        put(TABLE + 0x18 * e, 'I', rng.randint(0, 9))
        put(TABLE + 0x18 * e + 8, 'Q', D + ITEMS + 0x80 * e)
        w.append((TABLE + 0x18 * e + 0x10, bytes([rng.randint(0, 9)])))
        w.append((ITEMS + 0x80 * e, rng.getrandbits(8 * 0x50).to_bytes(0x50, 'little')))
    w.append((SLOTS, rng.getrandbits(8 * 0x78).to_bytes(0x78, 'little')))
    mem = bytearray(REGION)
    for o, b in w:
        mem[o:o + len(b)] = b
    ret = []
    for _ in range(2):
        t = rng.choice((0, 1, 2, 3, 4))
        ret.append(t)
        if t == 0: ret.append(rng.randint(0, 3))
    tls_slot = rng.getrandbits(32)
    ctx = rng.getrandbits(8 * 0x180).to_bytes(0x180, 'little')
    rx, ry, rw, rh = (rng.getrandbits(32) for _ in range(4))
    cmd, holder, unk_c0 = (rng.getrandbits(64) for _ in range(3))
    stack = bytearray(rng.getrandbits(8 * 0x8000).to_bytes(0x8000, 'little'))
    struct.pack_into('<Q', stack, SP - STK + 0x88, holder)
    struct.pack_into('<Q', stack, SP - STK + 0x98, D + P)
    struct.pack_into('<Q', stack, SP - STK + 0xc0, unk_c0)
    struct.pack_into('<Q', stack, SP - STK + 0xc8, D + K)
    stack[SP - STK + 0x108:SP - STK + 0x288] = ctx
    uc.mem_write(D, bytes(mem))
    uc.mem_write(STK, bytes(stack))
    uc.mem_write(TLS_SLOT_WORD, struct.pack('<I', tls_slot))
    uc.mem_write(SLOTS_WORD, struct.pack('<Q', D + SLOTS))
    regs = {UC_ARM64_REG_X8: STUB + 0x10 * P_SCISSOR, UC_ARM64_REG_X19: rx, UC_ARM64_REG_X24: ry,
            UC_ARM64_REG_X28: rw, UC_ARM64_REG_X23: rh, UC_ARM64_REG_X27: cmd, UC_ARM64_REG_X25: D + K,
            UC_ARM64_REG_SP: SP, UC_ARM64_REG_X29: SP + 0x300,
            UC_ARM64_REG_X0: cmd, UC_ARM64_REG_X1: rx, UC_ARM64_REG_X2: ry}   # set at 0x80085510..0x80085544
    for r, v in regs.items():
        uc.reg_write(r, v)
    state['ret'] = list(ret)
    state['log'] = []
    uc.emu_start(LO, HI, count=20000)
    assert uc.reg_read(UC_ARM64_REG_PC) == HI
    assert not state['ret'], 'returns left'
    after = bytes(uc.mem_read(D, REGION))
    changed = [i for i in range(REGION) if after[i] != mem[i]]
    assert all(VIEWS <= i < VIEWS + 0x480 * NVIEW and (i - VIEWS) % 0x480 == 0x46a for i in changed), hex(changed[0])
    st = bytes(uc.mem_read(STK, 0x8000))
    sch = [i for i in range(0x8000) if st[i] != stack[i]]
    assert all(SP - STK + 0x108 <= i < SP - STK + 0x288 for i in sch), hex(sch[0])
    out = struct.pack('<Q', uc.reg_read(UC_ARM64_REG_X20)) + st[SP - STK + 0x108:SP - STK + 0x288]
    out += bytes(after[VIEWS + 0x480 * v + 0x46a] for v in range(NVIEW))
    out += struct.pack('<I', len(state['log'])) + b''.join(struct.pack('<IQQQQQ', *e) for e in state['log'])
    inp = struct.pack('<I', len(w)) + b''.join(struct.pack('<II', o, len(b)) + b for o, b in w)
    inp += ctx + struct.pack('<IIIIQQQII', rx, ry, rw, rh, cmd, holder, unk_c0, tls_slot, len(ret))
    inp += b''.join(struct.pack('<Q', r) for r in ret)
    return inp + out

def main():
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 2000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    with open(sys.argv[1], 'wb') as out:
        out.write(struct.pack('<I', n))
        for _ in range(n):
            out.write(case(rng))
    want = set(range(LO, HI, 4))
    for a, b in OOL:
        want |= set(range(a, b, 4))
    miss = sorted(want - seen)
    print('not reached: %d %s' % (len(miss), ' '.join('%x' % a for a in miss[:30])), file=sys.stderr)

main()
