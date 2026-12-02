# Runs the engine's vegetation_mesh_placement 0x808833e0..0x80884a04 under unicorn and writes the cases for host_libs.cpp.
# Its callees are stubs that log each call as one text line: shader_program_bind 0x802a1760, cull_ubo_bind_named
# 0x80583170, cull_header_bind_named 0x805848d0, cull_list_bind_named 0x80585c40, ubo_env_block_write 0x808a3050,
# shader_program_texture_bind 0x802a67c0, the NVN pfns Barrier / DispatchComputeIndirect (their slots
# [0x84d67fd8] / [0x84d67e00] point at stubs) and the blocks' vfuncs +0x10 / +0x58 / +0x28 (a block's vtable holds
# the image defaults g_84cb4fa0 / g_84cb4f98 / g_84cb4fa8 or stubs, per slot; the +0x28 stub returns a random word,
# logged). The globals g_84c9f2c8 / g_84c9e880 / g_84c9e740 / g_84ca2d50 point (through their image slots) into the
# data region. Inputs: F+0x141 / F+0x2b0 bits, the scene state, C+0x138 (the VFOC masks hit and missed), SPECIAL NaN
# or not, program table counts 0..6, option counts 0..6, variation counts 0..40, grid loaded bytes, unit flags and
# counts, ring indexes / counts, the texture byte, the projection-shadow count, the Env word.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/mesh_placement/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u64 C, cmd, pipe, F, Z0, X, FB; u32 region size, the region before (from D);
# u32 alignment count, the words; u32 log length, the log text (lines).
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *
import unicorn.arm64_const as A64

B = 0x80000000
D, RS = 0x10000000, 0x20000
STK, STUBS = 0x20000000, 0x30000000
FN, FN_END = 0x808833e0, 0x80884a08
RET = 0x80883454   # the epilogue's retab: the run stops before it (pacibsp / retab are not emulated)
END = STUBS + 0xff0
NVNCMD = 0x7777000012340000
CALLEES = {0x802a1760: 'prog', 0x80583170: 'ubo', 0x805848d0: 'hdr', 0x80585c40: 'list', 0x808a3050: 'envw',
           0x802a67c0: 'tex'}
S_BAR, S_DISP, S_FLUSH, S_BAR58, S_ALIGN = STUBS + 0x100, STUBS + 0x200, STUBS + 0x300, STUBS + 0x400, STUBS + 0x500
img = open('work/re/oot/export/image.bin', 'rb').read()
def img64(a): return struct.unpack_from('<Q', img, a - B)[0]
DEF_FLUSH, DEF_BAR, DEF_ALIGN = img64(0x84cb4fa0), img64(0x84cb4f98), img64(0x84cb4fa8)
assert (DEF_FLUSH, DEF_BAR, DEF_ALIGN) == (0x834bc090, 0x834bc040, 0x80365940)

uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, img)
uc.mem_map(D, RS)
uc.mem_map(STK, 0x10000)
uc.mem_map(STUBS, 0x1000)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
assert (img64(0x84cadaa8), img64(0x84cad928)) == (0x84d67fd8, 0x84d67e00)
uc.mem_write(0x84d67fd8, struct.pack('<Q', S_BAR))
uc.mem_write(0x84d67e00, struct.pack('<Q', S_DISP))

seen = set()
uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, u: seen.add(a), begin=FN, end=FN_END - 4)
log, aligns, rng, CMD = [], [], None, 0

def r(n): return uc.reg_read(getattr(A64, 'UC_ARM64_REG_X%d' % n))
def cstr(a):
    if a == 0: return '-'
    b = bytes(uc.mem_read(a, 64))
    return b[:b.index(0)].decode()
def ret(uc): uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))

def callee(uc, a, s, u):
    k = CALLEES[a]
    if k == 'prog': log.append('prog %x %x' % (r(0), r(1)))
    elif k == 'ubo': log.append('ubo %x %x %s %d %x %x' % (r(0), r(1), cstr(r(2)), r(3) & 0xffffffff, r(4), r(5)))
    elif k == 'hdr': log.append('hdr %x %x %s %x %s' % (r(0), r(1), cstr(r(2)), r(3), cstr(r(4))))
    elif k == 'list': log.append('list %x %x %s %x %x' % (r(0), r(1), cstr(r(2)), r(3), r(4)))
    elif k == 'envw': log.append('envw %x %d' % (r(0), r(1) & 0xffffffff))
    elif k == 'tex': log.append('tex %x %x %d %x' % (r(0), r(1), r(2) & 0xffffffff, r(3)))
    ret(uc)
for a in CALLEES:
    uc.hook_add(UC_HOOK_CODE, callee, begin=a, end=a)

def stub(uc, a, s, u):
    if a == S_BAR:
        assert r(0) == NVNCMD
        log.append('bar %x' % (r(1) & 0xffffffff))
    elif a == S_DISP:
        assert r(0) == NVNCMD
        log.append('disp %x' % r(1))
    elif a == S_FLUSH:
        log.append('flush %x %x %x' % (r(0), r(1), r(2)))
    elif a == S_BAR58:
        first, second = struct.unpack('<II', uc.mem_read(r(2), 8))
        log.append('bar58 %x %x %d %d' % (r(0), r(1), first, second))
    elif a == S_ALIGN:
        v = rng.choice((0x100, 0x40, 1, 0, rng.getrandbits(32)))
        aligns.append(v)
        log.append('align %x' % r(0))
        uc.reg_write(UC_ARM64_REG_X0, v)
    elif a == END:
        uc.emu_stop()
        return
    ret(uc)
uc.hook_add(UC_HOOK_CODE, stub, begin=STUBS, end=STUBS + 0xfff)

def case():
    mem = bytearray(rng.randbytes(RS))
    top = [0x40]
    def alloc(n):
        a = D + top[0]
        top[0] = (top[0] + n + 15) & ~15
        return a
    def put(a, fmt, *v): struct.pack_into('<' + fmt, mem, a - D, *v)
    def ring(at):   # a ring of 4 blocks at list + 0x10 / 0x18 / 0x20
        put(at + 0x10, 'I', rng.choice((0, 1, 2, 3, 5, rng.getrandbits(32))))
        put(at + 0x18, 'I', rng.choice((0, 1, 2, 3, 4)))
        base = alloc(4 * 0x90)
        put(at + 0x20, 'Q', base)
        for k in range(4): block(base + k * 0x90)
    vts = []
    for m in range(8):
        vt = alloc(0x60)
        put(vt + 0x10, 'Q', S_FLUSH if m & 1 else DEF_FLUSH)
        put(vt + 0x28, 'Q', S_ALIGN if m & 2 else DEF_ALIGN)
        put(vt + 0x58, 'Q', S_BAR58 if m & 4 else DEF_BAR)
        vts.append(vt)
    def block(b):
        put(b, 'Q', vts[0] if rng.random() < 0.6 else rng.choice(vts))
        put(b + 0x30, 'Q', rng.choice((0, rng.getrandbits(64))))
        put(b + 0x40, 'I', rng.choice((0, 0x20, 0x100, 0x1234, rng.getrandbits(32))))
        put(b + 0x48, 'H', rng.choice((0, 1, 4, rng.getrandbits(16))))
        put(b + 0x4a, 'B', rng.getrandbits(8))
        put(b + 0x88, 'I', rng.choice((0x100, 0x40, 1, 0, rng.getrandbits(32))))
    # F
    F = alloc(0x2c0)
    uc.mem_write(img64(0x84c9f2c8), struct.pack('<Q', F))
    put(F + 0x141, 'B', rng.getrandbits(8) & ~1 | (rng.random() < 0.05))
    fl = rng.getrandbits(64) & ~0x33f4
    for bit, pr in ((2, 0.05), (4, 0.3), (5, 0.25), (6, 0.25), (7, 0.25), (8, 0.2), (12, 0.2), (13, 0.2)):
        if rng.random() < pr: fl |= 1 << bit
    put(F + 0x2b0, 'Q', fl)
    T = alloc(0x20)
    put(F + 0xf8, 'Q', T)
    put(T + 0x10, 'I', rng.choice((0, 1, 2, 3, 4, 5, 6)))
    A = alloc(5 * 8)
    put(T + 0x18, 'Q', A)
    for i in range(5):
        P, S, O = alloc(0x10), alloc(0x38), alloc(6 * 0x28)
        put(A + 8 * i, 'Q', P)
        put(P + 8, 'Q', S)
        put(S + 0x10, 'Q', rng.getrandbits(64))
        put(S + 0x18, 'I', rng.choice((0, 1, 2, 5, 16, 40)))
        put(S + 0x20, 'Q', rng.getrandbits(64) & ~0xf)
        put(S + 0x28, 'I', rng.choice((0, 1, 2, 3, 4, 5, 6)))
        put(S + 0x30, 'Q', O)
        for k in range(6):
            put(O + 0x28 * k + 0x20, 'H', rng.choice((0, 1, 2, 3, 4, 6, 8, 12, rng.getrandbits(16))))
    mgr = rng.getrandbits(48) << 4
    put(F + 0x120, 'Q', mgr)
    # C, its view, the scene, object a
    C = alloc(0x2b00)
    put(C + 0x138, 'I', rng.choice((0x17c, 0x17c, 0x17c & ~0x10, 0x17c & ~0x40, 0x17c | 0x800, 0x14, 0x44,
                                    rng.getrandbits(32))))
    put(C + 0x2aa0, 'I', rng.choice((0x7fc00000, 0x7fc00000, 0, rng.getrandbits(32))))
    V = alloc(0x490)
    put(C + 0x2a0, 'Q', V)
    scn = alloc(0xf08)   # the grid records end at +0x878 + 6 * 0x130
    put(C + 0x338, 'Q', scn)
    put(scn + 8, 'I', rng.getrandbits(32) | 2 if rng.random() < 0.95 else rng.getrandbits(32) & ~2)
    for g in range(6):
        gr = scn + 0x878 + g * 0x130
        put(gr + 8, 'B', rng.choice((1, 1, 1, 0, 2, rng.getrandbits(8))))
        if g in (0, 1, 3): ring(gr + 0x108)
    for st in range(2):
        for kind in range(2):
            u = scn + 0x598 + st * 0x90 + kind * 0x48
            put(u + 8, 'B', rng.getrandbits(8))
            put(u + 0x20, 'I', rng.choice((0, 0, 1, rng.getrandbits(32))))
            put(u + 0x1c, 'I', rng.choice((0, 1, 2, 7, rng.getrandbits(32))))
            put(u + 0x28, 'I', rng.choice((0, 1, 2, 3, rng.getrandbits(32))))
    for kind in range(2): ring(scn + 0x6d0 + kind * 0x40)
    a = alloc(0x640)
    put(C + 0x340, 'Q', a)
    for g in (0, 1, 3): ring(a + 0x70 + g * 0x28)
    ring(a + 0x610)
    # Z0, DBX, the textures
    Q1, Q2, Z0, X1, DBX = alloc(0x60), alloc(8), alloc(0x1b78), alloc(0x20), alloc(0x1d8)
    uc.mem_write(img64(0x84c9e880), struct.pack('<Q', Q1))
    put(Q1 + 0x58, 'Q', Q2)
    put(Q2, 'Q', Z0)
    put(Z0 + 0x1b70, 'Q', X1)
    put(X1 + 0x10, 'Q', DBX)
    put(Z0 + 0x19b8, 'I', rng.choice((0, 1, 2, 3, rng.getrandbits(32))))
    R1, R2, X, FB = alloc(0x1f0), alloc(0xb70), alloc(0x88), alloc(0x20)
    uc.mem_write(img64(0x84c9e740), struct.pack('<Q', R1))
    put(R1 + 0x1e8, 'Q', R2)
    put(R2 + 0xb68, 'Q', X)
    put(X + 0x30, 'B', rng.choice((1, 1, 0, 3, rng.getrandbits(8))))
    uc.mem_write(img64(0x84ca2d50), struct.pack('<Q', FB))
    # the pipeline, Env, the command holder
    pipe, env, cmd = alloc(0x5a0), alloc(0xc8), alloc(0xe0)
    put(pipe + 0x598, 'Q', env)
    put(env + 0xc0, 'I', rng.choice((0, 0, 1, rng.getrandbits(32))))
    put(cmd + 0xd8, 'Q', NVNCMD)
    assert top[0] <= RS
    return mem, C, cmd, pipe, F, Z0, X, FB

def main():
    global rng
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 3000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out = open(sys.argv[1], 'wb')
    out.write(struct.pack('<I', n))
    for _ in range(n):
        mem, C, cmd, pipe, F, Z0, X, FB = case()
        log.clear(), aligns.clear()
        uc.mem_write(D, bytes(mem))
        uc.reg_write(UC_ARM64_REG_SP, STK + 0x8000)
        for i, v in enumerate((C, cmd, pipe)): uc.reg_write(getattr(A64, 'UC_ARM64_REG_X%d' % i), v)
        uc.reg_write(UC_ARM64_REG_X30, END)
        uc.ctl_flush_tb()
        try:
            uc.emu_start(FN, RET, count=50000)
        except UcError:
            print('pc %x lr %x x8 %x; last calls: %s' % (uc.reg_read(UC_ARM64_REG_PC), r(30), r(8), log[-3:]), file=sys.stderr)
            print('x0 %x x9 %x x19 %x x24 %x x25 %x [x0] %s' % (r(0), r(9), r(19), r(24), r(25), bytes(uc.mem_read(r(0), 16)).hex()), file=sys.stderr)
            raise
        assert uc.reg_read(UC_ARM64_REG_PC) == RET, hex(uc.reg_read(UC_ARM64_REG_PC))
        after = bytes(uc.mem_read(D, RS))
        env = struct.unpack_from('<Q', mem, pipe + 0x598 - D)[0]
        exp = bytearray(mem)
        exp[env + 0xc0 - D:env + 0xc4 - D] = after[env + 0xc0 - D:env + 0xc4 - D]
        assert after == bytes(exp)   # only the Env word changes
        log.append('env %x' % struct.unpack_from('<I', after, env + 0xc0 - D)[0])
        text = ('\n'.join(log) + '\n').encode()
        out.write(struct.pack('<7QI', C, cmd, pipe, F, Z0, X, FB, RS) + bytes(mem))
        out.write(struct.pack('<I', len(aligns)) + b''.join(struct.pack('<I', v) for v in aligns))
        out.write(struct.pack('<I', len(text)) + text)
    miss = sorted(set(range(FN, FN_END, 4)) - seen)
    print('coverage: %d / %d' % ((FN_END - FN) // 4 - len(miss), (FN_END - FN) // 4), file=sys.stderr)
    print('unreached: ' + (' '.join('%x' % a for a in miss) or 'none'), file=sys.stderr)

main()
