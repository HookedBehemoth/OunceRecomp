# Runs the engine's texture rollback f_806db9c0 (with f_83ad1ea0, murmur3_32) under unicorn on random files and writes the
# cases with the engine's results for host_libs.cpp. Stubs: the name resolver, the handle's find and release,
# texres_release (all logged), memcpy. The animations' patterns are constants (anim_curve_int tests the curves).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/texture_rollback/emu.py <cases.bin> [n] [seed]
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
img = bytearray(open(IMG, 'rb').read())
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (max(len(img), 0x05000000) + 0xffff) & ~0xffff)
OBJ, STK, STUB = 0x100000, 0x400000, 0x500000
uc.mem_map(OBJ, 0x80000); uc.mem_map(STK, 0x10000); uc.mem_map(STUB, 0x1000)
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


SPANS = [(0x806db9c0, 0x806dc278), (0x83ad1ea0, 0x83ad22bc)]
MGR, VT, FILE, STRS, MODELS, MATS, ANIMS, PERM, PATS, CONSTS, NAMEP, VIEWS, TEXV, TEXS, TABLE, NODES, ARG, LISTP = [OBJ + 0x2000 * i for i in range(18)]
K_RES, K_EN = STUB, STUB + 0x10
st = {}
def cstr(a):
    r = b''
    while (c := rd(a, 1)) != b'\0' and len(r) < 0x200: r += c; a += 1
    return r
def log(k, *parts): calls.append(bytes([k]) + b''.join(parts))
def text(a): s = cstr(a); return struct.pack('<H', len(s)) + s
def resolve():
    log(2, text(q(arg(2))), text(q(arg(3)))); assert arg(4) == FILE
    uc.mem_write(q(arg(1)), b'r' + cstr(q(arg(3)))[:100] + b'\0')
def release():
    k = arg(1); log(6, rd(k, 4), text(q(k + 8)), struct.pack('<Q', arg(2))); assert arg(0) == MGR
def key(s):
    import zlib
    c = 0xffffffff
    if not s: return 0
    tab = lambda c, b: None
    for b in s:
        c ^= b
        for _ in range(8): c = (c >> 1) ^ (0xedb88320 & -(c & 1))
    return ~c & 0xffffffff
def mur(s):
    h = 0
    for i in range(0, len(s), 4):
        k = int.from_bytes(s[i:i + 4], 'little')
        k = k * 0xcc9e2d51 & 0xffffffff; k = (k << 15 | k >> 17) & 0xffffffff; k = k * 0x1b873593 & 0xffffffff
        h ^= k
        if len(s) - i >= 4: h = (h << 13 | h >> 19) & 0xffffffff; h = (h * 5 + 0xe6546b64) & 0xffffffff
    h ^= len(s); h ^= h >> 16; h = h * 0x85ebca6b & 0xffffffff; h ^= h >> 13; h = h * 0xc2b2ae35 & 0xffffffff
    return h ^ h >> 16
HOOKS.update({K_RES: resolve, K_EN: lambda: st['enabled'], 0x80517d80: release,
              0x83c62370: lambda: (uc.mem_write(arg(0), rd(arg(1), arg(2))), arg(0))[1]})
# the name locks (f_8079b260 / f_8079cbd0 run): their pools are below the stack
def lock_pools():
    for i in range(4): w(STK + 0x68 * i, 'Q', STK + 0x68 * (i + 1) if i < 3 else 0); w(STK + 0x400 + 0x120 * i, 'Q', STK + 0x400 + 0x120 * (i + 1) if i < 3 else 0)
    w(MGR + 0x120, '4Q', 0, 0, 0, 0); w(MGR + 0x140, 'QQQII', 0, STK, STK, 0, 4)
    w(MGR + 0x160, 'QQII', MGR + 0x160, MGR + 0x160, 0, 0x110); w(MGR + 0x178, 'QQI', STK + 0x400, STK + 0x400, 4)
def mutex(m): return text(q(m + 0x28)) if m != MGR + 0x120 else b'map'
HOOKS.update({0x83c62460: lambda: log(4, mutex(arg(0))), 0x83c62470: lambda: log(5, mutex(arg(0))),
              0x83c62480: lambda: log(7, bytes([arg(1), arg(2)])), 0x83c62490: lambda: log(8, mutex(arg(0)))})
ready(SPANS)
w(q(0x84ca9bf0), 'Q', MGR)
EMPTY = OBJ + 0x7f000
w(q(0x84c9dad0), 'B', 0)
w(MGR + 0x1b8, 'Q', VT); w(VT, 'QQ', K_RES, K_EN)
NT = 10
def put(a, s): uc.mem_write(a, struct.pack('<H', len(s)) + s + b'\0')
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
    word = lambda: bytes(rng.randrange(97, 123) for _ in range(pick([1, 2, 3, 4, 5, 8, 17, 30, 130])))
    for _ in range(n):
        calls.clear()
        lock_pools()
        names = [word() for _ in range(NT)]
        for i, s in enumerate(names): put(STRS + 0x100 * i, s)
        st['enabled'] = rng.getrandbits(1)
        resolved = [(b'r' + s[:100]) if st['enabled'] else s[:125] for s in names]
        # each texture's view and bound name
        bound = [pick([0, 1, 2, 2, 2, 2]) for _ in range(NT)]
        bname = [rng.randrange(NT) for _ in range(NT)]
        for i in range(NT):
            w(TEXV + 0x80 * i + 0x40, 'Q', TEXS + 0x80 * i if bound[i] == 2 else 0); w(TEXS + 0x80 * i + 0x60, 'Q', STRS + 0x100 * bname[i])
        view = lambda i: TEXV + 0x80 * i if bound[i] else 0
        # the unify table: names -> targets
        unify, has_table, hashes = rng.getrandbits(1) | pick([0, 0, 2]), rng.random() < 0.85, pick([1, 2, 4, 8])
        entries = []
        for i in range(rng.randrange(0, 8)):
            nm = pick(resolved) if rng.random() < 0.8 else word()[:60]
            entries.append((nm, pick(names)[:60] if rng.random() < 0.9 else b''))
        entries.sort(key=lambda e: mur(e[0]) & (hashes - 1))
        buckets = pick([hashes, hashes, 1])
        w(TABLE, 'I', buckets); w(TABLE + 8, 'Q', TABLE + 0x100); w(TABLE + 0x30, 'I', hashes)
        for b in range(8): w(TABLE + 0x100 + 8 * b, 'Q', 0)
        prev = TABLE + 0x200; w(prev, 'Q', 0)
        seen = set()
        for i, (nm, tg) in enumerate(entries):
            N = NODES + 0x200 * i
            b = mur(nm) & (hashes - 1)
            if b not in seen and b < buckets: seen.add(b); w(TABLE + 0x100 + 8 * b, 'Q', prev)
            w(prev, 'Q', N); w(N, 'QIIQQ', 0, mur(nm), 0, N + 0x40, N + 0x100); uc.mem_write(N + 0x40, nm + b'\0'); uc.mem_write(N + 0x100, tg + b'\0')
            prev = N
        dflt = pick(names)[:125]
        uc.mem_write(STRS + 0x1800, dflt + b'\0'); w(MGR + 0x1f0, 'IIQ', key(dflt), 0, STRS + 0x1800)
        w(MGR + 0x2a9, 'B', unify); w(MGR + 0x190, 'Q', TABLE if has_table else 0)
        # the file: models of materials, animations
        nm_, na = rng.randrange(0, 3), rng.randrange(0, 4)
        w(FILE + 0x20, 'Q', STRS); w(FILE + 0x28, 'Q', MODELS); w(FILE + 0x68, 'Q', ANIMS); w(FILE + 0xdc, 'H', nm_); w(FILE + 0xe4, 'H', na)
        blob = struct.pack('<BBBBBBBB', st['enabled'], unify, has_table, buckets, hashes, len(entries), nm_, na)
        p = 0
        for m in range(nm_):
            cnt = rng.randrange(0, 3)
            w(MODELS + 0x78 * m + 0x38, 'Q', MATS + 0x400 * m); w(MODELS + 0x78 * m + 0x6c, 'H', cnt)
            blob += bytes([cnt])
            for i in range(cnt):
                tc = rng.randrange(0, 4); M = MATS + 0x400 * m + 0xb0 * i
                w(M + 0x18, 'QQ', VIEWS + p, NAMEP + p); w(M + 0xa2, 'B', tc)
                blob += bytes([tc])
                for t in range(tc):
                    x = rng.randrange(NT); w(VIEWS + p, 'Q', view(x)); w(NAMEP + p, 'Q', STRS + 0x100 * x); p += 8; blob += bytes([x])
        anames = [word() for _ in range(3)]
        for i, s in enumerate(anames): put(STRS + 0x1900 + 0x100 * i, s[:200])
        for a in range(na):
            A = ANIMS + 0x70 * a
            an, tc, pm = rng.randrange(3), rng.randrange(0, 4), rng.randrange(0, 3)
            w(A + 8, 'Q', STRS + 0x1900 + 0x100 * an); w(A + 0x28, 'Q', PERM + 0x200 * a); w(A + 0x62, 'H', pm); w(A + 0x6c, 'H', tc)
            w(A + 0x30, 'QQ', VIEWS + p, NAMEP + p)
            blob += bytes([an, tc, pm])
            for t in range(4):
                x = rng.randrange(NT); w(VIEWS + p, 'Q', view(x)); w(NAMEP + p, 'Q', STRS + 0x100 * x); p += 8; blob += bytes([x])
            for k in range(pm):
                P = PERM + 0x200 * a + 0x40 * k
                pc = rng.randrange(0, 4)
                w(P + 0x10, 'Q', PATS + 0x400 * a + 0x100 * k); w(P + 0x20, 'Q', CONSTS + 0x400 * a + 0x100 * k); w(P + 0x34, 'H', pc)
                blob += bytes([pc])
                for z in range(pc):
                    v = pick([-1, 0, 1, 2, 3]); w(PATS + 0x400 * a + 0x100 * k + 0x10 * z + 8, 'HH', 0xffff, z); w(CONSTS + 0x400 * a + 0x100 * k + 8 * z + 4, 'i', v)
                    blob += struct.pack('<i', v)
        nl = rng.randrange(0, 4)
        lst = [rng.randrange(3) for _ in range(nl)]
        for i, x in enumerate(lst): w(LISTP + 8 * i, 'Q', STRS + 0x1900 + 0x100 * x + 2); w(LISTP + 0x100 + 4 * i, 'f', 1.0)
        bm, ba, lo, a28, bnd = pick([0, 1, 1]), pick([0, 1, 1]), rng.getrandbits(1), rng.getrandbits(64), rng.randrange(0, 14)
        w(ARG, 'QBBB5xQQi4xQ', FILE, bm, ba, lo, LISTP, LISTP + 0x100, nl, a28)
        out.write(blob + struct.pack('<BBBBQI', nl, bm, ba, lo, a28, bnd) + bytes(lst) + bytes(bound) + bytes(bname))
        for s in names + anames + [dflt]: out.write(struct.pack('<H', len(s[:200])) + s[:200])
        for nm, tg in entries:
            for s in (nm, tg): out.write(struct.pack('<H', len(s)) + s)
            out.write(struct.pack('<I', mur(nm)))
        run(0x806db9c0, MGR, ARG, bnd)
        log_ = b''.join(calls)
        out.write(struct.pack('<I', len(log_)) + log_)
    coverage(SPANS)

main()
