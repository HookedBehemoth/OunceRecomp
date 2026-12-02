# Runs the engine's texture requests under unicorn on random managers and writes the cases with the engine's results for
# host_libs.cpp: texres_request 0x805c5ca0 (with the retry in it), texres_request_retry_dummy 0x831ded30,
# texdata_make_alias 0x807974f0 and the take of a reference f_809ef1e0. Stubs: the file's load, its object's cast, the
# registration, texdata_alloc, texdata_create, texdata_destroy, texdata_drop_replace, texdata_slot_delayed_free,
# texheap_mark_evictable, f_811552e0, the formats, the os calls.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/texture_request/emu.py <cases.bin> [n] [seed]
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
img = bytearray(open(IMG, 'rb').read())
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (max(len(img), 0x05000000) + 0xffff) & ~0xffff)
OBJ, STK, STUB = 0x100000, 0x400000, 0x500000
uc.mem_map(OBJ, 0x40000); uc.mem_map(STK, 0x10000); uc.mem_map(STUB, 0x1000)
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


import zlib
SPANS = [(0x805c5ca0, 0x805c7148), (0x831ded30, 0x831df1e4), (0x807974f0, 0x807978b8), (0x809ef1e0, 0x809ef7e4)]
P = [OBJ + 0x2000 * i for i in range(20)]
MGR, TMGR, OWN, HEAP, BLOCKS, NODES, REQ, NAMES, NAMES2, TDS, TDS2, LIST, USERS, MIPS, RES, KEYS, PATH, NODES2, TABLE, TEXT = P
VT, UVT, RVT = STUB + 0x400, STUB + 0x440, STUB + 0x480
K_CALL, K_SET, K_CAST, K_USER = STUB, STUB + 0x10, STUB + 0x20, STUB + 0x30
FRESH, FREQV, IS_LOCKED = 7, 19200001, 0x83c62c80
NTD = 7
st = {}
d = lambda a: struct.unpack('<I', rd(a, 4))[0]
h_ = lambda a: struct.unpack('<H', rd(a, 2))[0]
td = lambda i: TDS + 0x400 * i
def cstr(a):
    r = b''
    while (c := rd(a, 1)) != b'\0': r += c; a += 1
    return r
def log(k, *parts): calls.append(bytes([k]) + b''.join(parts))
def text(a): s = a if isinstance(a, bytes) else cstr(a); return struct.pack('<H', len(s)) + s
def key(a): return rd(a, 4) + text(q(a + 8))
def tdi(a): i, r = divmod(a - TDS, 0x400); assert r == 0 and i < 8, hex(a); return bytes([i])
def texi(a): return b'\xff' if a == 0 else tdi(a - 0x58)
def lis(a): return b'\xff' if a == 0 else bytes([(a - LIST) // 0x40])
def u32(v): return struct.pack('<I', v & 0xffffffff)
def call_retry():
    log(1, bytes([arg(0) == TMGR + 0x198, arg(1) == REQ])); t, s = st['retry']; uc.reg_write(UC_ARM64_REG_X1, s); return td(t) + 0x58
def alloc():
    assert arg(0) == MGR; log(2, struct.pack('<Q', arg(1))); return td(FRESH) if st['alloc'] else 0
def create():
    pp = arg(1); a = q(pp); assert arg(0) == MGR and arg(3) == 0
    log(3, tdi(a), texi(arg(2)), key(arg(4)), lis(arg(5)), rd(a + 4, 4), rd(a + 0x18, 0x18))
    if st['swap'] is not None: w(pp, 'Q', td(st['swap']))
    return st['created']
def destroy():
    a = arg(0); log(4, tdi(a), bytes([arg(1)]))
    p, n = q(a + 0x188), q(a + 0x190)
    if p: w(p + 8, 'Q', n)
    if n: w(n, 'Q', p)
    w(a + 0x188, 'QQ', 0, 0); w(a + 0x18, 'Q', 0)
def two(k):
    def f(): assert arg(0) == MGR; log(k, tdi(arg(1)))
    return f
def user():
    log(8, bytes([(arg(0) - USERS) // 0x10]), texi(arg(1)), struct.pack('<Q', arg(2)))
def note(): log(9, text(q(arg(0))))
def put_text(b, s):
    s = s[:0xff]; uc.mem_write(q(b), s + b'\0')
def expand(f, args):
    r = cstr(f)
    for a in args:
        if b'%s' in r: r = r.replace(b'%s', cstr(a), 1)
    return r
def fmt0(): w(arg(0), 'QI', arg(0) + 0xc, 0x100); put_text(arg(0), expand(arg(2), [arg(3), arg(4)]))
def fmt(): put_text(arg(0), expand(arg(1), [arg(2), arg(3)]))
def load():
    hd, pth, a, e = arg(0), arg(1), arg(2), arg(3)
    # the options, which are the same at each load
    assert d(e) == 0xffffffff and rd(hd, 2) == b'\1\0' and rd(hd + 4, 0x24) == bytes(0x24) and d(pth + 8) == 0x100, rd(hd, 0x28).hex()
    assert rd(a + 8, 3) == b'\1\1\1'
    assert rd(a + 0x19, 9) == bytes([1, 1, 1, 0, 1, 0, 1, 1, 1]) and d(a + 0x24) == 0x1000, rd(a, 0x68).hex()
    assert cstr(q(a + 0x10)).endswith(b'TextureResourceMgr')
    log(10, text(q(pth)), rd(a + 0x18, 1))
    r = st['loads'].pop(0); st['now'] = r
    w(e, 'I', r[3])
    return RES if r[0] else 0
def cast(): assert arg(0) == RES; return RES + 0x100 if st['now'][1] else 0
def file_(): assert arg(0) == RES + 0x200; return RES + 0x300
def register():
    c = arg(0); assert q(c) == TMGR and q(c + 0x18) == st['req'](c)
    rq = q(c + 0x18)
    log(11, key(q(c + 8)), key(q(c + 0x10)), text(q(rq + 8)), rd(rq + 0x18, 1), struct.pack('<Q', q(rq + 0x20)),
        lis(q(rq + 0x10)), b'\xff' if arg(1) == 0 else bytes([arg(1) & 0xff]), u32(arg(2)))
    t, s = st['regs'].pop(0); uc.reg_write(UC_ARM64_REG_X1, s); return td(t) + 0x58 if t is not None else 0
def sleep():
    log(13, struct.pack('<Q', arg(0)))
    st['sleep'] -= 1
    if st['sleep'] <= 0:
        for i in range(8): w(td(i) + 2, 'B', rd(td(i) + 2, 1)[0] | 8)
def lockno(a): return bytes([a == MGR + 0x3d0])
HOOKS.update({K_CALL: call_retry, K_SET: lambda: st['set'], K_CAST: cast, K_USER: user,
              0x8051d820: alloc, 0x80798d00: create, 0x8079c220: destroy, 0x8079c110: two(5), 0x83537870: two(6),
              0x8079aa20: lambda: log(7, tdi(arg(0) - 0x18), bytes([arg(1) & 0xff])),
              0x811552e0: note, 0x807199d0: fmt0, 0x80062b70: fmt, 0x801b4260: load, 0x80792df0: file_, 0x83ad27c0: register,
              0x8080b4c0: lambda: log(12),
              0x83c61f90: lambda: (log(14), st['held'])[1], 0x83c61f40: lambda: log(15), 0x83c61f50: lambda: log(16),
              0x83c62460: lambda: (log(17, lockno(arg(0))), 0)[1], 0x83c62470: lambda: log(18, lockno(arg(0))),
              IS_LOCKED: lambda: (log(19, lockno(arg(0))), st['locked'])[1],
              0x83c61ca0: lambda: 1, 0x83c61cb0: lambda: None, 0x83c62ec0: lambda: FREQV,
              0x83c623e0: lambda: (log(20, struct.pack('<Q', arg(0))), arg(0))[1], 0x83c62de0: sleep})
ready(SPANS)
w(0x84ea17e8, 'Q', MGR)
w(VT, 'QQ', K_CALL, K_SET); w(UVT, 'Q', K_USER); w(RVT, 'Q', K_CAST)
w(RES, 'Q', RVT); w(RES + 0x108, 'Q', RES + 0x200); w(RES + 0x328, 'Q', RES + 0x400)
for i in range(4): w(USERS + 0x10 * i, 'Q', UVT)
crc = lambda s: zlib.crc32(s) & 0xffffffff if s else 0
def run(pc, *args):
    for i, v in enumerate(args): uc.reg_write(X[i], v & 0xffffffffffffffff)
    uc.reg_write(UC_ARM64_REG_SP, SP); uc.reg_write(UC_ARM64_REG_X30, STOP)
    try: uc.emu_start(pc, STOP, count=500000)
    except UcError:
        print('at', hex(uc.reg_read(UC_ARM64_REG_PC)), 'lr', hex(uc.reg_read(UC_ARM64_REG_X30)), file=sys.stderr); raise
    assert uc.reg_read(UC_ARM64_REG_PC) == STOP
    return uc.reg_read(X[0])
def mur(s):
    h = 0
    for i in range(0, len(s), 4):
        k = int.from_bytes(s[i:i + 4], 'little')
        k = k * 0xcc9e2d51 & 0xffffffff; k = (k << 15 | k >> 17) & 0xffffffff; k = k * 0x1b873593 & 0xffffffff
        h ^= k
        if len(s) - i >= 4: h = (h << 13 | h >> 19) & 0xffffffff; h = (h * 5 + 0xe6546b64) & 0xffffffff
    h ^= len(s); h ^= h >> 16; h = h * 0x85ebca6b & 0xffffffff; h ^= h >> 13; h = h * 0xc2b2ae35 & 0xffffffff
    return h ^ h >> 16
def build(nodes):
    root = 0
    for i, n in enumerate(nodes):
        N = NODES + 0x80 * i; w(N, 'QQ', 0, 0)
        if not root: root = N; continue
        cur = root
        while True:
            side = 0 if n[:2] < nodes[(cur - NODES) // 0x80][:2] else 8
            nx = q(cur + side)
            if not nx: w(cur + side, 'Q', N); break
            cur = nx
    return root
def links(a, names): return bytes([names[q(a)], names[q(a + 8)]])
def state():
    share, cache = {0: 255}, {0: 255, MGR + 0x20: 254}
    for i in range(8): share[td(i) + 0x188] = i; cache[td(i) + 0x48] = i
    r = links(MGR + 0x20, cache) + u32(d(MGR + 0x30))
    for i in range(8):
        T = td(i)
        r += rd(T, 3) + rd(T + 4, 4) + rd(T + 0x18, 0x18) + links(T + 0x48, cache) + links(T + 0x188, share) + u32(d(T + 0x40))
        a, prev, l = q(T + 0x38), T + 0x30, b''
        while a != T + 0x30: assert q(a) == prev; l += lis(a); prev = a; a = q(a + 8)
        assert q(T + 0x30) == prev
        r += l + b'\xff'
    return r

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 6000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    pick = rng.choice
    out.write(struct.pack('<I', n))
    st['req'] = lambda c: q(c + 0x18)
    for _ in range(n):
        calls.clear()
        blob = b''
        word = lambda: bytes(rng.randrange(97, 123) for _ in range(pick([0, 1, 2, 3, 4, 5, 6, 7, 8, 20, 29, 130])))
        name = pick([b'MaterialAlb', b'MaterialCmb', b'MaterialAlbX', b'Material', word(), word(), word()])
        if rng.random() < 0.03: name = b'n' * pick([240, 246, 247, 248, 249, 250, 251, 252, 300])
        target = pick([word(), word(), name, b''])
        # the names that have a texture: the asked one, its target, the dummy, others with their hashes
        pool = []
        def add(hh, s):
            if len(s) < 0x180 and (hh, s) not in [p[:2] for p in pool] and len(pool) < NTD: pool.append((hh, s))
        if rng.random() < 0.6: add(crc(name), name)
        if rng.random() < 0.6: add(crc(target), target)
        if rng.random() < 0.6: add(crc(b'DummyTextureForEvent'), b'DummyTextureForEvent')
        for _ in range(rng.randrange(0, 4)):
            t = word() or b'z'
            add(pick([crc(name), crc(target), crc(t), crc(name) ^ 1, crc(name) + 1 & 0xffffffff, crc(name) - 1 & 0xffffffff]), t if t not in (name, target) else t + b'q')
        rng.shuffle(pool)
        nt = len(pool)
        has = [rng.random() < 0.93 for _ in pool]
        root = build(pool)
        w(MGR, 'Q', root)
        ix = lambda a: 255 if not a else (a - NODES) // 0x80
        blob += struct.pack('<BB', nt, ix(root))
        for i, (hh, s) in enumerate(pool):
            N = NODES + 0x80 * i
            uc.mem_write(TEXT + 0x200 * i, s + b'\0')
            w(N + 0x18, 'IIQQ', hh, 0, TEXT + 0x200 * i, td(i) if has[i] else 0)
            blob += struct.pack('<IBBBH', hh, has[i], ix(q(N)), ix(q(N + 8)), len(s)) + s
        # the textures: references, cache, chains, listeners
        order = list(range(8)); rng.shuffle(order)
        w(MGR + 0x20, 'QQII', MGR + 0x20, MGR + 0x20, 0, 0x48)
        cached = []
        nl = 0
        for i in range(8):
            refs = 0 if i == FRESH else pick([0, 0, 0, 1, 2, 0xffff])
            flags = 0 if i == FRESH else pick([0xc, 0xc, 0xf, 0xb, 4, 7])
            mem = (pick([0, 0x1000 + i, rng.getrandbits(40)]), rng.getrandbits(64), rng.getrandbits(32), rng.getrandbits(32))
            u04, mips = rng.getrandbits(32), pick([0, 0, 5, 6, 7])
            T = td(i)
            uc.mem_write(T, bytes(0x210))
            w(T, 'HB', refs, flags); w(T + 4, 'I', u04); w(T + 0x18, 'QQII', *mem)
            w(T + 0x30, 'QQII', T + 0x30, T + 0x30, 0, 0)
            w(T + 0xc8, 'Q', MIPS + 0x10 * i); w(MIPS + 0x10 * i, 'Q', mips)
            c = i != FRESH and (refs == 0 if rng.random() < 0.9 else rng.getrandbits(1))
            if c: cached.append(i)
            ls = []
            for _ in range(pick([0, 0, 1, 3]) if i != FRESH else 0):
                ls.append((nl, rng.randrange(4), rng.getrandbits(64))); nl += 1
            for li, us, ar in ls:
                L = LIST + 0x40 * li; hd = T + 0x30; prev = q(hd)
                w(L, 'QQQQ', prev, hd, USERS + 0x10 * us, ar); w(prev + 8, 'Q', L); w(hd, 'Q', L); w(hd + 0x10, 'I', d(hd + 0x10) + 1)
            blob += struct.pack('<HBQQIIIQB', refs, flags, *mem, u04, mips, len(ls)) + b''.join(struct.pack('<BBQ', *l) for l in ls)
        rng.shuffle(cached)
        for i in cached:
            L, hd = td(i) + 0x48, MGR + 0x20; prev = q(hd)
            w(L, 'QQ', prev, hd); w(prev + 8, 'Q', L); w(hd, 'Q', L); w(hd + 0x10, 'I', d(hd + 0x10) + 1)
        blob += struct.pack('<B', len(cached)) + bytes(cached)
        chains = []
        left = [i for i in order if i != FRESH]
        while left:
            k = pick([1, 1, 1, 2, 3]); chains.append(left[:k]); left = left[k:]
        for ch in chains:
            for a, b in zip(ch, ch[1:]): w(td(a) + 0x190, 'Q', td(b) + 0x188); w(td(b) + 0x188, 'Q', td(a) + 0x188)
        blob += struct.pack('<B', len(chains)) + b''.join(bytes([len(c)]) + bytes(c) for c in chains)
        # the unify table
        unify, has_table, hashes = rng.getrandbits(1) | pick([0, 0, 2]), rng.random() < 0.85, pick([1, 2, 4, 8])
        entries = [(name, target)] if rng.random() < 0.6 else []
        for _ in range(rng.randrange(0, 5)): entries.append((pick([word(), name[:60]]), word()))
        entries = [(a[:0x180], b[:0xf0]) for a, b in entries]   # (a node's room)
        entries.sort(key=lambda e: mur(e[0]) & (hashes - 1))
        buckets = pick([hashes, hashes, 1])
        w(TABLE, 'I', buckets); w(TABLE + 8, 'Q', TABLE + 0x100); w(TABLE + 0x30, 'I', hashes)
        for b in range(8): w(TABLE + 0x100 + 8 * b, 'Q', 0)
        prev, seen = TABLE + 0x200, set(); w(prev, 'Q', 0)
        for i, (nm, tg) in enumerate(entries):
            N = NODES2 + 0x400 * i; b = mur(nm) & (hashes - 1)
            if b not in seen and b < buckets: seen.add(b); w(TABLE + 0x100 + 8 * b, 'Q', prev)
            w(prev, 'Q', N); w(N, 'QIIQQ', 0, mur(nm), 0, N + 0x40, N + 0x300); uc.mem_write(N + 0x40, nm + b'\0'); uc.mem_write(N + 0x300, tg + b'\0')
            prev = N
        blob += struct.pack('<BBBBB', unify, has_table, buckets, hashes, len(entries))
        for nm, tg in entries: blob += text(nm) + text(tg) + u32(mur(nm))
        w(TMGR + 0x2a9, 'B', unify); w(TMGR + 0x190, 'Q', TABLE if has_table else 0)
        dflt = pick([None, 0, 5, 6])
        w(TMGR + 0x218, 'Q', MIPS + 0x200 if dflt is not None else 0); w(MIPS + 0x270, 'Q', MIPS + 0x300); w(MIPS + 0x300, 'Q', dflt or 0)
        path, prefix = pick([b'Tex', b'a/b']), pick([b'', b'', b'pre'])
        uc.mem_write(PATH, path + b'\0' + b'\xff' * 0x20); w(TMGR + 0x10, 'QI', PATH, 0x10)
        blob += struct.pack('<bB', -1 if dflt is None else dflt, len(prefix)) + text(path)
        # the retry: the engine's, or another one
        other, st['set'], st['retry'] = rng.random() < 0.15, rng.getrandbits(1), (rng.randrange(7), rng.getrandbits(32))
        # (the engine's is called in place: 0x81154da0 / 0x831e0410 are the bound call's two functions)
        w(TMGR + 0x198, 'QQQQ', VT if other else RVT + 0x20, OWN, 0x831ded30, 0); w(RVT + 0x20, 'QQ', 0x81154da0, 0x831e0410)
        blob += struct.pack('<BBBI', other, st['set'], *st['retry'])
        # the heap
        blocks = [(pick([0xd15ab1ed, 0xd15ab1ed, 0, 0xd15ab1ee]), rng.randrange(1, 4)) for _ in range(rng.randrange(1, 8))]
        closed = rng.random() < 0.2
        if closed: blocks[-1] = (blocks[-1][0], 0)
        a = BLOCKS
        for s_, z in blocks: w(a, 'Ii', s_, z); a += 8 * z
        w(HEAP + 0x1ed0, 'Q', BLOCKS); w(HEAP + 0x1ee0, 'Q', 0 if closed else a); w(MGR + 0x40, 'Q', HEAP)
        blob += struct.pack('<BB', len(blocks), closed) + b''.join(struct.pack('<Ii', *b) for b in blocks)
        # the answers
        st['held'], st['locked'], st['sleep'], st['alloc'] = rng.getrandbits(1), rng.random() < 0.3, rng.randrange(1, 4), rng.random() < 0.8
        st['swap'], st['created'] = pick([None, None, None, rng.randrange(7)]), pick([1, 1, 1, 2, 0, -1, -2])
        loads = [(rng.random() < 0.8, rng.random() < 0.9, rng.randrange(0, 200), rng.getrandbits(32)) for _ in range(5)]
        regs = [(rng.randrange(7), pick([0, 1, 2])) if rng.random() < 0.2 else (None, pick([0, 1, 1, 1, 2, 2, 2, 2])) for _ in range(5)]
        st['loads'], st['regs'] = list(loads), list(regs)
        # (the first texture of the file: one value for the case)
        w(RES + 0x400, 'Q', loads[0][2])
        blob += struct.pack('<BBBBbi', st['held'], st['locked'], st['sleep'], st['alloc'], -1 if st['swap'] is None else st['swap'], st['created'])
        for r in loads: blob += struct.pack('<BBBI', r[0], r[1], loads[0][2], r[3])
        for t, s in regs: blob += struct.pack('<bI', -1 if t is None else t, s)
        # the call
        kind = pick([0, 0, 0, 1, 2, 2, 3])
        second, a40, owner, oflags = pick([0, 0, 0, 1, 1, 2]), rng.getrandbits(64), pick([0, 0x1234]), pick([0, 1, 6])
        flags, lst, hasres = rng.randrange(4), pick([None, 60]), rng.getrandbits(1)
        uc.mem_write(NAMES, name + b'\0'); uc.mem_write(NAMES + 0x200, prefix + b'\0')
        lp = LIST + 0x40 * 60 if lst else 0
        if lst: w(lp, 'QQQQ', 0, 0, USERS, 1)
        w(REQ, 'QQQB7xQQ', NAMES + 0x200, NAMES, lp, second, a40, owner); w(OWN + 0x210, 'Q', TMGR); w(OWN + 0x294, 'I', oflags)
        tkey = (crc(b'DummyTextureForEvent'), b'DummyTextureForEvent') if rng.random() < 0.5 else (crc(target), target)
        if tkey[1] == name: tkey = (crc(b'other'), b'other')
        # (a key of the caller's, in place of the text's own hash, at times)
        akey = pick([(crc(name), name)] * 3 + pool) if pool else (crc(name), name)
        if akey[1] == tkey[1]: akey = (crc(name + b'!'), name + b'!')
        for i, (hh, s) in enumerate((akey, tkey)): uc.mem_write(NAMES + 0x400 + 0x200 * i, s + b'\0'); w(KEYS + 0x20 * i, 'IIQ', hh, 0, NAMES + 0x400 + 0x200 * i)
        blob += struct.pack('<BBQQIBBB', kind, second, a40, owner, oflags, flags, lst is not None, hasres) + text(name) + text(prefix)
        for hh, s in (akey, tkey): blob += u32(hh) + text(s)
        w(0x84e415f8, 'Q', 0); w(q(0x84ca2d20), 'Q', FREQV)
        w(KEYS + 0x100, 'I', 0x7777)
        if kind == 0: r = run(0x805c5ca0, TMGR, REQ, flags)
        elif kind == 1: r = run(0x831ded30, OWN, REQ)
        elif kind == 2: r = run(0x807974f0, MGR, KEYS, KEYS + 0x20, lp, KEYS + 0x100 if hasres else 0)
        else: r = run(0x809ef1e0, MGR, KEYS, lp)
        rs = uc.reg_read(UC_ARM64_REG_X1) & 0xffffffff if kind < 2 else d(KEYS + 0x100)
        log_ = b''.join(calls)
        out.write(blob + texi(r) + struct.pack('<III', rs, d(OWN + 0x294), rd(PATH + 0xf, 1)[0]) + u32(len(log_)) + log_ + u32(len(s := state())) + s)
    coverage(SPANS)

main()
