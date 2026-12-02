# Runs the sun shadow pass and the view pass call under unicorn and writes the cases for host_libs.cpp:
#   kind 0: pass_job_caller 0x806688c0 (V, holder, i), whole, i in 0..0x22;
#   kind 1: pass_sun_shadow 0x80668fc0 (A, holder, V), whole;
#   kind 2: sun_shadow_cascade_job_call 0x80668820 (A, arg), whole, with the pass_job_caller it tail-calls.
# Stubs (patched to ret, hooked): libc_memcpy / libc_memcmp (done here), os_get_tls_value (asserts the slot w[0x84e9f7ac];
# returns OUT+0x18), nn::os::GetCurrentCoreNumber (OUT+0x20), pass_draw_inline 0x80681320, system_texture_table_write
# 0x80667d20, pass_sun_shadow_alloc 0x80669460, pass_sun_shadow_cascade_caller 0x8028f770; stub code for the observer's
# slots ([V+0x568] +0x00 notify, +0x10 enabled: returns OUT+8), the entry object's vfunc +0xd8 (returns O+0x1a0) and
# the NVN CallCommands proc ([g_84ca2dd8]'s word 0: through the proc). The bound kind is the halfword at OUT+0x10
# ([g_84ea2678] points there). Every stub logs into the arena: OUT+0 the count, entries at OUT+0x40 + 0x120 i (u32 id,
# u32 0, 6 x u64 args, 0xe0 bytes: the inline draw's key (its bytes +0xac..+0xaf and +0xdc..+0xdf zeroed: the
# viewport's padding and the call key's last word, stack residue in the engine, set apart), the call's handles, the event). OUT+0x28: the return
# value of kind 0.
# Memory: one arena at A0 (regions below) filled per case from splitmix64 (seed), then patched; the stack is the
# arena's last region and is not compared.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/sun_shadow_pass/emu.py <cases.bin> [n] [seed]
# File: u32 n, u32 regions, per region u64 base, u32 size; u64 no_observer, u64 tls_slot; per case: u32 kind, u32 index,
# u64 seed; u32 n patches (u32 offset, u32 length, bytes); u32 n changes (u32 offset, u8 value).
import random, struct, sys, zlib
import numpy as np
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
CALLER, CALLER_END = 0x806688c0, 0x80668fb8
PASS, PASS_END = 0x80668fc0, 0x80669454
JOBCALL, JOBCALL_END = 0x80668820, 0x806688a0
MEMCPY, MEMCMP, TLS, CORE = 0x83c62370, 0x83c61f00, 0x83c61cf0, 0x83c61f60
INLINE, TABLE, ALLOC, CASCADES = 0x80681320, 0x80667d20, 0x80669460, 0x8028f770
A0 = 0x10000000
END = 0x30000000
S_NOTIFY, S_ENABLED, S_KIND, S_CALL = END + 0x100, END + 0x104, END + 0x108, END + 0x10c
CMD = END + 0x800

REG = {}
_top = [0]
def region(name, size):
    REG[name] = (A0 + _top[0], size)
    _top[0] = (_top[0] + size + 0xff) & ~0xff
region('A', 0xf08)
region('P', 0x1e80)
region('F', 3 * 0x15d0)
region('EF', 4 * 0x15d0)
region('ENT', 3 * 0x68)
region('OBJ', 2 * 0x200)
region('OBJVT', 0x100)
region('SLOT', 3 * 0x28)
region('V', 0x5548)
region('VP', 0x20)
region('Q', 8 * 0x100)
region('KR', 4 * 0xe0)
region('JOBS', 12 * 0x70)
region('JP', 4 * 16 * 8)
region('H', 0x200)
region('SAMP', 3 * 0x50)
region('OBS', 0x20)
region('ARG', 0x18)
region('OUT', 0x40 + 0x120 * 24)
STACK_SIZE = 0x2000
region('stack', STACK_SIZE)
SIZE = _top[0]
STACK = REG['stack'][0]
SP0 = STACK + STACK_SIZE - 0x100
OUT = REG['OUT'][0]

img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
def q(a): return struct.unpack_from('<Q', img, a - B)[0]
for a in (MEMCPY, MEMCMP, TLS, CORE, INLINE, TABLE, ALLOC, CASCADES):
    struct.pack_into('<I', img, a - B, 0xd65f03c0)
_w = np.frombuffer(bytes(img[:len(img) & ~3]), '<u4').copy()
_w[(_w == 0xd503237f) | (_w == 0xd50323ff)] = 0xd503201f
_w[_w == 0xd65f0fff] = 0xd65f03c0
img[:len(img) & ~3] = _w.tobytes()
NO_OBSERVER = q(0x84cb5d98)
VIEWPORT_VT = q(0x84ca9cf0) + 0x10
TLS_SLOT_AT = 0x84e9f7ac
TLS_SLOT = 0x2a
struct.pack_into('<I', img, TLS_SLOT_AT - B, TLS_SLOT)
assert q(0x84ca78d0) == TLS_SLOT_AT
struct.pack_into('<Q', img, 0x84ea2678 - B, OUT + 0x10)
DIRTY_WORD = q(0x84ca2dd8)
struct.pack_into('<I', img, DIRTY_WORD - B, 0)
PFN_CALL = q(0x84cadab0)
struct.pack_into('<Q', img, PFN_CALL - B, S_CALL)

uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
uc.mem_map(A0, (SIZE + 0xfff) & ~0xfff)
uc.mem_map(END, 0x1000)
for s in (S_NOTIFY, S_ENABLED, S_KIND, S_CALL): uc.mem_write(s, struct.pack('<I', 0xd65f03c0))
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)

def rd(fmt, a): return struct.unpack('<' + fmt, bytes(uc.mem_read(a, struct.calcsize('<' + fmt))))
def wr(fmt, a, *v): uc.mem_write(a, struct.pack('<' + fmt, *v))
def reg(r): return uc.reg_read(r)
X = [UC_ARM64_REG_X0 + i for i in range(8)]

def log(ident, args, extra=b''):
    (n,) = rd('I', OUT)
    assert n < 24
    e = OUT + 0x40 + 0x120 * n
    wr('II6Q', e, ident, 0, *([a & 0xffffffffffffffff for a in args] + [0] * (6 - len(args))))
    if extra: uc.mem_write(e + 0x38, bytes(extra))
    wr('I', OUT, n + 1)

def hook(uc_, addr, size, ud):
    if addr == MEMCPY:
        uc.mem_write(reg(X[0]), bytes(uc.mem_read(reg(X[1]), reg(X[2]))))
    elif addr == MEMCMP:
        a, b = bytes(uc.mem_read(reg(X[0]), reg(X[2]))), bytes(uc.mem_read(reg(X[1]), reg(X[2])))
        uc.reg_write(X[0], 0 if a == b else (1 if a > b else 0xffffffff))
    elif addr == TLS:
        assert reg(X[0]) & 0xffffffff == TLS_SLOT
        uc.reg_write(X[0], rd('Q', OUT + 0x18)[0])
    elif addr == CORE:
        uc.reg_write(X[0], rd('I', OUT + 0x20)[0])
    elif addr == S_CALL:
        n = reg(X[1]) & 0xffffffff
        log(1, [reg(X[0]), n], uc.mem_read(reg(X[2]), 8 * n))
    elif addr == S_ENABLED:
        log(2, [reg(X[0])])
        uc.reg_write(X[0], rd('Q', OUT + 8)[0])
    elif addr == S_NOTIFY:
        log(3, [reg(X[0])], uc.mem_read(reg(X[1]), 0x30))
    elif addr == INLINE:
        key = bytearray(uc.mem_read(reg(X[2]), 0xe0))
        key[0xac:0xb0] = b'\0' * 4
        key[0xdc:0xe0] = b'\0' * 4
        log(4, [reg(X[0]), reg(X[1]), reg(X[3]), rd('Q', reg(X[4]))[0], reg(X[5]) & 0xffffffff, reg(X[6])], bytes(key))
        wr('Q', OUT + 0x40 + 0x120 * (rd('I', OUT)[0] - 1) + 0x118, reg(X[7]))
    elif addr == TABLE:
        log(5, [reg(X[0]), reg(X[1]) & 0xffffffff])
    elif addr == ALLOC:
        log(6, [reg(X[0]), reg(X[1]), reg(X[2]) & 0xffffffff, reg(X[3]) & 0xffffffff])
    elif addr == CASCADES:
        log(7, [reg(X[0]), reg(X[1])])
    elif addr == S_KIND:
        o = reg(X[0])
        log(8, [o])
        uc.reg_write(X[0], rd('I', o + 0x1a0)[0])
for a in (MEMCPY, MEMCMP, TLS, CORE, S_CALL, S_ENABLED, S_NOTIFY, INLINE, TABLE, ALLOC, CASCADES, S_KIND):
    uc.hook_add(UC_HOOK_CODE, hook, begin=a, end=a)

RANGES = [(CALLER, CALLER_END), (PASS, PASS_END), (JOBCALL, JOBCALL_END)]
RANGE = set()
for lo, hi in RANGES: RANGE.update(range(lo, hi, 4))
# not counted: the alignment nops 0x80668a58, 0x80668a5c and the CallCommands proc's inline copy 0x80668dec..0x80668f70
# (taken when w[[g_84ca2dd8]] != 0; the word is 0 here: the proc)
RANGE -= {0x80668a58, 0x80668a5c, 0x80668f6c, 0x80668f70} | set(range(0x80668dec, 0x80668f64, 4))
hits = set()
def block(uc_, addr, size, ud):
    for a in range(addr, addr + size, 4):
        if a in RANGE: hits.add(a)
for lo, hi in RANGES: uc.hook_add(UC_HOOK_BLOCK, block, begin=lo, end=hi - 1)

def fill(seed):
    with np.errstate(over='ignore'):
        n = (SIZE + 7) // 8
        z = np.uint64(seed) + (np.arange(1, n + 1, dtype=np.uint64) * np.uint64(0x9e3779b97f4a7c15))
        z = (z ^ (z >> np.uint64(30))) * np.uint64(0xbf58476d1ce4e5b9)
        z = (z ^ (z >> np.uint64(27))) * np.uint64(0x94d049bb133111eb)
        z = z ^ (z >> np.uint64(31))
    return bytearray(z.astype('<u8').tobytes()[:SIZE])

def fbits(x): return struct.unpack('<I', struct.pack('<f', x))[0]
def fval(rng, lo, hi):
    if rng.random() < 0.1:
        return rng.choice([0, 0x80000000, 0x7f800000, 0xff800000, 0x7fc00000, 0xffc00000, rng.getrandbits(32)])
    return fbits(rng.uniform(lo, hi))

def case(rng, kind, mem, index):
    P = []
    def put(name, off, data):
        o = REG[name][0] - A0 + off
        P.append((o, bytes(data)))
        mem[o:o + len(data)] = data
    def u8(n, o, v): put(n, o, [v & 0xff])
    def u16(n, o, v): put(n, o, struct.pack('<H', v & 0xffff))
    def u32(n, o, v): put(n, o, struct.pack('<I', v & 0xffffffff))
    def u64(n, o, v): put(n, o, struct.pack('<Q', v & 0xffffffffffffffff))
    def ptr(n, o, to, off=0): u64(n, o, REG[to][0] + off)
    def bit(p=0.5): return 1 if rng.random() < p else 0
    # the out words
    u32('OUT', 0, 0)
    u64('OUT', 8, rng.choice([0, 1, 2, 3, rng.getrandbits(32)]))
    u16('OUT', 0x10, rng.choice([0, 1, 5, -1, rng.getrandbits(16)]))
    u64('OUT', 0x18, rng.choice([0, 0, 1, 2, 3, 4, rng.getrandbits(32)]))
    u32('OUT', 0x20, rng.choice([0, 1, 2, 3, 7]))
    u32('OUT', 0x28, 0)
    # the view
    u8('V', 8, rng.choice([0, 1, 2, 3, rng.getrandbits(8)]))
    u8('V', 0xa, rng.choice([0, 0, 2, rng.getrandbits(8)]))
    u16('V', 0xc, rng.choice([0, 0, 0, 1, rng.getrandbits(16)]))
    ptr('V', 0x520, 'VP')
    for k in range(4): u32('VP', 0x10 + 4 * k, fval(rng, -100, 3000))
    ptr('V', 0x568, 'OBS')
    u64('OBS', 0, S_NOTIFY)
    u64('OBS', 0x10, rng.choice([NO_OBSERVER, S_ENABLED]))
    ptr('V', 0x600, 'Q')
    u16('V', 0x54dc, rng.getrandbits(16))
    keys = []
    for i in range(0x23):
        e = 0x3828 + 0xd0 * i
        u8('V', e, rng.choice([0, 1, 1, 1, rng.getrandbits(8)]))
        u32('V', e + 8, rng.choice([0xffffffff, 1, 2, 0x10, rng.getrandbits(32)]))
        u64('V', e + 8 + 0x88, VIEWPORT_VT)
        keys.append(e + 8)
    # the queues and their key records
    for qi in range(8):
        b = 0x100 * qi
        u32('Q', b + 0x14, rng.choice([0, 0xffffffff, rng.getrandbits(32)]))
        u32('Q', b + 0x2c, rng.choice([-1, 0, 1, 5, 5]))
        u32('Q', b + 0x30, rng.choice([0, 1, 4, 4]))
        ptr('Q', b + 0x38, 'KR')
        u32('Q', b + 0x40, rng.choice([0, 1, 2, 4, 4]))
    for r in range(4):
        b = 0xe0 * r
        if rng.random() < 0.7:
            src = REG['V'][0] - A0 + (keys[index] if index < 0x23 and rng.random() < 0.8 else rng.choice(keys))
            put('KR', b, mem[src:src + 0x70])
        crc = zlib.crc32(bytes(mem[REG['KR'][0] - A0 + b:REG['KR'][0] - A0 + b + 0x70]))
        u32('KR', b + 0xc0, crc if rng.random() < 0.8 else rng.getrandbits(32))
        u32('KR', b + 0xc8, rng.choice([-1, 0, 1, 2, 3, 7, 12]))
        ptr('KR', b + 0xd0, 'JP', 0x80 * r)
        for j in range(16): ptr('JP', 0x80 * r + 8 * j, 'JOBS', 0x70 * rng.randrange(12))
    for j in range(12):
        u8('JOBS', 0x70 * j + 0x58, rng.getrandbits(8))
        u32('JOBS', 0x70 * j + 0x68, rng.choice([0, 1, 2, 3, -1, rng.getrandbits(32)]))
    u64('H', 0xd8, CMD)
    # the module
    ptr('A', 8, 'P')
    u32('A', 0x278, rng.choice([0, 1, 2, 3, 3]))
    ptr('A', 0x280, 'F')
    u32('A', 0x360, rng.choice([0xffffffff, rng.getrandbits(32)]))
    u8('A', 0x368, rng.getrandbits(8))
    u8('A', 0x370, rng.getrandbits(8))
    u8('A', 0x371, rng.choice([-1, 0, 1, 2, 3, 5]))
    u8('A', 0x372, rng.choice([0, 1, 2, 3]))
    u32('A', 0x5f8, rng.choice([0, 1, 3]))
    ptr('A', 0x600, 'SLOT')
    u32('A', 0xee8, rng.choice([0, 1, 2, 3]))
    ptr('A', 0xef0, 'ENT')
    u8('P', 0x500, rng.choice([1, 1, 0, 2]))
    u8('P', 0xa40, rng.choice([1, 1, 1, 0]))
    u8('P', 0x4e0, rng.choice([1, 1, 1, 0]))
    u8('P', 0x19f8, rng.choice([0, 0, 0, 1, 2]))
    u32('P', 0x1a18, rng.choice([1600, 2048, 1, 0, -5, rng.getrandbits(32)]))
    u32('P', 0x1a38, rng.choice([900, 2048, 1, 0, -5, rng.getrandbits(32)]))
    def shadow(name, off):
        u32(name, off + 0x250, rng.choice([-1, 0, 1, 3, 4, 9]))
        u32(name, off + 0x388, rng.choice([0, 1, 4, 4]))
        ptr(name, off + 0x398 + 0x1d8, 'SAMP', 0x50 * rng.randrange(3))
        u64(name, off + 0x398 + 0x1e0, rng.choice([0, rng.getrandbits(64)]))
        u8(name, off + 0x398 + 0x150, rng.getrandbits(8))
        u8(name, off + 0x398 + 0x190, rng.choice([0, 1, 1, 3, rng.getrandbits(8)]))
    for i in range(3): shadow('F', 0x15d0 * i)
    for i in range(4): shadow('EF', 0x15d0 * i)
    for k in range(3): u16('SAMP', 0x50 * k + 0x4a, rng.choice([1, 4, rng.getrandbits(16)]))
    for j in range(3):
        b = 0x68 * j
        u32('ENT', b, rng.choice([0, 1, 2]))
        ptr('ENT', b + 8, 'EF', 2 * 0x15d0 * (j % 2))
        if rng.random() < 0.2: u64('ENT', b + 0x30, 0)
        else: ptr('ENT', b + 0x30, 'OBJ', 0x200 * (j % 2))
    for j in range(2):
        b = 0x200 * j
        ptr('OBJ', b, 'OBJVT')
        u16('OBJ', b + 0xf8, rng.choice([0, 3, 0xd, 0xe, rng.getrandbits(16)]))
        u32('OBJ', b + 0x190, rng.choice([0xffffffff, 1, 2, 0x80000000, rng.getrandbits(32)]))
        u32('OBJ', b + 0x198, rng.choice([512, 1024, 0, -3, rng.getrandbits(32)]))
        u32('OBJ', b + 0x19c, rng.choice([512, 1024, 0, -3, rng.getrandbits(32)]))
        u32('OBJ', b + 0x1a0, rng.choice([0, 1, 5, -1, rng.getrandbits(32)]))
    u64('OBJVT', 0xd8, S_KIND)
    # the pass slots (the views the cascade job calls take)
    for k in range(3):
        ptr('SLOT', 0x28 * k + 8, 'Q')
        ptr('SLOT', 0x28 * k + 0x18, 'V')
    # the cascade callback's argument
    if kind == 2: u32('ARG', 0, index - 1)
    ptr('ARG', 8, 'F')
    ptr('ARG', 0x10, 'H')
    return P

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 3000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<II', n, len(REG)))
    for name, (base, size) in REG.items():
        out.write(struct.pack('<QI', base, size))
    out.write(struct.pack('<QQ', NO_OBSERVER, TLS_SLOT))
    lo = STACK - A0
    for c in range(n):
        kind = c % 3
        seed = rng.getrandbits(64)
        # kind 2: the cascade k (pass 1 + k stays inside the view)
        index = rng.randrange(0x23) if kind == 0 else 1 + rng.choice([0, 1, 2, 3, 5, 7, 31, 32, 33]) if kind == 2 else 0
        mem = fill(seed)
        P = case(rng, kind, mem, index)
        uc.mem_write(A0, bytes(mem))
        for i in range(29): uc.reg_write(UC_ARM64_REG_X0 + i, 0)
        if kind == 0:
            regs, entry = (REG['V'][0], REG['H'][0], index), CALLER
        elif kind == 1:
            regs, entry = (REG['A'][0], REG['H'][0], REG['V'][0]), PASS
        else:
            regs, entry = (REG['A'][0], REG['ARG'][0]), JOBCALL
        for i, v in enumerate(regs): uc.reg_write(X[i], v)
        uc.reg_write(UC_ARM64_REG_SP, SP0)
        uc.reg_write(UC_ARM64_REG_X30, END)
        uc.ctl_flush_tb()
        try:
            uc.emu_start(entry, END, count=2000000)
        except UcError as err:
            raise SystemExit('case %d kind %d: %s at pc %#x lr %#x' % (c, kind, err, reg(UC_ARM64_REG_PC), reg(UC_ARM64_REG_X30)))
        assert reg(UC_ARM64_REG_PC) == END, hex(reg(UC_ARM64_REG_PC))
        if kind == 0: wr('I', OUT + 0x28, reg(X[0]) & 0xffffffff)
        after = np.frombuffer(bytes(uc.mem_read(A0, lo)), np.uint8)
        before = np.frombuffer(bytes(mem[:lo]), np.uint8)
        idx = np.nonzero(after != before)[0]
        out.write(struct.pack('<IIQ', kind, index, seed))
        out.write(struct.pack('<I', len(P)))
        for off, data in P:
            out.write(struct.pack('<II', off, len(data))); out.write(data)
        out.write(struct.pack('<I', len(idx)))
        for i in idx:
            out.write(struct.pack('<IB', int(i), int(after[i])))
    miss = sorted(RANGE - hits)
    print('coverage: %d / %d' % (len(RANGE & hits), len(RANGE)), file=sys.stderr)
    print('unreached: ' + (' '.join('%x' % a for a in miss) or 'none'), file=sys.stderr)

main()
