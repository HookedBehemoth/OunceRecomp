# Runs the engine's g3d_res_bind_textures 0x80380230 (whole) under unicorn on random bfres files and bind arguments,
# and writes the cases with the engine's results for host.cpp. pacibsp / retab patched to nop / ret. The callees are
# done in Python, each logged with its arguments: the resolver's vfuncs (+8 enabled, +0 resolve: writes a name,
# sometimes into another buffer with another capacity), texres_request (a td or null), the mutex calls, f_80382f90 (an index, -1 or a repeat), f_83ad1c90 (bit 0 mostly set), f_806db9c0 and
# memcpy (copied). The inputs live in one region at 0x100000 that host.cpp maps at the same address; the case holds
# that region before and after, the callees' results in call order, the call log and the return value.
# Usage (repository root):
#   work/venv/bin/python -I hr/port/tests/res_bind_textures/emu.py <cases.bin> [n] [seed]
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
FN, FN_RETAB = 0x80380230, 0x80380868
TEXRES, CURVE, ANIMBIND, ROLLBACK, MEMCPY = 0x805c5ca0, 0x80382f90, 0x83ad1c90, 0x806db9c0, 0x83c62370
MUTEX_INIT = 0x83c62480
LOCKS = {0x83c62460: 4, 0x83c62470: 5, MUTEX_INIT: 10, 0x83c62490: 9}
EMPTY = 0x83cfdd43
img = bytearray(open(IMG, 'rb').read())
struct.pack_into('<I', img, FN - B, 0xd503201f)
struct.pack_into('<I', img, FN_RETAB - B, 0xd65f03c0)
assert img[EMPTY - B] == 0
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
OBJ, SZ, STK, STUB = 0x100000, 0x4000, 0x400000, 0x500000
uc.mem_map(OBJ, SZ); uc.mem_map(STK, 0x10000); uc.mem_map(STUB, 0x1000)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
S_EN, S_RES, RET = STUB, STUB + 0x10, STUB + 0x800
SP = STK + 0x8000
MGR, VT, PATH, ALT, ARG, TDS, FILE = (OBJ, OBJ + 0x300, OBJ + 0x400, OBJ + 0x500, OBJ + 0x600, OBJ + 0x700,
                                      OBJ + 0x1000)
NTD = 8

st = {}
def rd(a, n): return bytes(uc.mem_read(a, n))
def q(a): return struct.unpack('<Q', rd(a, 8))[0]
def cstr(a, lim=0x200):
    b = rd(a, lim)
    return b[:b.index(b'\0')] if b'\0' in b else b
def x(r): return uc.reg_read(r)
def lstr(s): return struct.pack('<H', len(s)) + s

def hook(uc, a, sz, ud):
    r = None
    log, res = st['log'], st['res']
    if a == S_EN:
        v = st['rng'].getrandbits(32) if st['rng'].random() < 0.5 else st['rng'].choice([0, 1])
        res.append(struct.pack('<I', v)); r = v
        log.append(struct.pack('<B', 1))
    elif a == S_RES:
        rng = st['rng']
        bufp, fnp, tnp, f = x(UC_ARM64_REG_X1), x(UC_ARM64_REG_X2), x(UC_ARM64_REG_X3), x(UC_ARM64_REG_X4)
        assert x(UC_ARM64_REG_X0) == MGR + 0x1b8
        log.append(struct.pack('<BQ', 2, f) + lstr(cstr(q(fnp))) + lstr(cstr(q(tnp))) + struct.pack('<i', struct.unpack('<i', rd(bufp + 8, 4))[0]))
        repoint = rng.random() < 0.3
        cap = rng.choice([1, 2, 8, 0x40]) if repoint else struct.unpack('<i', rd(bufp + 8, 4))[0]
        s = bytes(rng.choice(b'abcXYZ_') for _ in range(rng.randrange(0, cap)))
        res.append(struct.pack('<BiH', repoint, cap, len(s)) + s)
        if repoint:
            uc.mem_write(bufp, struct.pack('<Q', ALT)); uc.mem_write(bufp + 8, struct.pack('<i', cap))
        dst = q(bufp)
        uc.mem_write(dst, s + b'\0')
        r = 0
    elif a == TEXRES:
        rq = x(UC_ARM64_REG_X1)
        pre = q(rq)
        kind = 0 if pre == q(MGR + 0x10) else (1 if pre == EMPTY else 2)
        log.append(struct.pack('<BBI', 3, kind, x(UC_ARM64_REG_X2) & 0xffffffff) + lstr(cstr(q(rq + 8))) + rd(rq + 0x10, 9) + rd(rq + 0x20, 16))
        v = 0 if st['rng'].random() < st['pnull'] else TDS + 0x100 * st['rng'].randrange(NTD)
        res.append(struct.pack('<Q', v)); r = v
    elif a in LOCKS:
        m = x(UC_ARM64_REG_X0)
        log.append(bytes([LOCKS[a]]) + (bytes([x(UC_ARM64_REG_X1), x(UC_ARM64_REG_X2)]) if a == MUTEX_INIT else
                                        b'map' if m == MGR + 0x120 else lstr(cstr(q(m + 0x28)))))
        r = 0
    elif a == CURVE:
        c = x(UC_ARM64_REG_X1)
        log.append(struct.pack('<BQIBI', 6, x(UC_ARM64_REG_X0), struct.unpack('<I', rd(c, 4))[0], rd(c + 0x1c, 1)[0],
                               x(UC_ARM64_REG_S0) & 0xffffffff))
        rng = st['rng']
        v = rng.choice([-1, 0, 1, 2, 3, rng.getrandbits(32) - (1 << 31)])
        res.append(struct.pack('<i', v)); r = v & 0xffffffff
    elif a == ANIMBIND:
        assert x(UC_ARM64_REG_X0) == MGR
        log.append(struct.pack('<BQIQQBQQ', 7, x(UC_ARM64_REG_X1), x(UC_ARM64_REG_X2) & 0xffffffff, x(UC_ARM64_REG_X3),
                               x(UC_ARM64_REG_X4), x(UC_ARM64_REG_X5) & 0xff, x(UC_ARM64_REG_X6), x(UC_ARM64_REG_X7)))
        rng = st['rng']
        v = rng.getrandbits(32) | 1 if rng.random() > st['pfail'] else rng.getrandbits(32) & ~1
        res.append(struct.pack('<I', v)); r = v
    elif a == ROLLBACK:
        assert x(UC_ARM64_REG_X0) == MGR
        log.append(struct.pack('<B', 8) + rd(x(UC_ARM64_REG_X1), 0x38) + struct.pack('<I', x(UC_ARM64_REG_X2) & 0xffffffff))
        r = 0
    elif a == MEMCPY:
        d, s, n = x(UC_ARM64_REG_X0), x(UC_ARM64_REG_X1), x(UC_ARM64_REG_X2)
        if n: uc.mem_write(d, rd(s, n))
        r = d
    if r is not None:
        uc.reg_write(UC_ARM64_REG_X0, r)
        uc.reg_write(UC_ARM64_REG_PC, x(UC_ARM64_REG_X30))
uc.hook_add(UC_HOOK_CODE, hook, begin=STUB, end=STUB + 0x100)
for _a in (TEXRES, CURVE, ANIMBIND, ROLLBACK, MEMCPY, *LOCKS): uc.hook_add(UC_HOOK_CODE, hook, begin=_a, end=_a)

# the name locks (f_8079b260 / f_8079cbd0 run): their pools are below the stack
def lock_pools():
    w = lambda a, fmt, *v: uc.mem_write(a, struct.pack('<' + fmt, *v))
    for i in range(4): w(STK + 0x68 * i, 'Q', STK + 0x68 * (i + 1) if i < 3 else 0); w(STK + 0x400 + 0x120 * i, 'Q', STK + 0x400 + 0x120 * (i + 1) if i < 3 else 0)
    w(MGR + 0x120, '4Q', 0, 0, 0, 0); w(MGR + 0x140, 'QQQII', 0, STK, STK, 0, 4)
    w(MGR + 0x160, 'QQII', MGR + 0x160, MGR + 0x160, 0, 0x110); w(MGR + 0x178, 'QQI', STK + 0x400, STK + 0x400, 4)

class Heap:
    def __init__(self, base): self.p = base
    def alloc(self, n, al=8):
        self.p = (self.p + al - 1) & ~(al - 1); a = self.p; self.p += n
        assert self.p < OBJ + SZ
        return a

NAMES = [b'Mat_A', b'Mat_B', b'Tex_Alb', b'', b'Anim_Walk', b'Anim_Walk2', b'X' * 0x90]

def resstr(h, s):
    a = h.alloc(2 + len(s) + 1, 2)
    uc.mem_write(a, struct.pack('<H', len(s)) + s + b'\0')
    return a

def build(rng):
    uc.mem_write(OBJ, bytes(SZ))
    h = Heap(FILE + 0x100)
    # the manager: +0x10 the path buffer, +0x18 its cap, +0x1b8 the resolver (vtable: +0 resolve, +8 enabled)
    uc.mem_write(MGR + 0x10, struct.pack('<Qi', PATH, rng.choice([1, 2, 0x20, 0x100])))
    uc.mem_write(PATH, bytes(rng.getrandbits(8) | 1 for _ in range(0x100)))
    uc.mem_write(MGR + 0x1b8, struct.pack('<Q', VT)); uc.mem_write(VT, struct.pack('<QQ', S_RES, S_EN))
    for i in range(NTD):
        uc.mem_write(TDS + 0x100 * i + 0x88, struct.pack('<QQ', rng.getrandbits(64), rng.getrandbits(64)))
    # the file
    fname = resstr(h, rng.choice(NAMES))
    nm = rng.choice([0, 1, 2, 3])
    models = h.alloc(0x78 * max(nm, 1))
    for mi in range(nm):
        nmat = rng.choice([0, 1, 2, 3])
        mats = h.alloc(0xb0 * max(nmat, 1))
        uc.mem_write(models + 0x78 * mi + 0x38, struct.pack('<Q', mats))
        uc.mem_write(models + 0x78 * mi + 0x6c, struct.pack('<H', nmat))
        for j in range(nmat):
            nt = rng.choice([0, 1, 2, 4])
            names = h.alloc(8 * max(nt, 1)); views = h.alloc(8 * max(nt, 1)); slots = h.alloc(8 * max(nt, 1))
            for k in range(nt): uc.mem_write(names + 8 * k, struct.pack('<Q', resstr(h, rng.choice(NAMES))))
            m = mats + 0xb0 * j
            uc.mem_write(m + 0x18, struct.pack('<QQ', views, names)); uc.mem_write(m + 0x98, struct.pack('<Q', slots))
            uc.mem_write(m + 0xa2, bytes([nt]))
    na = rng.choice([0, 1, 2, 4])
    anims = h.alloc(0x70 * max(na, 1))
    anim_names = []
    for i in range(na):
        a = anims + 0x70 * i
        an = resstr(h, rng.choice(NAMES[3:6]))
        anim_names.append(an + 2)
        npm = rng.choice([0, 1, 2])
        pms = h.alloc(0x40 * max(npm, 1))
        for p in range(npm):
            pm = pms + 0x40 * p
            ni = rng.choice([0, 1, 3])
            infos = h.alloc(0x10 * max(ni, 1)); curves = h.alloc(0x30 * 4); consts = h.alloc(8 * 4)
            for c in range(4): uc.mem_write(consts + 8 * c + 4, struct.pack('<i', rng.choice([-1, 0, 1, 5])))
            for t in range(ni):
                ci = 0xffff if rng.random() < 0.3 else rng.randrange(4)
                uc.mem_write(infos + 0x10 * t + 8, struct.pack('<HH', ci, rng.randrange(4)))
            uc.mem_write(pm + 0x10, struct.pack('<QQQ', infos, curves, consts))
            uc.mem_write(pm + 0x34, struct.pack('<H', ni))
        uc.mem_write(a + 8, struct.pack('<Q', an)); uc.mem_write(a + 0x28, struct.pack('<Q', pms))
        uc.mem_write(a + 0x62, struct.pack('<H', npm)); uc.mem_write(a + 0x6c, struct.pack('<H', rng.choice([0, 1, 3])))
    uc.mem_write(FILE + 0x20, struct.pack('<QQ', fname, models)); uc.mem_write(FILE + 0x68, struct.pack('<Q', anims))
    uc.mem_write(FILE + 0xdc, struct.pack('<H', nm)); uc.mem_write(FILE + 0xe4, struct.pack('<H', na))
    # the arg
    nl = rng.choice([0, 1, 2, 3])
    lnames = h.alloc(8 * max(nl, 1)); frames = h.alloc(4 * max(nl, 1))
    for k in range(nl):
        r = rng.random()
        if anim_names and r < 0.35: p = rng.choice(anim_names)
        else:
            p = h.alloc(0x20); uc.mem_write(p, rng.choice(NAMES[3:6]) + b'\0')
        uc.mem_write(lnames + 8 * k, struct.pack('<Q', p))
        uc.mem_write(frames + 4 * k, struct.pack('<f', rng.choice([0.0, 1.5, -2.0, 1e9])))
    ab = bytearray(rng.getrandbits(8) for _ in range(0x50))
    struct.pack_into('<Q', ab, 0, FILE)
    ab[8] = rng.choice([0, 1, 1, 2]); ab[9] = rng.choice([0, 1, 1, 2]); ab[0xa] = rng.choice([0, 1, 7])
    struct.pack_into('<QQi', ab, 0x10, lnames, frames, rng.choice([nl, nl, 0, -1]))
    ab[0x38] = rng.choice([0, 1, 0x80])
    if rng.random() < 0.5: struct.pack_into('<Q', ab, 0x48, 0)
    uc.mem_write(ARG, bytes(ab))

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 2000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    for _ in range(n):
        build(rng)
        lock_pools()
        before = rd(OBJ, SZ)
        st.update(log=[], res=[], rng=rng, pnull=rng.choice([0.0, 0.05, 0.3]), pfail=rng.choice([0.0, 0.1, 0.4]))
        uc.ctl_flush_tb()
        uc.reg_write(UC_ARM64_REG_SP, SP)
        uc.reg_write(UC_ARM64_REG_X0, MGR); uc.reg_write(UC_ARM64_REG_X1, ARG); uc.reg_write(UC_ARM64_REG_X30, RET)
        uc.emu_start(FN, RET, count=2000000)
        assert uc.reg_read(UC_ARM64_REG_PC) == RET, hex(uc.reg_read(UC_ARM64_REG_PC))
        ret = x(UC_ARM64_REG_X0) & 0xffffffff
        uc.mem_write(MGR + 0x120, before[0x120:0x190])   # (the locks, taken and released: the host's are its own)
        after = rd(OBJ, SZ)
        res, log = b''.join(st['res']), b''.join(st['log'])
        runs, i = [], 0
        while i < SZ:
            if before[i] == after[i]: i += 1; continue
            j = i
            while j < SZ and before[j] != after[j]: j += 1
            runs.append(struct.pack('<II', i, j - i) + after[i:j]); i = j
        out.write(before + struct.pack('<II', len(res), len(log)) + res + log + struct.pack('<I', len(runs)) + b''.join(runs)
                  + struct.pack('<I', ret))

main()
