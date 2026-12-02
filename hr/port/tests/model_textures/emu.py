# Runs model_unit_material_textures_update (f_8051a180, f_8359f710, f_835bbe50) under unicorn on random units, materials and
# pools and writes the cases with the engine's results for host_libs.cpp. No stubs: the unit's virtuals are the engine's
# defaults (of the ModelUnit vtable).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/model_textures/emu.py <cases.bin> [n] [seed]
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
img = bytearray(open(IMG, 'rb').read())
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (max(len(img), 0x05000000) + 0xffff) & ~0xffff)
OBJ, STK, STUB = 0x100000, 0x400000, 0x500000
uc.mem_map(OBJ, 0x100000); uc.mem_map(STK, 0x10000); uc.mem_map(STUB, 0x1000)
STOP = STUB + 0x800
SP = STK + 0x8000
X = [UC_ARM64_REG_X0 + i for i in range(29)]
w = lambda a, fmt, *v: uc.mem_write(a, struct.pack('<' + fmt, *v))
rd = lambda a, n: bytes(uc.mem_read(a, n))
pw = lambda a, v: struct.pack_into('<Q', img, a - B, v)
arg = lambda i: uc.reg_read(X[i])
s0 = lambda: uc.reg_read(UC_ARM64_REG_S0)
q = lambda a: struct.unpack('<Q', rd(a, 8))[0]
f32 = lambda x: struct.unpack('<f', struct.pack('<f', x))[0]
bits = lambda x: struct.unpack('<I', struct.pack('<f', x))[0]
calls = []
reached = set()
HOOKS = {}
def hook(uc, a, sz, ud):
    r = HOOKS[a]()
    if r is not None: uc.reg_write(X[0], r & 0xffffffffffffffff)
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
def ready(spans):
    uc.mem_write(B, bytes(img)); uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
    for a in HOOKS: uc.hook_add(UC_HOOK_CODE, hook, begin=a, end=a)
    for lo, hi in spans: uc.hook_add(UC_HOOK_CODE, lambda uc, a, sz, ud: reached.add(a), begin=lo, end=hi - 1)
def coverage(spans):
    total = [x for lo, hi in spans for x in range(lo, hi, 4) if struct.unpack_from('<I', img, x - B)[0] not in (0, 0xd503201f)]
    missed = [hex(x) for x in total if x not in reached]
    print(f'coverage: {len(total) - len(missed)} / {len(total)}', file=sys.stderr)
    if missed: print('unreached: ' + ' '.join(missed), file=sys.stderr)


SPANS = [(0x80519dc0, 0x8051a178), (0x8051a180, 0x8051a43c), (0x8359f710, 0x8359fa78), (0x835bbe50, 0x835bbec8), (0x835b8540, 0x835b8550), (0x80519cd0, 0x80519dbc)]
UNIT, VT, MATS, SHD, RES, INFOS, TEX, ENT, ITEMS, RECS, SHR, SAMP, CTX, POOL, LST, STRS, MEMB = [OBJ + 0x8000 * i for i in range(17)]
g = lambda o: struct.unpack_from('<Q', img, 0x84c28cc8 - B + o)[0]
params = []
HOOKS[STUB + 0x100] = lambda: params.append(struct.pack('<IIQQ', arg(1), arg(2) & 0xffffffff, *struct.unpack('<QQ', rd(arg(3), 16))))
ready(SPANS)
for o in (0xc8, 0x1e8, 0x200): w(VT + o, 'Q', g(o))
w(VT + 0x200, 'Q', STUB + 0x40); w(VT + 0x158, 'Q', STUB + 0x100)
for i, x in enumerate((0xf9408008, 0x52800e09, 0x9b297c29, 0xf8696908, 0x7940a500, 0xd65f03c0)): w(STUB + 0x40 + 4 * i, 'I', x)
def run(pc, *args):
    for i, v in enumerate(args): uc.reg_write(X[i], v & 0xffffffffffffffff)
    uc.reg_write(UC_ARM64_REG_SP, SP); uc.reg_write(UC_ARM64_REG_X30, STOP)
    try: uc.emu_start(pc, STOP, count=500000)
    except UcError:
        print('at', hex(uc.reg_read(UC_ARM64_REG_PC)), 'lr', hex(uc.reg_read(UC_ARM64_REG_X30)), file=sys.stderr); raise
    assert uc.reg_read(UC_ARM64_REG_PC) == STOP
    return uc.reg_read(X[0])




def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 4000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    pick = rng.choice
    out.write(struct.pack('<I', n))
    NM = [b'a', b'b', b'abc', b'ab', b'', b'zz']
    for _ in range(n):
        for base in (UNIT, TEX, ITEMS, RECS, CTX, SHR, POOL): uc.mem_write(base, b'\0' * 0x7000)
        nm, ns = rng.randrange(0, 4), rng.randrange(0, 5)
        ring, hast, byptr = rng.getrandbits(16), rng.getrandbits(8), rng.getrandbits(1)
        np, nl, haspool = rng.randrange(0, 5), rng.randrange(0, 4), rng.random() < 0.85
        w(UNIT, 'Q', VT); w(UNIT + 0x14, 'H', ring); w(UNIT + 0xf4, 'HH', ns, nm); w(UNIT + 0x100, 'Q', ENT); w(UNIT + 0x108, 'Q', MATS)
        w(UNIT + 0x110, 'Q', MATS + 0x1000 if byptr else 0); w(UNIT + 0x158, 'QQ', ITEMS + 0x4000, RECS); w(UNIT + 0x300, 'B', hast)
        blob = struct.pack('<BBHBBBBB', nm, ns, ring, hast, byptr, np, nl, haspool)
        # names: text offset +2 in a length-prefixed string
        for i, s in enumerate(NM): w(STRS + 0x40 * i, 'H', len(s)); uc.mem_write(STRS + 0x40 * i + 2, s + b'\0')
        for m in range(nm):
            M = MATS + 0x80 * m; S = SHD + 0x100 * m; R = RES + 0x300 * m; F = INFOS + 0x400 * m
            w(MATS + 0x1000 + 8 * m, 'Q', M); w(M, 'Q', S); w(M + 0x68, 'Q', TEX + 0x40 * m); w(S + 0x88, 'Q', R)
            uc.mem_write(R, b'\0' * 0x300); w(R + 0x18, 'Q', F)
            infos = [pick([-1, 0, 1, 2, 3]) for _ in range(3)]; member = pick([-1, -1, 0, 1, 2, 3])
            w(R + 0x10, 'hhh', *infos); w(R + 0x214, 'b', member)
            sp = pick([-1, 0, 5, 0x7fff, -2]); w(R + 8, 'h', sp)
            w(F + 0x40, 'QQQ', F + 0x100, F + 0x180, F + 0x1c0)
            fl = rng.getrandbits(2) | pick([0, 0x10])
            w(TEX + 0x40 * m + 0x12, 'B', fl); w(TEX + 0x40 * m + 0x18, 'QQ', 7, 7)
            blob += struct.pack('<hhhhbB', sp, *infos, member, fl)
            for i in range(4):
                cnt, nx = pick([0, 1, 1, 2]), rng.randrange(len(NM))
                w(F + 0x100 + 8 * i, 'Q', STRS + 0x40 * nx); w(F + 0x180 + 2 * i, 'H', cnt); w(F + 0x1c0 + 2 * i, 'H', 8 * i); blob += bytes([cnt, nx])
        names = []
        for i in range(np):
            T = POOL + 0x1000 + 0x940 * i
            nx, mc, pi = rng.randrange(len(NM)), rng.randrange(0, 3), rng.getrandbits(2) if rng.random() < 0.8 else 0xff
            uc.mem_write(STRS + 0x1000 + 0x20 * i, NM[nx] + b'\0'); w(STRS + 0x1000 + 0x20 * i + 15, 'B', 0xee)
            w(T + 0xa0, 'QI', STRS + 0x1000 + 0x20 * i, 16); w(T + 0x361, 'B', pi); w(T + 0x6f0, 'IIQ', mc, 0, MEMB + 0x40 * i)
            blob += struct.pack('<BBB', nx, mc, pi)
            for j in range(mc):
                tgt, pv = MEMB + 0x1000 + 0x400 * (3 * i + j), pick([0, 1, 2, 0xff, 9]); w(MEMB + 0x40 * i + 8 * j, 'Q', tgt); w(tgt + 0x361, 'B', pv); blob += bytes([pv])
        w(CTX + 0x3108, 'Q', POOL if haspool else 0); w(POOL + 0x1c0, 'IIQ', np, 0, POOL + 0x1000)
        w(CTX + 0x3af0, 'IIQ', nl, 0, LST)
        for i in range(nl):
            T = LST + 0x100 + 0x200 * i; nx = rng.randrange(len(NM))
            uc.mem_write(STRS + 0x2000 + 0x20 * i, NM[nx] + b'\0'); w(LST + 8 * i, 'Q', T); w(T + 0xa0, 'QI', STRS + 0x2000 + 0x20 * i, 16); blob += bytes([nx])
        for k in range(ns):
            E = ENT + 0x70 * k; R = SHR + 0x800 * k; FL = SHR + 0x7000 - 0x100 * 0 + 0x60 * k
            mi, owner, hasitem, im = rng.randrange(0, 4), pick([0, 0, 0, 1]), rng.random() < 0.85, rng.randrange(0, 4)
            w(E, 'Q', FL); w(FL + 0x48, 'Q', R); w(FL + 0x52, 'H', mi)
            w(R + 0x10 + 0x2d, 'B', owner)
            sl = []
            for p in range(23):
                use, a, b_ = rng.random() < 0.12, pick([-1, -1, -1, 0, 5]), pick([-1, -1, -1, 0, 5])
                sl.append(struct.pack('<Bbb', use, a, b_))
                P = SAMP + 0x100 * 0 + 0x10 * 0
                O = MEMB + 0x7000 - 0x100 * 0
                w(R + 0x10 + 0x40 * p + 8, 'Q', 1 if use else 0)
                OBJP = SAMP + 0x20 * (23 * k + p); SS = SAMP + 0x2000 + 0x100 * ((23 * k + p))
                w(R + 0x10 + 0x40 * p + 0x10, 'Q', OBJP); w(OBJP + 0x10, 'Q', SAMP + 0x2000 + 0x100 * (3 * (a + 1 > 0) * 0 + (0 if a == -1 else 1 if a == 0 else 2) * 3 + (0 if b_ == -1 else 1 if b_ == 0 else 2)))
            for ia, va in enumerate((-1, 0, 5)):
                for ib, vb in enumerate((-1, 0, 5)):
                    T = SAMP + 0x2000 + 0x100 * (3 * ia + ib); w(T + 8 + 4 * 0x1e, 'ii', va, vb)
            if hasitem: w(ITEMS + 0x4000 + 8 * k, 'Q', ITEMS + 0x100 * k); w(ITEMS + 0x100 * k + 0x1a, 'H', im); w(ITEMS + 0x100 * k + 0x5a, 'B', 0x77)
            w(RECS + 0x10 * k + 8, 'B', 0x55)
            blob += struct.pack('<HBBH', mi, owner, hasitem, im) + b''.join(sl)
        pre, number, n3c, st_ = pick([0, 0, 1, 2]), rng.getrandbits(pick([8, 32])), rng.getrandbits(32), rng.getrandbits(16)
        params.clear()
        w(CTX + 0x3b0, 'I', number); w(CTX + 0x3c00, 'I', n3c); w(UNIT + 0x12, 'H', st_); w(UNIT + 0xb0, 'I', 0x1234)
        run((0x80519dc0, 0x835b8540, 0x80519cd0)[pre], UNIT, CTX)
        tx = lambda a: 0xff if not a else 0xfe if a == 7 else (a - POOL - 0x1000 - 0x1a8) // 0x940
        res = rd(UNIT + 0x14, 2) + rd(UNIT + 0x300, 1)
        for m in range(nm): res += rd(TEX + 0x40 * m + 0x12, 1) + bytes([tx(q(TEX + 0x40 * m + 0x18)) & 0xff, tx(q(TEX + 0x40 * m + 0x20)) & 0xff])
        for k in range(ns): res += rd(RECS + 0x10 * k + 8, 1) + rd(ITEMS + 0x100 * k + 0x5a, 1)
        res += rd(UNIT + 0x12, 2) + rd(UNIT + 0xb0, 4) + bytes([len(params)]) + b''.join(params)
        out.write(blob + struct.pack('<BIIH', pre, number, n3c, st_) + res)
    coverage(SPANS)

main()
