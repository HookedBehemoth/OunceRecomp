# Runs the engine's cull_grass_cut_dispatch 0x80582be0 (the unified draw list), cull_dispatch_lists 0x80583e70 (the
# impostor meshes), vegetation_draw_list_dispatch 0x82c222a0 and vegetation_grid_draw_list_dispatch 0x82c22820 (the draw
# lists per kind and per grid) under unicorn and writes the cases for host_libs.cpp (the libs variant only: hr/port/foliage's
# cull_dispatch.cpp has no port host). Their callees are stubs that log each call as one text line, as
# mesh_placement/emu.py's: shader_program_bind, cull_ubo_bind_named, cull_header_bind_named, cull_list_bind_named (for
# SsboGatherQuery, the stack list's words instead of its address), shader_program_texture_bind, ubo_env_block_write,
# cull_gather_queue_pop (logged; returns the case's query or null), cull_gather_done_push, the parameter objects'
# vfunc 0 cast (logged; answered from the case's table), the NVN pfns DispatchCompute / Barrier /
# DispatchComputeIndirect, and the blocks' vfuncs +0x10 / +0x58 / +0x28 (image defaults or stubs per slot; the +0x28
# stub returns a random word, logged). The cast type's static guard is set (initialized). Inputs: F+0x141 / F+0x2b0
# bits, the scene state, C+0x138 (the masks hit and missed), SPECIAL NaN or not, program table counts, option and
# variation counts, unit flags / counts / ring indexes and counts, grid loaded bytes and cell counts, the view's
# projection-shadow byte, the gather query, the stage parameters (no stage, no node, chains of parents with own bits,
# link generations, dead links, failed casts), the texture byte, the projection-shadow count, the Env word, the
# depth-shadow argument (0, 1, other words) and the grids argument.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/cull_dispatch/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u64 which (0 the unified draw list, 1 the impostor meshes, 2 the draw lists, 3 the grids'), C, cmd, pipe, F, Z0, X, FB, arg3,
# query; u32 region size, the region before (from D); u32 cast count, (u64 object, u64 result) each; u32 alignment
# count, the words; u32 log length, the log text (lines).
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *
import unicorn.arm64_const as A64

B = 0x80000000
D, RS = 0x10000000, 0x20000
STK, STUBS = 0x20000000, 0x30000000
FNS = {0: (0x80582be0, 0x80583168, 0x80583024), 1: (0x80583e70, 0x805848cc, 0x805846e8),
       2: (0x82c222a0, 0x82c22818, 0x82c227c0), 3: (0x82c22820, 0x82c22ae4, 0x82c228b0)}   # start, end, the retab
END = STUBS + 0xff0
NVNCMD = 0x7777000012340000
CALLEES = {0x802a1760: 'prog', 0x80583170: 'ubo', 0x805848d0: 'hdr', 0x80585c40: 'list', 0x808a3050: 'envw',
           0x802a67c0: 'tex', 0x80587b30: 'pop', 0x82c235c0: 'push'}
S_BAR, S_DISP, S_FLUSH, S_BAR58, S_ALIGN = STUBS + 0x100, STUBS + 0x200, STUBS + 0x300, STUBS + 0x400, STUBS + 0x500
S_DIRECT, S_CAST = STUBS + 0x600, STUBS + 0x700
img = open('work/re/oot/export/image.bin', 'rb').read()
def img64(a): return struct.unpack_from('<Q', img, a - B)[0]
DEF_FLUSH, DEF_BAR, DEF_ALIGN = img64(0x84cb4fa0), img64(0x84cb4f98), img64(0x84cb4fa8)
assert (DEF_FLUSH, DEF_BAR, DEF_ALIGN) == (0x834bc090, 0x834bc040, 0x80365940)
CAST_TYPE = img64(0x84ca3288)

uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, img)
uc.mem_map(D, RS)
uc.mem_map(STK, 0x10000)
uc.mem_map(STUBS, 0x1000)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
assert (img64(0x84cadaa8), img64(0x84cad928), img64(0x84cad910)) == (0x84d67fd8, 0x84d67e00, 0x84d67df8)
uc.mem_write(0x84d67fd8, struct.pack('<Q', S_BAR))
uc.mem_write(0x84d67e00, struct.pack('<Q', S_DISP))
uc.mem_write(0x84d67df8, struct.pack('<Q', S_DIRECT))
uc.mem_write(img64(0x84ca3290), b'\x01')   # (the cast type's static guard: initialized)

seen = set()
for lo, hi, _ in FNS.values():
    uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, u: seen.add(a), begin=lo, end=hi - 4)
log, aligns, rng = [], [], None
casts, query = {}, 0

def r(n): return uc.reg_read(getattr(A64, 'UC_ARM64_REG_X%d' % n))
def q(a): return struct.unpack('<Q', bytes(uc.mem_read(a, 8)))[0]
def w(a): return struct.unpack('<I', bytes(uc.mem_read(a, 4)))[0]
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
    elif k == 'list':
        name = cstr(r(2))
        if name == 'SsboGatherQuery':   # (the stack list: its words)
            l = r(3)
            log.append('list %x %x %s [%x %x %x %x] %x' % (r(0), r(1), name, q(l + 8), w(l + 0x10), w(l + 0x18), q(l + 0x20), r(4)))
        else:
            log.append('list %x %x %s %x %x' % (r(0), r(1), name, r(3), r(4)))
    elif k == 'envw': log.append('envw %x %d' % (r(0), r(1) & 0xffffffff))
    elif k == 'tex': log.append('tex %x %x %d %x' % (r(0), r(1), r(2) & 0xffffffff, r(3)))
    elif k == 'pop':
        log.append('pop %x' % r(0))
        uc.reg_write(UC_ARM64_REG_X0, query)
    elif k == 'push': log.append('push %x %x' % (r(0), r(1)))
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
    elif a == S_DIRECT:
        assert r(0) == NVNCMD
        log.append('dispatch %d %d %d' % (r(1) & 0xffffffff, r(2) & 0xffffffff, r(3) & 0xffffffff))
    elif a == S_FLUSH:
        log.append('flush %x %x %x' % (r(0), r(1), r(2) & 0xffffffff))
    elif a == S_BAR58:
        first, second = struct.unpack('<II', uc.mem_read(r(2), 8))
        log.append('bar58 %x %x %d %d' % (r(0), r(1), first, second))
    elif a == S_ALIGN:
        v = rng.choice((0x100, 0x40, 1, 0, rng.getrandbits(32)))
        aligns.append(v)
        log.append('align %x' % r(0))
        uc.reg_write(UC_ARM64_REG_X0, v)
    elif a == S_CAST:
        log.append('cast %x %x' % (r(0), r(1)))
        uc.reg_write(UC_ARM64_REG_X0, casts.get(r(0), 0) if r(1) == CAST_TYPE else 0)
    elif a == END:
        uc.emu_stop()
        return
    ret(uc)
uc.hook_add(UC_HOOK_CODE, stub, begin=STUBS, end=STUBS + 0xfff)

def case(which):
    global query
    mem = bytearray(rng.randbytes(RS))
    top = [0x40]
    def alloc(n):
        a = D + top[0]
        top[0] = (top[0] + n + 15) & ~15
        assert top[0] <= RS
        return a
    def put(a, fmt, *v): struct.pack_into('<' + fmt, mem, a - D, *v)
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
    def ring(at):   # a ring of 4 blocks at list + 0x10 / 0x18 / 0x20
        put(at + 0x10, 'I', rng.choice((0, 1, 2, 3, 5, rng.getrandbits(32))))
        put(at + 0x18, 'I', rng.choice((0, 1, 2, 3, 4)))
        base = alloc(4 * 0x90)
        put(at + 0x20, 'Q', base)
        for k in range(4): block(base + k * 0x90)
    # F and its program table
    F = alloc(0x2c0)
    uc.mem_write(img64(0x84c9f2c8), struct.pack('<Q', F))
    put(F + 0x141, 'B', rng.getrandbits(8) & ~1 | (rng.random() < 0.05))
    fl = rng.getrandbits(64) & ~0x3c
    for bit, pr in ((2, 0.05), (3, 0.4), (4, 0.25), (5, 0.25)):
        if rng.random() < pr: fl |= 1 << bit
    put(F + 0x2b0, 'Q', fl)
    T = alloc(0x20)
    put(F + 0xf8, 'Q', T)
    put(T + 0x10, 'I', rng.choice((0, 1, 2, 3, 4, 5, 6)))
    A = alloc(5 * 8)
    put(T + 0x18, 'Q', A)
    put(F + 0x30, 'B', rng.getrandbits(8) & ~1)
    if which >= 2 and rng.random() < 0.03: put(F + 0x30, 'B', 1), put(F + 0x141, 'B', 1)
    for i in range(5):
        P, S, O = alloc(0x10), alloc(0x38), alloc(6 * 0x28)
        put(A + 8 * i, 'Q', P)
        put(P + 8, 'Q', S)
        put(S + 0x10, 'Q', rng.getrandbits(64))
        put(S + 0x18, 'I', rng.choice((0, 1, 2, 5, 16, 40)))
        put(S + 0x20, 'Q', rng.getrandbits(64) & ~0xf)
        if which >= 2:   # (the next record's program is the variation's: its set the same)
            put(S + 0x10, 'Q', P)
            nv = rng.choice((0, 1, 2, 5, 16))
            VS = alloc(0x170 * max(1, nv))
            put(S + 0x18, 'I', nv)
            put(S + 0x20, 'Q', VS)
            for k in range(max(1, nv)): put(VS + 0x170 * k + 8, 'Q', S)
        put(S + 0x28, 'I', rng.choice((0, 1, 2, 3, 4, 5, 6)))
        put(S + 0x30, 'Q', O)
        for k in range(6):
            put(O + 0x28 * k + 0x20, 'H', rng.choice((0, 1, 2, 3, 4, 6, 8, 12, rng.getrandbits(16))))
    put(F + 0x120, 'Q', rng.getrandbits(48) << 4)
    # C, its view, the scene, the mesh objects
    C = alloc(0x2b20)
    put(C + 0x138, 'I', rng.choice((0x17c, 0x17c, 0x17c & ~0x8, 0x17c & ~0x20, 0x17c | 0x800, 0x17c | 0x1000, 0xc,
                                    0x24, rng.getrandbits(32))))
    put(C + 0x2aa0, 'I', rng.choice((0x7fc00000, 0x7fc00000, 0, rng.getrandbits(32))))
    V = alloc(0x498)
    put(C + 0x2a0, 'Q', V)
    put(V + 0x3e9, 'B', rng.choice((0, 0, 1, 2, rng.getrandbits(8))))
    scn = alloc(0xf98)
    put(C + 0x338, 'Q', scn)
    put(scn + 8, 'I', rng.getrandbits(32) | 2 if rng.random() < 0.95 else rng.getrandbits(32) & ~2)
    put(scn + 0x10, 'I', rng.choice((0, 0, 1, rng.getrandbits(32))))
    for g in range(6):
        gr = scn + 0x878 + g * 0x130
        put(gr + 8, 'B', rng.choice((1, 1, 1, 0, 2, 3, rng.getrandbits(8))))
        block(gr + 0x38)   # (a member of its own class: no overrides)
        put(gr + 0x38, 'Q', vts[0])
        put(gr + 0x14, 'I', rng.choice((0, 1, 31, 32, 33, 1000, rng.getrandbits(32))))
    for st in range(2):
        for kind in range(2):
            u = scn + 0x598 + st * 0x90 + kind * 0x48
            put(u + 8, 'B', rng.getrandbits(8))
            put(u + 0x20, 'I', rng.choice((0, 0, 1, 31, 32, 33, 5000, rng.getrandbits(32))))
            put(u + 0x1c, 'I', rng.choice((0, 1, 2, 7, rng.getrandbits(32))))
            put(u + 0x28, 'I', rng.choice((0, 1, 2, 3, rng.getrandbits(32))))
            put(u + 0x38, 'I', rng.choice((0, 1, 2, 3, rng.getrandbits(32))))
    for kind in range(2): ring(scn + 0x6d0 + kind * 0x40)
    a = alloc(0x640)
    put(C + 0x340, 'Q', a)
    # the stage parameters: [C+0x2a90] -> stage, [stage+0x150] -> node A; nodes with parents through links and casts
    casts.clear()
    put(C + 0x2a90, 'Q', 0)
    if rng.random() < 0.85:
        stage = alloc(0x158)
        put(C + 0x2a90, 'Q', stage)
        put(stage + 0x150, 'Q', 0)
        if rng.random() < 0.9:
            VTC = alloc(8)
            put(VTC, 'Q', S_CAST)
            nodes = [alloc(0xb0) for _ in range(rng.choice((1, 2, 3, 4)))]
            for i, nd in enumerate(nodes):
                put(nd + 0x87, 'B', rng.choice((0, 1, 1, rng.getrandbits(8))))
                put(nd + 0xaa, 'B', rng.getrandbits(8) & ~1 | (rng.random() < 0.35))
                put(nd + 0x10, 'Q', rng.choice((0, 1, 1, 1)))
                put(nd + 0x18, 'Q', 0)
                if i + 1 < len(nodes) and rng.random() < 0.9:
                    link, obj = alloc(0x10), alloc(0x10)
                    gen = rng.getrandbits(32)
                    put(nd + 0x18, 'Q', link)
                    put(nd + 0x20, 'I', gen)
                    put(link, 'Q', obj if rng.random() < 0.95 else 0)
                    put(link + 0xc, 'I', gen if rng.random() < 0.9 else gen ^ 1)
                    put(obj, 'Q', VTC)
                    casts[obj] = nodes[i + 1] if rng.random() < 0.9 else 0
            put(stage + 0x150, 'Q', nodes[0])
    # the gather query
    query = 0
    if which in (0, 2) and rng.random() < 0.5:
        query = alloc(0x40)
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
    put(X + 0x30, 'B', rng.choice((1, 1, 0, 3, 2, rng.getrandbits(8))))
    uc.mem_write(img64(0x84ca2d50), struct.pack('<Q', FB))
    # the pipeline, Env, the command holder
    pipe, env, cmd = alloc(0x5a0), alloc(0xc8), alloc(0xe0)
    put(pipe + 0x598, 'Q', env)
    put(env + 0xc0, 'I', rng.choice((0, 0, 1, rng.getrandbits(32))))
    put(cmd + 0xd8, 'Q', NVNCMD)
    arg3 = rng.choice((0, 1, 1, 2, 3, rng.getrandbits(32)))
    return mem, C, cmd, pipe, F, Z0, X, FB, arg3

def main():
    global rng
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 3000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out = open(sys.argv[1], 'wb')
    out.write(struct.pack('<I', n))
    for _ in range(n):
        which = rng.choice((0, 1, 2, 3))
        mem, C, cmd, pipe, F, Z0, X, FB, arg3 = case(which)
        log.clear(), aligns.clear()
        uc.mem_write(D, bytes(mem))
        uc.reg_write(UC_ARM64_REG_SP, STK + 0x8000)
        for i, v in enumerate((C, cmd, pipe, arg3)): uc.reg_write(getattr(A64, 'UC_ARM64_REG_X%d' % i), v)
        uc.reg_write(UC_ARM64_REG_X30, END)
        uc.ctl_flush_tb()
        start, _, stop = FNS[which]
        try:
            uc.emu_start(start, stop, count=50000)
        except UcError:
            print('pc %x lr %x x8 %x; last calls: %s' % (uc.reg_read(UC_ARM64_REG_PC), r(30), r(8), log[-3:]), file=sys.stderr)
            raise
        assert uc.reg_read(UC_ARM64_REG_PC) == stop, hex(uc.reg_read(UC_ARM64_REG_PC))
        env = struct.unpack_from('<Q', mem, pipe + 0x598 - D)[0]
        log.append('env %x' % w(env + 0xc0))
        text = ('\n'.join(log) + '\n').encode()
        out.write(struct.pack('<10QI', which, C, cmd, pipe, F, Z0, X, FB, arg3, query, RS) + bytes(mem))
        out.write(struct.pack('<I', len(casts)) + b''.join(struct.pack('<QQ', o, v) for o, v in casts.items()))
        out.write(struct.pack('<I', len(aligns)) + b''.join(struct.pack('<I', v) for v in aligns))
        out.write(struct.pack('<I', len(text)) + text)
    total = sum((hi - lo) // 4 for lo, hi, _ in FNS.values())
    miss = sorted(set(a for lo, hi, _ in FNS.values() for a in range(lo, hi, 4)) - seen)
    print('coverage: %d / %d' % (total - len(miss), total), file=sys.stderr)
    print('unreached: ' + (' '.join('%x' % a for a in miss) or 'none'), file=sys.stderr)

main()
