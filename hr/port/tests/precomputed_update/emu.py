# The precomputed culling's update, cull_precomputed 0x82bde830, whole, under unicorn on a random scene. Run from the
# image with it: the queue's push and pop, the list's erase, the base file name, the string replace. Stubbed and logged:
# the locks, the resource loads' functions, the box file's request (its path), the thread's message, the stage name, the
# release filter, the name hash. The coordinates are multiples of 1/4 and the cameras' axes are the world's, so the
# engine's fused products are exact.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/precomputed_update/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 answers[16]; u64 globals[8] (grid, events, stage owner, release queue, camera, game data,
# player objects' thread, the thread's own); the region's 0x8000 bytes before, after; u32 log length, entries of 2 u64.
import random, struct, sys, zlib
from unicorn import *
from unicorn.arm64_const import *

B, D, SIZE, STK, END = 0x80000000, 0x10000000, 0x8000, 0x20000000, 0x30000000
START, STOP = 0x82bde830, 0x82be01b0
RANGES = ((START, STOP), (0x82be0c80, 0x82be0e0c), (0x80934b30, 0x80934ccc), (0x80887780, 0x80887840),
          (0x803fb960, 0x803fbc80), (0x8002eda0, 0x8002f220))
M, EVS, EVT, CUTP, CUTS, NAMES, OWN, RES, RQ, PARAM, GRID, CAMM, CAMH, CAM, GD, TAB, ARR, PLM, PLL, PLC, BF, TBL, BOXP, BOXES, NODES, \
    ENTP, CAND, RING, CELLS, PACK, THR, VT, LOADO, HASHES, FILTER, PATHS, SETO = (
    0x0, 0x300, 0x400, 0x1400, 0x1440, 0x1500, 0x1600, 0x1700, 0x1c00, 0x1d00, 0x1e00, 0x2000, 0x2300, 0x2340, 0x2400, 0x2500, 0x2600,
    0x2700, 0x2c00, 0x2d00, 0x3700, 0x3780, 0x3800, 0x3840, 0x3a00, 0x4600, 0x4700, 0x4900, 0x4f00, 0x5100, 0x5200, 0x5300, 0x5400, 0x5500,
    0x5600, 0x5700, 0x5900)
NODE, NNODES = 0xd8, 12
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
PAC = {0xd503237f: 0xd503201f, 0xd503233f: 0xd503201f, 0xd50323bf: 0xd503201f, 0xd50323ff: 0xd503201f, 0xd65f0fff: 0xd65f03c0, 0xd65f0bff: 0xd65f03c0}
for lo, hi in RANGES:
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in PAC: struct.pack_into('<I', img, a - B, PAC[w])
gq = lambda a: struct.unpack_from('<Q', img, a - B)[0]
G = {k: gq(a) for k, a in dict(grid=0x84c9f3e8, events=0x84c9e090, owner=0x84c9e8a0, queue=0x84ca0448, cam=0x84c9e888, gd=0x84c9e180,
                               player=0x84c9e178, tls=0x84cb4890, guard0=0x84c9e840, guard1=0x84c9e7f0, guard2=0x84c9e528,
                               vtable=0x84ca2b00, empty=0x84c9e618).items()}
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xffffff) & ~0xfff)
uc.mem_write(B, bytes(img))
for base, size in ((D, SIZE), (STK, 0x20000), (END, 0x1000)): uc.mem_map(base, size)
for base in {g & ~0xfff for g in G.values()}:
    if not (B <= base < B + len(img)):
        try: uc.mem_map(base, 0x1000)
        except UcError: pass
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
for k in ('guard0', 'guard1', 'guard2'): uc.mem_write(G[k], b'\1')
uc.mem_write(G['tls'], struct.pack('<Q', END + 0x800))
uc.mem_write(G['empty'], struct.pack('<Q', END + 0xf00))   # (the empty string)
st = {}
X = lambda i: uc.reg_read(UC_ARM64_REG_X0 + i)
q = lambda a: struct.unpack('<Q', uc.mem_read(a, 8))[0]
def cstr(a):
    s = b''
    while not s or s[-1]: s += bytes(uc.mem_read(a + len(s), 1))
    return s[:-1]
def log(i, v): st['log'].append((i, v))
def ans(k): return st['ans'][k]
CAST, SEED, ACCEPT, SEND, COUNT = END + 0x100, END + 0x110, END + 0x120, END + 0x130, END + 0x140
def h_lock(): log(1, X(0))
def h_unlock(): log(2, X(0))
def h_release(): log(3, X(0))
def h_close(): log(4, X(0))
def h_done(): log(5, X(0)); return ans(0)
def h_finish(): log(6, X(0)); return ans(1)
def h_failed(): log(7, X(0)); return ans(2)
def h_ready(): log(8, X(0)); return ans(3)
def h_request(): log(9, X(0)); log(10, zlib.crc32(cstr(q(X(1))))); return ans(4)
def h_send(): log(11, X(0)); log(12, X(1) << 32 | X(2))
def h_stage():
    if not ans(5): return 0
    s = (b'CrumblingGanonCastle', b'CrumblingGanonCastleB', b'CrumblingGanonCastlf', b'Kokiri')[ans(6)] + b'\0'
    uc.mem_write(q(X(0)), s); return 1
def h_accept(): log(13, X(1)); return ans(7)
def h_seed(): return 0x1234
def h_hash(): log(14, X(1)); log(15, zlib.crc32(cstr(X(0)))); return ans(8)
def h_cast(): return X(0) if q(X(0) + 8) & 1 else 0
def h_tls(): return 0x7777
def h_count(): return struct.unpack('<i', uc.mem_read(X(0) + 8, 4))[0]
def h_format():
    o, fmt, v = X(0), cstr(X(2)).decode(), X(3)
    s = (fmt.replace('%s', cstr(v).decode()) if '%s' in fmt else fmt.replace('%016llx', '%016x' % v)).encode()[:0xff] + b'\0'
    uc.mem_write(o, struct.pack('<QI', o + 0xc, 0x100)); uc.mem_write(o + 0x10b, b'\0'); uc.mem_write(o + 0xc, s)
def h_memcpy(): uc.mem_write(X(0), bytes(uc.mem_read(X(1), X(2)))) if X(2) else None; return X(0)
def h_memcmp():
    a, b = bytes(uc.mem_read(X(0), X(2))), bytes(uc.mem_read(X(1), X(2)))
    return 0 if a == b else 1 if a > b else 0xffffffff
CAM0, CAM1 = END + 0x150, END + 0x160
CALLS = {CAM0: lambda: 0, CAM1: lambda: X(0), 0x83c62460: h_lock, 0x83c62470: h_unlock, 0x801b4090: h_release, 0x8080b4c0: h_close, 0x836d7aa0: h_done, 0x80383bc0: h_finish,
         0x80717dd0: h_failed, 0x801b13c0: h_ready, 0x82be2220: h_request, SEND: h_send, 0x805aaac0: h_stage, ACCEPT: h_accept, SEED: h_seed,
         0x80689bf0: h_hash, CAST: h_cast, 0x83c61cf0: h_tls, COUNT: h_count, 0x807199d0: h_format, 0x83c62370: h_memcpy, 0x83c623f0: h_memcpy,
         0x83c61f00: h_memcmp, 0x83c61e50: lambda: None}
def on_call(uc, a, sz, ud):
    r = CALLS[a]()
    if r is not None: uc.reg_write(UC_ARM64_REG_X0, r)
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
for a in CALLS: uc.hook_add(UC_HOOK_CODE, on_call, begin=a, end=a)
uc.hook_add(UC_HOOK_CODE, lambda uc, a, sz, ud: uc.emu_stop(), begin=END, end=END)
hits = set()
uc.hook_add(UC_HOOK_BLOCK, lambda uc, a, sz, ud: hits.update(range(a, a + sz, 4)), begin=START, end=STOP - 1)

IDS = [0x1111000000000000 + 0x0101 * i for i in range(14)]
KEY = 0xdca9ed78
def make(rng, ans):
    d = bytearray(SIZE)
    def Q(o, v): struct.pack_into('<Q', d, o, v & (1 << 64) - 1)
    def W(o, v): struct.pack_into('<I', d, o, v & 0xffffffff)
    def F(o, v): struct.pack_into('<f', d, o, v)
    def P(o, v, null=0): Q(o, 0 if rng.random() < null else D + v)
    def S(o, s): d[o:o + len(s) + 1] = s + b'\0'
    coord = lambda r=40: rng.randint(-4 * r, 4 * r) / 4
    ri, ch = rng.randint, rng.choice
    # vtables
    for k, a in ((0, CAST), (0x60 // 8, SEED), (0x20 // 8, ACCEPT)): Q(VT + 8 * k, a)
    Q(VT + 0x100 + 0x10, SEND)
    Q(VT + 0x180, CAST); Q(VT + 0x180 + 0x20, COUNT)
    # the culling object
    flags = 0x1002 if rng.random() < .93 else ch((0, 2, 0x1000))
    if rng.random() < .5: flags |= 1
    for b in (14, 15, 17): flags |= rng.getrandbits(1) << b
    if rng.random() < .8: flags |= 0x4000
    W(M + 0x48, flags); W(M + 0x4c, ch((0, 0x40, 0xc0, 0x80)) | (0x100 if rng.random() < .15 else 0))
    W(M + 0x50, ch((5,) * 10 + (0, 0, 1, 2, 2, 2, 3, 6, 6)))
    for o in (0x60, 0x80, 0x230): d[M + o:M + o + 0x20] = rng.randbytes(0x20)
    nan = struct.unpack('<f', struct.pack('<I', 0x7fc00000))[0]
    for i in range(3): F(M + 0xa0 + 4 * i, coord()); F(M + 0xac + 4 * i, coord())
    if rng.random() < .2: F(M + 0xac, nan)
    if rng.random() < .05: F(M + 0xa0, nan)
    def ring(o, arr, cap, n, width, gen):
        P(o, arr); W(o + 8, cap); first = ri(0, max(cap - 1, 0)); W(o + 0xc, first); W(o + 0x10, n)
        for i in range(n): d[arr + ((first + i) % cap) * width:arr + ((first + i) % cap) * width + width] = gen()
    cap = ri(1, 12); ring(M + 0xf8, RING, cap, ri(0, cap), 12, lambda: struct.pack('<3f', coord(), coord(), coord()))
    ids = lambda: struct.pack('<Q', ch(IDS[:6]))
    for k, o in enumerate((0x1c0, 0x1d8, 0x1f0)):
        cap = ri(1, 8); ring(M + o, RING + 0x100 + 0x100 * k, cap, ri(0, min(cap, 3)), 8, ids)
    P(M + 0x180, BF); P(M + 0x188, RES, .04)
    nb = ri(0, 4)
    if rng.random() < .12: Q(M + 0x188, D + RES + 0x200)
    # entries
    n, cap = ri(0, 6), ri(0, 10); n = min(n, cap)
    W(M + 0x190, n); W(M + 0x194, cap); P(M + 0x198, ENTP)
    order = list(range(NNODES)); rng.shuffle(order)
    used = rng.sample(IDS[:9], n)
    for i in range(n):
        e = NODES + NODE * order[i]
        Q(ENTP + 8 * i, D + e); Q(e, G['vtable'] + 0x10)
        W(e + 8, ch((0, 0, 1, 3, -10, -11, -11, -14, -14, -15))); d[e + 0xc] = rng.getrandbits(1)
        P(e + 0x10, SETO + 0x58 * ri(0, 3), .15); d[e + 0x18] = 1; Q(e + 0x40, used[i]); Q(e + 0x48, D + e + 0x54); W(e + 0x50, 0x80)
    if rng.random() < .5:
        for i in range(n):      # (the state 6 and the releases without a use)
            W(NODES + NODE * order[i] + 8, ch((0, -11, -14)))
    free = order[n:]
    P(M + 0x1a0, NODES + NODE * free[0]); P(M + 0x1a8, NODES)
    for a, b in zip(free, free[1:]): Q(NODES + NODE * a, D + NODES + NODE * b)
    for i in range(4): Q(SETO + 0x58 * i + 0x38, rng.getrandbits(64))
    P(M + 0x1b0, CAND); W(M + 0x1b8, ri(0, 12)); W(M + 0x1bc, 0)
    d[CAND:CAND + 0x200] = rng.randbytes(0x200)
    # the thread, its queue
    P(M + 0x228, THR, .15); Q(THR, D + VT + 0x100)
    cap = ch((0, 1, 2, 4, 4)); real = max(cap, 1)
    head = ri(0, 9) * 1; fill = ri(0, cap)
    if rng.random() < .3: fill = cap
    W(M + 0x250, cap); P(M + 0x258, CELLS); Q(M + 0x260, head); Q(M + 0x268, head + fill)
    for i in range(real):
        pos = head + i
        c = CELLS + 0x10 * (pos & (cap - 1) if cap else 0)
        if i < fill: Q(c, 0 if rng.random() < .3 or n == 0 else D + NODES + NODE * order[ri(0, n - 1)]); Q(c + 8, pos + 1)
        else: Q(c, 0); Q(c + 8, pos)
    W(M + 0x27c, ri(0, 5)); W(M + 0x278, ri(0, 3)); P(M + 0x280, PACK)
    # the stage
    P(OWN + 0x38, RES, .03)
    for k in range(2):
        r = RES + 0x200 * k
        P(r + 0x38, PATHS + 0x80 * k); W(r + 0x40, ch((0x60, 0x60, 0x12)))
        S(PATHS + 0x80 * k, ch((b'Work/Stage/Kokiri.game__Banc.bgyml', b'A\\B\\Dungeon_CheckSequence.x', b'NoDot_CheckSequence_CheckSequence', b'a.b/c', b'', b'Work/a.b/Plain', b'x/.hid',
                                b'_Check_CheckSequenceSequence.p')))
        P(r + 0x150, PARAM + 0x40 * ch((0, 0, 0, k)), .03); W(r + 0x164, ch((1, 1, 2, 5)))
        if struct.unpack_from('<Q', d, r + 0x150)[0] == 0: W(r + 0x164, 4)      # (the last release reads it)
        Q(PARAM + 0x40 * k, D + VT); Q(PARAM + 0x40 * k + 8, 1 if rng.random() < .97 else 0)
    P(RQ + 0x18, FILTER); Q(FILTER, D + VT); W(RQ + 0x60, 8); P(RQ + 0x68, HASHES); hd = ri(0, 20); W(RQ + 0x70, hd); W(RQ + 0x74, hd - ch((0, 3, 8)))
    # the event
    P(EVS + 0x68, EVT, .55); W(EVT + 0xeb0, ch((0, 2, 2, 2, -1))); P(EVT + 0xeb8, CUTP, .1); W(EVT + 0xf18, ch((0, 1, 1, 2, -1)))
    for i in range(2):
        P(CUTP + 8 * i, CUTS + 0x20 * i, .1); P(CUTS + 0x20 * i + 8, NAMES + 0x40 * i); W(CUTS + 0x20 * i + 0x10, ch((0x40, 0x40, 9)))
        S(NAMES + 0x40 * i, ch((b'Dm_Kokiri_0030', b'Dm_Title_0000', b'Dm_Title_00001', b'Dm_Other', b'', b'Dm_Kokir')))
    # the camera
    P(CAMM + 0x268, CAMH, .1); P(CAMH + 8, CAM, .1); Q(CAM, D + VT); 
    perm = list(range(3)); rng.shuffle(perm)
    for r in range(3):
        for c in range(3): F(CAM + 8 + 16 * r + 4 * c, (ch((1., -1.)) if perm[r] == c else 0.))
        F(CAM + 8 + 16 * r + 12, coord() or .25)   # (not 0: the fused eye has another sign of zero)
    # the game data: KEY in the flags' table, the arrays' table or neither
    P(GD + 0x18, TAB); W(GD + 0x10, ch((1, 4))); P(GD + 0x20, TAB + 0x80, .2); capn = ch((0, 1, 3, 5, 5)); W(GD + 0x2c, capn)
    P(GD + 0x78, ARR); W(GD + 0x70, ch((1, 3))); P(GD + 0x80, TAB + 0xc0, .2); capa = ch((0, 1, 3, 5, 5)); W(GD + 0x8c, capa)
    for k in range(4): d[TAB + 0x18 * k + 0x16] = rng.getrandbits(1)
    for base, cp in ((TAB + 0x80, capn), (TAB + 0xc0, capa)):
        for i in range(cp): W(base + 8 * i, ch((0, 5, 7))); W(base + 8 * i + 4, ri(0, 4))
        if cp and rng.random() < .6:
            s = KEY % cp; 
            for j in range(cp):
                if rng.random() < .6 or j == cp - 1: W(base + 8 * ((s + j) % cp), KEY); break
                W(base + 8 * ((s + j) % cp), 9)
    for k in range(3): Q(ARR + 0x40 * k, D + VT + 0x180); W(ARR + 0x40 * k + 8, ch((-1, 0, 1, 2))); P(ARR + 0x40 * k + 0x28, ARR + 0xc0 + k); d[ARR + 0xc0 + k] = rng.getrandbits(8)
    # the player
    P(PLM + 0x430, PLL); Q(PLL + 0x18, ch((0x7777, 0x7777, 5))); d[PLM + 0x490] = rng.getrandbits(8)
    P(PLM + 0x1f0, PLL + 0x40, .06); W(PLL + 0x40 + 0x50, ch((0x1f, 0x20, 0x20, 0x20, 0x40))); P(PLL + 0x40 + 0x58, 0x7000); P(0x7000 + 0xf8, PLC, .06)
    Q(PLC, D + VT); Q(PLC + 8, 1 if rng.random() < .95 else 0); d[PLC + 0x9bc] = rng.getrandbits(8); d[PLC + 0x9bd] = rng.getrandbits(8)
    # the box file
    W(BF + 8, ch((0, 2, 2, 2))); W(BF + 0xc, ch((0, 0, 0, 0, 0, 1, -10000))); P(BF + 0x10, TBL, .04); P(BF + 0x18 + 8, LOADO); P(LOADO + 0x30, TBL, .2)
    if rng.random() < .5: W(BF + 0xc, 0)
    W(TBL + 0x30, ri(0, 8)); P(TBL + 0x38, BOXP)
    for i in range(8):
        b = BOXES + 0x20 * i; Q(BOXP + 8 * i, D + b); Q(b, IDS[rng.randrange(len(IDS))] if rng.random() < .3 else IDS[i])
        for c in range(3):
            mid, half = coord(), ri(0, 120) / 4
            F(b + 8 + 4 * c, mid - half); F(b + 0x14 + 4 * c, mid + half)
    return d

out, n, seed = sys.argv[1], int(sys.argv[2]) if len(sys.argv) > 2 else 4000, int(sys.argv[3]) if len(sys.argv) > 3 else 1
rng = random.Random(seed)
with open(out, 'wb') as fo:
    fo.write(struct.pack('<I', n))
    for c in range(n):
        a = [int(rng.random() < p) for p in (.85, .85, .2, .85, .7, .85)] + [rng.choice((0, 1, 2, 3, 3)), rng.getrandbits(1),
             rng.choice((0, rng.getrandbits(32))), int(rng.random() < .9)] + [0] * 6
        d = make(rng, a)
        hasgrid, hasgd = rng.random() < .9, rng.random() < .9
        # (the camera's cast answers by its own table)
        cam = struct.unpack_from('<Q', d, CAMM + 0x268)[0] and struct.unpack_from('<Q', d, CAMH + 8)[0]
        st.update(log=[], ans=a)
        struct.pack_into('<Q', d, CAM, D + VT + 0x200); struct.pack_into('<Q', d, VT + 0x200, END + 0x150 + 0x10 * a[9])
        glob = [D + GRID if hasgrid else 0, D + EVS, D + OWN, D + RQ, cam if a[9] else 0, D + GD if hasgd else 0, D + PLM, 0x7777]
        uc.mem_write(D, bytes(d))
        for k, v in (('grid', glob[0]), ('events', glob[1]), ('owner', glob[2]), ('queue', glob[3]), ('cam', D + CAMM), ('gd', glob[5]), ('player', glob[6])):
            uc.mem_write(G[k], struct.pack('<Q', v))
        for r, v in ((UC_ARM64_REG_X0, D + M), (UC_ARM64_REG_SP, STK + 0x18000), (UC_ARM64_REG_X30, END)): uc.reg_write(r, v)
        try: uc.emu_start(START, END, count=1000000)
        except UcError as e: raise SystemExit("case %d: %s at %#x" % (c, e, uc.reg_read(UC_ARM64_REG_PC)))
        assert uc.reg_read(UC_ARM64_REG_PC) == END, (c, hex(uc.reg_read(UC_ARM64_REG_PC)))
        fo.write(struct.pack('<16I8Q', *a, *glob) + bytes(d) + bytes(uc.mem_read(D, SIZE)))
        fo.write(struct.pack('<I', len(st['log'])) + b''.join(struct.pack('<2Q', *e) for e in st['log']))
cover = set(range(START, STOP, 4))
print('coverage: %d / %d' % (len(hits & cover), len(cover)), file=sys.stderr)
miss = sorted(cover - hits)
if miss: print('unreached:', ' '.join(hex(a) for a in miss[:80]), file=sys.stderr)
