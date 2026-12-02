# Runs the actor's file search (f_805d4140 and f_805d4680, over BYML or a list), the ActorInfo row search (f_800367b0 with
# f_805aeea0) and the record from the ActorParam file (f_83afa980) under unicorn on random data and writes the cases with the
# engine's results for host_libs.cpp. Stubs: the file loads f_801a9540 and f_80a77350 (logged), the path
# resolver, the physics path f_8071fa60, the objects' casts, the formats, memcpy, the row table's column read.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/actor_info_param/emu.py <cases.bin> [n] [seed]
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


import zlib
SPANS = [(0x805d4140, 0x805d43cc), (0x805d4680, 0x805d54ec), (0x800367b0, 0x80036920), (0x83afa980, 0x83afb288), (0x83afb290, 0x83afb360),
         (0x83afb400, 0x83afb460), (0x83afb460, 0x83afb500), (0x83afb500, 0x83afb5c0), (0x834b2520, 0x834b26fc), (0x808451a0, 0x80845328)]
TBL, BYML, LISTS, STRS, ROWT, ROWS, REC, PATHB, MGR, RES, PARAM, SET, NODES, LINKS, RESOLVER, GLB, NAMES = [OBJ + 0x4000 * i for i in range(17)]
K_CAST, K_EN, K_RES, K_ROW = [STUB + 0x10 * i for i in range(4)]
EMPTY = OBJ + 0xf0000
st = {}
def cstr(a):
    r = b''
    while (c := rd(a, 1)) != b'\0': r += c; a += 1
    return r
def text(s): return struct.pack('<H', len(s)) + s
def log(k, *p): calls.append(bytes([k]) + b''.join(p))
X8 = UC_ARM64_REG_X8
def load1():
    log(1, text(cstr(q(arg(1))))); assert cstr(q(arg(2))) == b'engine__actor__ActorParam'
    w(uc.reg_read(X8), 'Q', RES if st['res'] else 0)
def load2():
    log(2, text(cstr(q(arg(1))))); w(uc.reg_read(X8), 'Q', RES + 0x1000 if st['res2'] else 0)
def put(a, s): uc.mem_write(a, s + b'\0')
def resolve1(): put(q(arg(1)), b'v/' + cstr(q(arg(2)))[:80])
def fmt(): put(q(arg(0)), cstr(arg(1)).replace(b'%s', cstr(arg(2))))
def vsn():
    va = arg(3); s = cstr(arg(2)).replace(b'%s', cstr(q(q(va + 8) + struct.unpack('<i', rd(va + 24, 4))[0])))
    put(arg(0), s[:(arg(1) & 0xffffffff) - 1]); return len(s)
def cast():
    o = arg(0)
    return o if st['castable'].get(o, 1) else 0
def rowtext():
    w(uc.reg_read(X8), 'IIQ', 8, 0, q(arg(1)))
HOOKS.update({0x801a9540: load1, 0x80a77350: load2, 0x8071fa60: lambda: 0, 0x83c62c30: vsn, K_RES: resolve1, K_EN: lambda: st['enabled'], 0x80062b70: fmt,
              K_CAST: cast, 0x83c61ca0: lambda: 1, 0x83c61cb0: lambda: None,
              0x83c62370: lambda: (uc.mem_write(arg(0), rd(arg(1), arg(2))), arg(0))[1]})
ready(SPANS)
for g in (0x84ca2f80, 0x84cd9608): w(q(g), 'Q', 0)
w(q(0x84c9e618), 'Q', EMPTY); w(q(0x84c9dad0), 'B', 0)
w(q(0x84ca0448), 'Q', MGR); w(q(0x84ca0d18), 'Q', GLB); w(q(0x84ca2a18), 'Q', RESOLVER); w(RESOLVER, 'QQ', K_RES, K_EN)
w(ROWT, 'Q', ROWT + 0x1000); w(ROWT + 0x1060, 'Q', 0x83bbc390); w(ROWT + 0x1070, 'Q', 0x83bbc2d0); w(ROWT + 0x1078, 'Q', q(0x84cda3c8))
w(GLB + 0x40, 'Q', GLB + 0x100); w(GLB + 0x160, 'IIQQ', 2, 0, GLB + 0x200, GLB + 0x1000); w(GLB + 0x200, 'QQ', GLB + 0x240, GLB + 0x280)
put(GLB + 0x240, b'IsFarActor'); put(GLB + 0x280, b'UsePreActorRenderer')
VT = GLB + 0x800; w(VT, 'Q', K_CAST)
run_ = None
def run(pc, *args):
    for i, v in enumerate(args): uc.reg_write(X[i], v & 0xffffffffffffffff)
    uc.reg_write(UC_ARM64_REG_SP, SP); uc.reg_write(UC_ARM64_REG_X30, STOP)
    try: uc.emu_start(pc, STOP, count=500000)
    except UcError:
        print('at', hex(uc.reg_read(UC_ARM64_REG_PC)), 'lr', hex(uc.reg_read(UC_ARM64_REG_X30)), file=sys.stderr); raise
    assert uc.reg_read(UC_ARM64_REG_PC) == STOP
    return uc.reg_read(X[0])



call = run
call(0x83afb5c0)   # the default hash's static set-up
M = 0xc6a4a7935bd1e995
def mm(s):
    h = 0xa9f63e6017234875 ^ len(s) * M & (2**64 - 1); n = len(s) // 8 * 8
    for i in range(0, n, 8):
        k = int.from_bytes(s[i:i + 8], 'little') * M & (2**64 - 1); k ^= k >> 47; k = k * M & (2**64 - 1); h = (h ^ k) * M & (2**64 - 1)
    if len(s) % 8: h = (h ^ int.from_bytes(s[n:], 'little')) * M & (2**64 - 1)
    h ^= h >> 47; h = h * M & (2**64 - 1); return h ^ h >> 47
def byml(strings, big, kind, off_types, tab5, notab):
    e = '>' if big else '<'
    u24 = lambda v: v.to_bytes(3, 'big' if big else 'little')
    uniq = sorted(set(strings)) or [b'']
    blob, offs, base = b'', [], 4 + 4 * len(uniq) + 4
    for s in uniq: offs.append(len(blob)); blob += s + b'\0'
    if tab5: # offsets from a 64-bit base found through word 1
        tabl = bytes([0xc5]) + u24(len(uniq))
        # word 1 (entry 0) is the place of the base: entries are shifted so entry 0 is unused
        body = struct.pack(e + 'I', 0)
        words = [0] + offs
        pos_base = 4 + 4 * (len(words))
        pos_base = (pos_base + 7) // 8 * 8
        start = pos_base + 8
        words[0] = pos_base
        t = tabl + struct.pack(e + f'{len(words)}I', *words)
        t = t.ljust(pos_base, b'\0') + struct.pack('<Q', start) + blob
        index = {s: i + 1 for i, s in enumerate(uniq)}
    else:
        t = bytes([0xc2]) + u24(len(uniq)) + struct.pack(e + f'{len(offs)}I', *[o + 4 + 4 * len(offs) for o in offs]) + blob
        index = {s: i for i, s in enumerate(uniq)}
    t = t.ljust((len(t) + 7) // 8 * 8, b'\0')
    n = len(strings)
    vals = [index[s] for s in strings]
    types = [0xd1 if i in off_types else 0xa0 for i in range(n)]
    if kind == 0xc0: node = bytes([0xc0]) + u24(n) + bytes(types) + b'\0' * (-n % 4) + struct.pack(e + f'{n}I', *vals)
    elif kind == 0xc8: node = bytes([0xc8]) + u24(n) + bytes([0xa0, 0, 0, 0]) + struct.pack(e + f'{n}I', *vals)
    else:
        order = list(range(n))
        if kind == 0xc4: order = order[::-1]   # file order -> entry
        ent = [None] * n
        for i in range(n): ent[order[i]] = u24(0) + bytes([types[i]]) + struct.pack(e + 'I', vals[i])
        node = bytes([kind]) + u24(n) + b''.join(ent) + (bytes(order) if n < 0x100 else struct.pack(e + f'{n}H', *order) if kind == 0xc4 else b'')
    f = (b'BY' if big else b'YB') + struct.pack(e + 'H', 7) + struct.pack(e + 'III', 0, 0 if notab else 24, 0) + b'\0' * 8
    return f + t + node, 24 + len(t)

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 4000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    pick = rng.choice
    out.write(struct.pack('<I', n))
    word = lambda lo, hi: bytes(rng.randrange(97, 101) for _ in range(rng.randrange(lo, hi)))
    for _ in range(n):
        calls.clear()
        # the file search: the engine's own parts ("Work/Actor/", the name, "...gyml") or other cuts of the path
        nf = pick([0, 1, 1, 2, 3, 5, 9, 9, 40, 100]) if rng.random() < 0.97 else 90
        actor = pick([b'Actor/', b'Act']) + word(0, 6)
        full = lambda a: b'Work/' + a + b'.engine__actor__ActorParam.gyml'
        files = set()
        while len(files) < nf:
            a = actor if rng.random() < 0.3 / (1 + 0.2 * len(files)) else b'Actor/' + word(0, 6) + bytes(rng.randrange(97, 123) for _ in range(len(files) // 20))
            p = full(a)
            i, j = pick([(5 + len(a), 5 + len(a) + 1), (5, 5 + len(a)), (0, 3), (5 + 6, len(p)), (len(p), len(p))])
            files.add((p, (p[:i], p[i:j], p[j:])))
            if rng.random() < 0.05: files.add((p[:20], (p[:20], b'', b'')))
        files = sorted({p: (p, t) for p, t in files}.values()); nf = len(files)
        strings = [s for p, t in files for s in t]
        aslist, kind, big = rng.random() < 0.3, pick([0xc0, 0xc0, 0xc8, 0xc1, 0xc4, 0xd1]), rng.getrandbits(1)
        tab5, notab = rng.random() < 0.3, rng.random() < 0.06
        bad = {rng.randrange(len(strings))} if strings and rng.random() < 0.1 else set()
        data, node = byml(strings, big, kind if kind != 0xd1 else 0xc0, bad, tab5, notab)
        uc.mem_write(BYML, data.ljust(0x3f00, b'\0')[:0x3f00] if len(data) <= 0x3f00 else data)
        assert len(data) < 0x4000 * 2
        a = LISTS + 0x1000
        if aslist:
            s_ = STRS
            for i, (p, t) in enumerate(files):
                w(LISTS + 8 * i, 'Q', a)
                for k, x in enumerate(t): put(s_, x); w(a + 8 * k, 'Q', s_); s_ += len(x) + 1
                a += 0x20
            assert s_ < STRS + 0x4000
        uc.mem_write(TBL, b'\0' * 0x40); w(TBL, 'QIB', BYML, node, kind)
        w(TBL + 0x10, 'IIQ', nf if aslist else 0, 0, LISTS if aslist else 0)
        put(NAMES, actor); put(NAMES + 0x400, b'engine__actor__ActorParam')
        w(PATHB, 'QI', PATHB + 0x100, 0x100)
        call(0x805d4140, PATHB, NAMES, NAMES + 0x400)
        got = call(0x805d4680, TBL, PATHB) & 0xffffffff
        out.write(text(actor) + struct.pack('<BBHHI', aslist, kind, nf, len(data), node) + data)
        if aslist:
            for p, t in files: out.write(b''.join(text(x) for x in t))
        out.write(struct.pack('<I', got))
        # the rows
        nr = pick([0, 1, 2, 3, 8, 17])
        rn = sorted(word(0, 5) for _ in range(nr))
        key = pick(rn) if rn and rng.random() < 0.7 else word(0, 5)
        for i, s in enumerate(rn):
            put(NAMES + 0x1000 + 16 * i, s); w(ROWS + 8 * i, 'Q', ROWS + 0x400 + 0x100 * i); w(ROWS + 0x400 + 0x100 * i, 'Q', NAMES + 0x1000 + 16 * i)
        put(NAMES + 0x1800, key); w(NAMES + 0x1900, 'Q', NAMES + 0x1800)
        w(ROWT + 0x20, 'I', nr); w(ROWT + 0x38, 'IIQQI', nr, 0, ROWS, ROWT, 0)
        r = call(0x800367b0, ROWT, NAMES + 0x1900)
        ri = -1 if not r else (r - ROWS - 0x400) // 0x100
        out.write(struct.pack('<B', nr) + b''.join(text(s) for s in rn) + text(key) + struct.pack('<i', ri))
        # the record
        calls.clear()
        name = word(1, 63)
        st.update(res=rng.random() < 0.9, res2=rng.random() < 0.8, enabled=rng.getrandbits(1), bits=bytes(rng.getrandbits(8) for _ in range(4)))
        uc.mem_write(GLB + 0x1000, st['bits'])
        hasp, hasp2 = rng.random() < 0.9, rng.random() < 0.9
        uc.mem_write(RES, b'\0' * 0x2000)
        refs = [rng.randrange(2, 6), rng.randrange(2, 6)]
        w(RES + 0x164, 'I', refs[0]); w(RES + 0x1164, 'I', refs[1]); w(RES + 0x150, 'Q', PARAM if hasp else 0); w(RES + 0x1150, 'Q', SET if hasp2 else 0)
        st['castable'] = {}
        blob = struct.pack('<BBB', st['res'], st['res2'], st['enabled']) + st['bits'] + bytes([hasp, hasp2])
        # chains of up to three objects (param, setting), each with a link to the next that may be stale
        maps, np = [], 0
        for kind_, base in ((0, PARAM), (1, SET)):
            depth = rng.randrange(1, 4)
            blob += bytes([depth])
            for d in range(depth):
                o = base + 0x100 * d
                uc.mem_write(o, b'\0' * 0x100)
                w(o, 'Q', VT)
                hasparent, haslink, gen, lgen, cast_ = rng.random() < 0.9, rng.random() < 0.95, rng.randrange(2) if rng.random() < 0.2 else 0, 0, rng.random() < 0.9
                st['castable'][o] = cast_
                hasobj = d + 1 < depth
                L = LINKS + 0x40 * (3 * kind_ + d)
                w(L, 'QII', o + 0x100 if hasobj else 0, 0, gen)
                w(o + 0x10, 'QQI', hasparent, L if haslink else 0, lgen)
                blob += struct.pack('<BBBBB', hasparent, haslink, gen, hasobj, cast_)
                if kind_ == 0:
                    own = rng.getrandbits(1) | pick([0, 0, 2])
                    w(o + 0x82, 'B', own); blob += bytes([own])
                    nm = rng.randrange(1, 3); maps_at = o + 0x40
                    blob += bytes([nm])
                    for m in range(nm):
                        mp = o + 0x40 if m == 0 else NODES + 0x3800 + 0x40 * d
                        w(mp, 'QQ', 0, 0); w(mp + 0x30, 'Q', 0)
                        if m: w(o + 0x40 + 0x30, 'Q', mp)
                        ents = []
                        for nmx in (b'ActorNameRef', b'SystemSetting', b'Zz', b'Other', b'Abc'):
                            if rng.random() < 0.5: ents.append((mm(nmx), pick([b'', word(1, 9) + b'.x', b'a/' + word(1, 70) + b'.y', b'?Set/' + word(1, 9) + b'.gyml'])))
                        rng.shuffle(ents)
                        tree = []
                        for hh, v in ents:
                            N = NODES + 0x800 * d + 0x400 * m + 0x40 * len(tree)
                            V = STRS + 0x2000 + 0x600 * d + 0x300 * m + 0x60 * len(tree)
                            put(V, v); w(N, 'QQQQQQ', 0, 0, 0, hh, 0, V)
                            if tree:
                                cur = tree[0][0]
                                while True:
                                    side = 0 if hh < q(cur + 0x18) else 8
                                    if not q(cur + side): w(cur + side, 'Q', N); break
                                    cur = q(cur + side)
                            else: w(mp + 8, 'Q', N)
                            tree.append((N, hh))
                        idx = lambda a: 255 if not a else [x[0] for x in tree].index(a)
                        blob += bytes([len(tree)])
                        for (N, hh), (_, v) in zip(tree, ents): blob += struct.pack('<QBB', hh, idx(q(N)), idx(q(N + 8))) + text(v)
                else:
                    owns = [pick([0, 1, 1, 2]) for _ in range(3)]
                    sv = pick([b'', word(1, 12)])
                    v40, v44 = rng.randrange(-3, 900), rng.randrange(0, 300)
                    put(NAMES + 0x2000 + 0x40 * d, sv)
                    w(o + 0x38, 'Qii', NAMES + 0x2000 + 0x40 * d, v40, v44); w(o + 0x49, 'BB', owns[0], owns[1]); w(o + 0x4c, 'B', owns[2])
                    blob += struct.pack('<iiBBB', v40, v44, *owns) + text(sv)
        out.write(blob)
        uc.mem_write(REC, b'\xcd' * 0xd8); put(REC + 0x14, name)
        oldbc, index, old = rng.getrandbits(32), pick([-1, 7]), pick([b'', b'old'])
        w(REC + 0xbc, 'I', oldbc); w(REC + 0xd0, 'i', index); put(REC + 0x54, old); w(REC + 0xa0, 'QQ', NAMES + 0x3000, NAMES + 0x3000); put(NAMES + 0x3000, b'k')
        call(0x83afa980, REC)
        out.write(text(name) + struct.pack('<Ii', oldbc, index) + text(old))
        log_ = b''.join(calls)
        out.write(struct.pack('<HH', len(log_), refs[0] - struct.unpack('<I', rd(RES + 0x164, 4))[0] if st['res'] else 0) + log_)
        ra = [cstr(q(REC + o)) for o in (0xa0, 0xa8)]
        out.write(text(cstr(REC + 0x54)) + rd(REC + 0x94, 9) + rd(REC + 0xbc, 4) + text(ra[0]) + text(ra[1]))
    coverage(SPANS)

main()
