# Runs render_job_record's clone for job mask 0, the plain record loop (0x800865a8, with its state group and class
# binds), under unicorn and writes the cases with the engine's results for host_libs.cpp. Logging stubs: a non-default
# drawer (blr), draw_material_bind 0x8008fc00 (answer 0: the draw after it is the inline clone's, tested by job_record),
# a model's own block count vfunc, the observer's enabled / notify slots and its member function, every NVN proc.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/record_loop_plain/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: the context 0x180 bytes before, u32 x 4 (count, item mask, draw flags, observer kinds),
# 3 items (u32 own drawer, own block count, lod bits, geometry), 8 records (u32 mask, state, item), 16 polygon offsets
# (2 x u32), u32 log length, log (u32 id, 4 x u64), the context 0x180 bytes after.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
def q(a): return struct.unpack_from('<Q', img, a - B)[0]
struct.pack_into('<I', img, 0x8008fc00 - B, 0xd65f03c0)
DATA, STK, STUB, END = 0x10000000, 0x20000000, 0x30000000, 0x80086694
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff); uc.mem_write(B, bytes(img))
uc.mem_map(DATA, 0x10000); uc.mem_map(STK, 0x100000); uc.mem_map(STUB, 0x1000)
def wr(a, v, n): uc.mem_write(a, (v & ((1 << 8 * n) - 1)).to_bytes(n, 'little'))
def rd(a, n): return int.from_bytes(uc.mem_read(a, n), 'little')
X = [getattr(sys.modules['unicorn.arm64_const'], 'UC_ARM64_REG_X%d' % i) for i in range(31)]
def w(i): return uc.reg_read(X[i]) & 0xffffffff
SP = STK + 0x8000
CTX, FP = SP + 0x108, SP + 0x600
REC, ITEM, IVT, MOD, MVT, SHP, JOB, CMD, PASS, OBSVT, TGT = (DATA + o for o in (0, 0x400, 0x800, 0x2000, 0x2800, 0x4000, 0x7000, 0x7100, 0x8000, 0x9000, 0x9100))
log, rng = [], None
def L(i, *v): log.append((i, (list(v) + [0] * 4)[:4]))
hooks, count = {}, [0]
def stub(h):
    a = STUB + 4 * count[0]; count[0] += 1
    hooks[a] = h; wr(a, 0xd65f03c0, 4); return a
def s32(i): v = w(i); return v
OBJ = {}
def state(i, n, off):
    """an NVN state object's setter: the object is at x29 - off"""
    def h():
        assert uc.reg_read(X[0]) == FP - off, hex(FP - uc.reg_read(X[0]))
        L(i, *[w(k) for k in range(1, n + 1)])
    return h
def bind(i, off):
    def h():
        assert uc.reg_read(X[0]) == CMD and uc.reg_read(X[1]) == FP - off; L(i)
    return h
def cmd(i, n):
    def h():
        assert uc.reg_read(X[0]) == CMD; L(i, *[w(k) for k in range(1, n + 1)])
    return h
def h_color():
    assert uc.reg_read(X[0]) == CMD; L(15, *struct.unpack('<4I', uc.mem_read(uc.reg_read(X[1]), 16)))
def h_offset():
    assert uc.reg_read(X[0]) == CMD
    L(24, *[uc.reg_read(r) for r in (UC_ARM64_REG_S0, UC_ARM64_REG_S1, UC_ARM64_REG_S2)])
BS, CS, CM, DS, PS = 0xa8, 0xc0, 0xbc, 0xb8, 0xc4
for slot, h in ((0x84cae440, state(1, 0, BS)), (0x84cae448, state(2, 1, BS)), (0x84cae450, state(3, 4, BS)), (0x84cae458, state(4, 2, BS)),
                (0x84cae4b8, state(5, 0, CS)), (0x84cae4c0, state(6, 2, CS)), (0x84cae4c8, state(7, 1, CS)),
                (0x84cad970, bind(8, BS)), (0x84cad978, bind(9, CS)), (0x84cad980, h_color), (0x84cad1c0, bind(11, CM)),
                (0x84cae600, state(12, 1, DS)), (0x84cae608, state(13, 1, DS)), (0x84cae610, state(14, 1, DS)), (0x84cae618, state(16, 1, DS)),
                (0x84cae620, state(17, 2, DS)), (0x84cae628, state(18, 4, DS)), (0x84cad988, bind(19, DS)),
                (0x84cad990, cmd(20, 2)), (0x84cad998, cmd(21, 2)), (0x84cad9a0, cmd(22, 2)),
                (0x84cad1c8, state(25, 1, PS)), (0x84cad1d0, state(26, 1, PS)), (0x84cad1d8, state(27, 1, PS)), (0x84cad1e0, state(28, 1, PS)),
                (0x84cad1e8, bind(29, PS)), (0x84cad1f0, h_offset), (0x84ca2dd0, cmd(30, 1)), (0x84cae868, cmd(31, 1)), (0x84cae798, cmd(32, 1))):
    wr(q(slot), stub(h), 8)
def h_mask():   # (the target and the four channels: a fifth argument)
    assert uc.reg_read(X[0]) == FP - CM; L(10, w(1), w(2) | w(3) << 8 | w(4) << 16 | w(5) << 24)
wr(q(0x84cad1b8), stub(h_mask), 8)
wr(q(0x84ca2dd8), 0, 4)
def h_enabled(): assert uc.reg_read(X[0]) == PASS + 0x568; L(40); uc.reg_write(X[0], en_bit)
def event(a):
    f = struct.unpack('<QIIQQQQ', uc.mem_read(a, 0x30))
    assert f[0] == JOB and f[1] == 2 and f[3] == CTX and f[4] == CTX + 0xf0 and f[5] == PASS and f[6] == 0
    return f[2]
def h_notify(): assert uc.reg_read(X[0]) == PASS + 0x568; L(41, event(uc.reg_read(X[1])))
def h_member(): assert uc.reg_read(X[0]) == TGT; L(42, event(uc.reg_read(X[1])))
def h_bpv(): L(43, (uc.reg_read(X[0]) - MOD) // 0x200); uc.reg_write(X[0], rng.getrandbits(32))
def h_draw(): assert uc.reg_read(X[1]) == CTX; L(44, (uc.reg_read(X[0]) - ITEM) // 0x100, w(2), w(3))
def h_material(): assert uc.reg_read(X[0]) == CTX and w(2) == 0; L(45, (uc.reg_read(X[1]) - ITEM) // 0x100); uc.reg_write(X[0], 0)
S_EN, S_NOT, S_MEM, S_BPV, S_DRAW = map(stub, (h_enabled, h_notify, h_member, h_bpv, h_draw))
hooks[0x8008fc00] = h_material
for a in hooks: uc.hook_add(UC_HOOK_CODE, lambda u, a, s, d: hooks[a](), begin=a, end=a)
seen = set()
SPANS = [(0x800865a8, 0x800865dc), (0x800894e8, 0x800895bc), (0x8008965c, 0x80089684), (0x800897e4, 0x80089f64), (0x80089f64, 0x80089fa0),
         (0x80089fd8, 0x80089ff0), (0x8008b034, 0x8008b13c), (0x8008b1c0, 0x8008b218), (0x8008b248, 0x8008b26c), (0x8008b380, 0x8008b3b0)]
uc.hook_add(UC_HOOK_BLOCK, lambda u, a, s, d: seen.update(range(a, a + s, 4)), begin=0x80084de0, end=0x8008b3d0)
NO_OBS, ALWAYS, DEF_NOTIFY, NO_MEMBER = q(0x84cb5d98), q(0x84caa400), q(0x84caa3f8), q(0x84caa3d8)
assert NO_OBS != ALWAYS

out = open(sys.argv[1], 'wb')
n = int(sys.argv[2]) if len(sys.argv) > 2 else 2000
rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
out.write(struct.pack('<I', n))
fl = lambda: rng.choice([0, 0x3f800000, 0xbf000000, rng.getrandbits(30)])
for c in range(n):
    uc.mem_write(DATA, b'\0' * 0x9200)
    cb = bytearray(rng.randbytes(0x180))
    def put(o, v, k): cb[o:o + k] = (v & ((1 << 8 * k) - 1)).to_bytes(k, 'little')
    word = rng.choice([rng.getrandbits(34), rng.getrandbits(34) & ~(1 << 17), rng.choice([0, 4, 8, 0x20, 0x40, 0x60, 0x1000, 0x40000]), 1 << rng.randrange(20)])
    put(0, word, 8); put(0x18, PASS, 8); put(0x28, JOB, 8)
    put(0x39, rng.choice([1, 4, 5, 8, rng.randrange(16)]), 1); put(0x3a, rng.choice([0, rng.getrandbits(8)]), 1); put(0x3b, rng.choice([0, 1, 2]), 1)
    put(0x58, rng.choice([8, 1, 2, 3, 4]), 1); put(0x5a, rng.choice([0xff, 0, 1, 0x80]), 1); put(0x5b, rng.choice([0xff, 0, 1]), 1)
    put(0x64, rng.randrange(4), 1); put(0x68, rng.choice([0, 0xffffffff, rng.getrandbits(32)]), 4); put(0x70, rng.choice([0, 0xffffffff, rng.getrandbits(32)]), 4)
    for k in range(4): put(0xa0 + 4 * k, fl(), 4)
    put(0xc0, rng.choice([0, 0, 1]), 8); put(0xc8, rng.choice([0, -1, 3]), 4); put(0xf3, rng.choice([0, 1, 1, rng.getrandbits(8) & 1]), 1)
    put(0x61, rng.getrandbits(8), 1)
    # (booleans the bind passes on: 0 / 1)
    for k in (0x148, 0x14c, 0x150): put(k, fl(), 4)
    put(0x155, rng.randrange(4), 1); put(0x15b, rng.randrange(3), 1); put(0x15c, rng.randrange(3), 1); put(0x15d, rng.choice([0, 7, rng.getrandbits(8)]), 1)
    uc.mem_write(SP, bytes(0x800)); uc.mem_write(CTX, bytes(cb))
    cnt, imask, dflags = rng.choice([0, 1, 2, 5, 8]), rng.choice([0xffffffff, 1, 6]), rng.getrandbits(32)
    items = [(rng.choice([0, 1, 1]), rng.choice([0, 0, 1]), rng.getrandbits(16), rng.choice([0, 1, 2])) for _ in range(3)]
    recs = [(rng.choice([rng.getrandbits(32), 1, 2, 7, 7]), rng.getrandbits(16) & 0x7ff, rng.randrange(3)) for _ in range(8)]
    for i, (own, bpv, lod, geom) in enumerate(items):
        a = ITEM + 0x100 * i
        wr(a, IVT + 0x100 * i, 8); wr(IVT + 0x100 * i + 0x58, S_DRAW if own else q(0x84cb5dc0), 8)
        wr(a + 8, MOD + 0x200 * i, 8); wr(MOD + 0x200 * i, MVT + 0x200 * i, 8); wr(MVT + 0x200 * i + 0x1e8, S_BPV if bpv else q(0x84ca30f8), 8)
        wr(a + 0x1e, lod, 2); wr(a + 0x68, SHP + 0x800 * i, 8); wr(SHP + 0x800 * i + 0x69e, geom, 1)
    for k, (m, s, i) in enumerate(recs):
        a = REC + 0x40 + 0x18 * k
        wr(REC + 8 * k, a, 8); wr(a + 8, m, 4); wr(a + 0xe, s, 2); wr(a + 0x10, ITEM + 0x100 * i, 8)
    wr(JOB + 0xd8, CMD, 8)
    offs = [(fl(), fl()) for _ in range(16)]
    for k, (a, b) in enumerate(offs): wr(PASS + 0x4c8 + 8 * k, a, 4); wr(PASS + 0x4cc + 8 * k, b, 4)
    # the observer: none, always enabled, its own test; its own notify or the default one, with a member (virtual or
    # not), the empty member or none
    en, en_bit, nt, mem = rng.choice([0, 1, 2]), rng.getrandbits(8), rng.choice([0, 1, 1]), rng.choice([0, 1, 2, 3, 4])
    wr(PASS + 0x568, OBSVT, 8); wr(OBSVT, S_NOT if nt == 0 else DEF_NOTIFY, 8); wr(OBSVT + 0x10, (NO_OBS, ALWAYS, S_EN)[en], 8)
    wr(PASS + 0x570, 0 if mem == 0 else TGT, 8)
    if mem == 1: wr(PASS + 0x578, S_MEM, 8)
    if mem == 2: wr(PASS + 0x578, 0x20, 8); wr(PASS + 0x580, 1, 8); wr(TGT, TGT + 0x40, 8); wr(TGT + 0x60, S_MEM, 8)
    if mem == 3: wr(PASS + 0x578, NO_MEMBER, 8)
    kinds = en | (en_bit & 1) << 2 | nt << 3 | mem << 4
    wr(SP + 0x60, CTX + 0xf0, 8); wr(SP + 0x98, PASS, 8); wr(SP + 0xd0, imask, 8); wr(SP + 0xa4, dflags, 4); wr(SP + 0x90, REC, 8)
    del log[:]
    for i in range(31): uc.reg_write(X[i], 0)
    for i, v in ((1, cnt), (21, dflags), (24, imask), (25, REC), (27, PASS), (29, FP)): uc.reg_write(X[i], v)
    uc.reg_write(UC_ARM64_REG_SP, SP)
    try: uc.emu_start(0x800865a8, END, count=200000)
    except UcError as e: raise RuntimeError('case %d pc %x: %s' % (c, uc.reg_read(UC_ARM64_REG_PC), e))
    assert uc.reg_read(UC_ARM64_REG_PC) == END
    out.write(bytes(cb) + struct.pack('<4I', cnt, imask, dflags, kinds))
    for it in items: out.write(struct.pack('<4I', *it))
    for x in recs: out.write(struct.pack('<3I', *x))
    for x in offs: out.write(struct.pack('<2I', *x))
    out.write(struct.pack('<I', len(log)) + b''.join(struct.pack('<I4Q', i, *v) for i, v in log) + bytes(uc.mem_read(CTX, 0x180)))
out.close()
total = {a for lo, hi in SPANS for a in range(lo, hi, 4)}
print('coverage: %d / %d' % (len(seen & total), len(total)), file=sys.stderr)
print('unreached: ' + ' '.join(hex(a) for a in sorted(total - seen)), file=sys.stderr)
