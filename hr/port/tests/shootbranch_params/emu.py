# Runs vegetation_shootbranch_params 0x80cabe50 (whole) under unicorn and writes the cases with the engine's results
# for host.cpp. The image's code runs for the function, f_80cb2320 and murmur3_32 (the node tree name's inline lookup
# in mgr+0x940 and the ShapeParamExtra probe in mgr+0xa60 run on maps built here); pacibsp / retab are patched to nop /
# ret, libc_memcpy is done in Python, the guards of the cast type statics are set (initialised). Stubs (Python, keyed
# by their argument): f_82c12dc0 / f_82c12e20 (the names), f_80cb3870 (the ShootLeaf list: a one-segment list whose
# +0x78 is the image's g_84cb4ec0 getter, element 0 at [+0x18]), f_8048f450 (the list count), vegetation_shootleaf_id_
# lookup (the case's value; its name argument checked), f_80cb21f0 (null or a word), f_81039000, f_82c106f0 /
# f_82c10750 (the extra's words), the cast vfunc 0 ([obj+8]: a parent node or null), the blocks' vfunc +0x28. The
# handles' counts start at 1 (no release), log 0, the LowTree pool null (no flush).
# Cases: counts 0 / small / past 0x80 (the 0x7f cut), negative and short array sizes, null handles and resources,
# parameter chains of 1..3 nodes with every walk exit (own bit, +0x10, +0x18, the +0xc / +0x20 match, null object,
# null cast), random bytes with NaN / inf / ±0 / denormal / out-of-range floats, names in and out of the map (empty,
# over 0xff bytes), extra keys hit / miss / zero / colliding with values out of range, leaf counts < 1, leaf ids
# negative / out of range, both stride columns, random LowTree member types.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/shootbranch_params/emu.py <cases.bin> [n] [seed]
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
img = bytearray(open(IMG, 'rb').read())
for lo, hi in ((0x80cabe50, 0x80cad9cc), (0x80cb2320, 0x80cb2554), (0x801939e0, 0x80193af8)):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w == 0xd503237f: struct.pack_into('<I', img, a - B, 0xd503201f)
        if w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
for g in (0x84e42220, 0x84e42278):   # the guards behind g_84ca3378 / g_84ca33a0
    img[g - B] = 1
G_4EC0 = struct.unpack_from('<Q', img, 0x84cb4ec0 - B)[0]
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
DAT, DSZ = 0x1000000, 0x800000
STK = 0x400000
uc.mem_map(DAT, DSZ)
uc.mem_map(STK, 0x10000)
SP = STK + 0xc000
STOP, STUB = 0x10000, 0x11000
uc.mem_map(STOP, 0x2000)
MEMCPY = 0x83c62370
F_NAME, F_LIST, F_COUNT, F_LEAF, F_TEXNAME, F_TEX, F_F, F_X0, F_X1 = (
    0x82c12dc0, 0x80cb3870, 0x8048f450, 0x80cb20c0, 0x82c12e20, 0x80cb21f0, 0x81039000, 0x82c106f0, 0x82c10750)
CAST, V28 = STUB, STUB + 0x10
NODE = 0x180
stubs = {}
stops = set()

def r64(a): return struct.unpack('<Q', uc.mem_read(a, 8))[0]

def hook(uc, addr, size, _):
    x0 = uc.reg_read(UC_ARM64_REG_X0)
    x1 = uc.reg_read(UC_ARM64_REG_X1)
    if addr == MEMCPY:
        n = uc.reg_read(UC_ARM64_REG_X2)
        if n: uc.mem_write(x0, bytes(uc.mem_read(x1, n)))
        r = x0
    elif addr in stubs:
        r = stubs[addr](x0, x1)
    elif addr in stops:
        uc.emu_stop()
        return
    else:
        return
    uc.reg_write(UC_ARM64_REG_X0, r)
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
for a in (MEMCPY,): pass
uc.hook_add(UC_HOOK_CODE, hook)

def run(start, regs, ends=()):
    global stops
    stops = set(ends)
    uc.reg_write(UC_ARM64_REG_SP, SP)
    uc.reg_write(UC_ARM64_REG_X30, STOP)
    for r, v in regs.items(): uc.reg_write(r, v)
    uc.ctl_flush_tb()   # (unicorn's translation-block cache has let runs go past their stop)
    uc.emu_start(start, STOP, count=20000000)
    assert uc.reg_read(UC_ARM64_REG_PC) == STOP, hex(uc.reg_read(UC_ARM64_REG_PC))

def murmur_stem(name):
    # the engine's own key for a name: f_80cb2320's stem, murmur3_32 (seed 0)
    s = DAT + 0x700000
    uc.mem_write(s, struct.pack('<QI', s + 0xc, 0x100) + name[:0xff].ljust(0x100, b'\0'))
    outs = s + 0x200
    uc.mem_write(outs, bytes(0x18))
    run(0x80cb2320, {UC_ARM64_REG_X0: s, UC_ARM64_REG_X1: outs, UC_ARM64_REG_X2: outs + 8, UC_ARM64_REG_X3: outs + 0x10})
    st = r64(outs + 8)
    run(0x801939e0, {UC_ARM64_REG_X0: st, UC_ARM64_REG_X1: 0})
    return uc.reg_read(UC_ARM64_REG_X0) & 0xffffffff

class Arena:
    def __init__(self, base): self.p = base
    def take(self, n, align=16):
        self.p = (self.p + align - 1) & ~(align - 1)
        a = self.p
        self.p += n
        return a

FLOATS = [0.0, -0.0, 1.0, -1.0, 0.5, 0.25, 0.7, 0.70000005, 0.69999994, 4.0, 3.99, 0.1, 255.0, 1e-40, -1e-40,
          float('inf'), float('-inf'), float('nan'), 1e30, -1e30, 0.0999, 0.1001, 0.004, 0.00392157]

def rfloat_bits(rng):
    c = rng.random()
    if c < 0.4: return struct.unpack('<I', struct.pack('<f', rng.choice(FLOATS)))[0]
    if c < 0.45: return rng.choice([0x7fc00000, 0xffc00000, 0x7f800001, 0x7fa00000, 0xff812345])
    if c < 0.8: return struct.unpack('<I', struct.pack('<f', rng.uniform(-0.5, 4.5)))[0]
    return rng.getrandbits(32)

FLOAT_FIELDS = (0x78, 0x7c, 0x80, 0x84, 0x88, 0x8c, 0x90, 0x94, 0x98, 0xa8, 0x111 & ~3)
OWN = (0xb7, 0xb8, 0xb9, 0xba, 0xbc, 0xbd, 0xbe, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xcb, 0xcd,
       0xce, 0x167)

def rpart(rng):
    return bytes(rng.choice(b'abcdeFGH_') for _ in range(rng.randrange(1, 10)))

def rname(rng, pool):
    c = rng.random()
    if c < 0.1: return b''
    if c < 0.6 and pool: return rng.choice(pool)
    if c < 0.7 and pool: return (b'Work/x/' * 50)[:rng.randrange(0xe0, 0x120)] + rng.choice(pool)
    return b'Work/Foliage/' + rpart(rng) + b'.game__foliage__ResShootBranch.bgyml'

def build_map(rng, keys, small=None):
    # an open-addressing map {slots, used, cap}: the keys inserted by the engine's probe, values random
    cap = rng.choice([0, len(keys) * 2, len(keys) * 2 + 1, max(1, len(keys)), rng.randrange(1, 40)])
    if cap < len(keys): cap = len(keys)
    slots = [[0, 0] for _ in range(cap)]
    used = 0
    for k in keys:
        if not cap or k == 0 or used >= cap: continue
        i = k % cap
        for _ in range(cap):
            if slots[i][0] in (0, k): break
            i = 0 if i + 1 >= cap else i + 1
        if slots[i][0] == 0:
            slots[i][0] = k
            used += 1
        if small is not None and rng.random() < 0.8:
            slots[i][1] = rng.randrange(-1, small + 2) & 0xffffffff
            continue
        slots[i][1] = rng.choice([rng.randrange(0, 0x90), -1, rng.randrange(-5, 5), rng.getrandbits(32) - (1 << 31)]) & 0xffffffff
    return cap, used, slots

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 500
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    names = [b'Work/Foliage/' + rpart(rng) + b'.game__foliage__NodeTree.bgyml' for _ in range(12)]
    keys_of = {nm: murmur_stem(nm) for nm in names}
    cov = {}
    for case in range(n):
        uc.mem_write(DAT, bytes(0x600000))
        ar = Arena(DAT)
        MGR = ar.take(0xc00)
        rec = []   # the case file's words
        def w(fmt, *v): rec.append(struct.pack('<' + fmt, *v))

        count = rng.choice([0, 1, 2, 3, 5, 8, rng.randrange(0, 0x20), 0x80, 0x81, 0x90, 0xffffffff])
        nb = rng.choice([count & 0xff, rng.randrange(-3, 0x20), 0x84, -1]) if count else rng.randrange(0, 3)
        nl = rng.choice([rng.randrange(0, 12), -2, 0])
        ne = rng.choice([rng.randrange(0, 10), -1, 0])
        n830 = rng.choice([0, 1, rng.randrange(0, 0x30), 0x90])
        lt_type = rng.randrange(0, 20)
        col3 = rng.random() < 0.5
        p_off = rng.randrange(0, 0x40) * 4
        l_off = rng.randrange(0, 0x40) * 4

        # parameter nodes
        nodes = []    # (addr, bytes, parent index)
        def node(depth):
            a = ar.take(NODE)
            idx = len(nodes)
            nodes.append(None)
            b = bytearray(rng.getrandbits(8) for _ in range(NODE))
            for o in OWN: b[o] = rng.choice([0, 1, 2, 3, 0xff, rng.getrandbits(8)])
            for o in FLOAT_FIELDS:
                if rng.random() < 0.9: struct.pack_into('<I', b, o, rfloat_bits(rng))
            for o in (0xac, 0xae, 0xaf, 0xb0, 0xb1, 0xb2, 0xb4, 0xb5, 0xb6, 0x111):
                b[o] = rng.choice([0, 1, 1, 2, 0x80, 0xff, rng.getrandbits(8)])
            parent = -1
            how = rng.choice(['live', 'live', 'live', 'f10', 'f18', 'c', 'obj', 'cast']) if depth < 2 else 'f10'
            if how == 'f10':
                struct.pack_into('<Q', b, 0x10, 0)
            else:
                struct.pack_into('<Q', b, 0x10, rng.choice([1, rng.getrandbits(64) | 1]))
                if how == 'f18':
                    struct.pack_into('<Q', b, 0x18, 0)
                else:
                    link = ar.take(0x10)
                    struct.pack_into('<Q', b, 0x18, link)
                    tag = rng.getrandbits(32)
                    struct.pack_into('<I', b, 0x20, tag)
                    obj = 0
                    if how != 'obj':
                        obj = ar.take(0x10)
                        vt = ar.take(8)
                        uc.mem_write(vt, struct.pack('<Q', CAST))
                        par = 0
                        if how != 'cast':
                            parent = node(depth + 1)
                            par = nodes[parent][0]
                        uc.mem_write(obj, struct.pack('<QQ', vt, par))
                    uc.mem_write(link, struct.pack('<QII', obj, rng.getrandbits(32), tag ^ 1 if how == 'c' else tag))   # [link+0xc] vs [node+0x20]
                    if how == 'c': parent = -1
            uc.mem_write(a, bytes(b))
            nodes[idx] = (a, bytes(b), parent)
            cov[how] = cov.get(how, 0) + 1
            return idx

        # ShootBranch handles
        branches = []
        by_res, by_list, by_leafname, by_texname, by_extra = {}, {}, {}, {}, {}
        handles = []
        for i in range(max(0, nb)):
            kind = rng.choice([0, 1, 2, 2, 2, 2, 2])
            h = 0
            ni = -1
            if kind:
                h = ar.take(0x170)
                res = 0
                if kind == 2:
                    ni = node(0)
                    res = nodes[ni][0]
                uc.mem_write(h + 0x150, struct.pack('<Q', res))
                uc.mem_write(h + 0x164, struct.pack('<I', 1))
            handles.append(h)
            name = rname(rng, names)
            lcount = rng.choice([0, 1, 1, 1, 2, -1, 5])
            llook = rng.choice([rng.randrange(-2, 14), -1, 0x7fffffff, -0x80000000])
            texnull = rng.random() < 0.2
            tex = rng.getrandbits(32)
            ff = rfloat_bits(rng)
            br = dict(kind=kind, ni=ni, name=name, lcount=lcount, llook=llook, texnull=texnull, tex=tex, ff=ff)
            if kind == 2:
                res = nodes[ni][0]
                s = ar.take(len(name) + 1)
                uc.mem_write(s, name + b'\0')
                np_ = ar.take(8)
                uc.mem_write(np_, struct.pack('<Q', s))
                lst = ar.take(0x20)
                vt = ar.take(0x80)
                uc.mem_write(vt + 0x78, struct.pack('<Q', G_4EC0))
                el = ar.take(8)
                lname = ar.take(8)
                uc.mem_write(el, struct.pack('<Q', lname))
                uc.mem_write(lst, struct.pack('<QQQQ', vt, 0, 0, el))
                tn = ar.take(8)
                tstr = ar.take(8)
                uc.mem_write(tstr, b'tex\0')
                uc.mem_write(tn, struct.pack('<Q', tstr))
                tw = ar.take(4)
                uc.mem_write(tw, struct.pack('<I', tex))
                fw = ar.take(4)
                uc.mem_write(fw, struct.pack('<I', ff))
                br.update(res=res, np=np_, lst=lst, lname=lname, tn=tn, tw=tw, fw=fw)
                by_res[res] = br
                by_list[lst] = br
                by_leafname[lname] = br
                by_texname[tstr] = br
            branches.append(br)
        arr = ar.take(8 * max(1, len(handles)))
        uc.mem_write(arr, b''.join(struct.pack('<Q', h) for h in handles))

        # the node tree map mgr+0x940
        cap, used, slots = build_map(rng, [keys_of[nm] for nm in names if rng.random() < 0.8] +
                                     [rng.getrandbits(32) for _ in range(rng.randrange(0, 4))])
        m940 = ar.take(8 * max(1, cap))
        uc.mem_write(m940, b''.join(struct.pack('<II', *s) for s in slots))
        uc.mem_write(MGR + 0x940, struct.pack('<QII', m940, used, cap))
        w('III', cap, used, 0)
        rec.append(b''.join(struct.pack('<II', *s) for s in slots))

        # the ShapeParamExtra keys, map and handles
        ekeys = [rng.choice([0, rng.getrandbits(32), rng.getrandbits(32), rng.randrange(1, 50)]) for _ in range(max(1, n830))]
        kk = ar.take(4 * len(ekeys))
        uc.mem_write(kk, b''.join(struct.pack('<I', k) for k in ekeys))
        uc.mem_write(MGR + 0x830, struct.pack('<IIQ', n830, 0, kk))
        ecap, eused, eslots = build_map(rng, [k for k in ekeys if rng.random() < 0.8], max(0, ne))
        ma60 = ar.take(8 * max(1, ecap))
        uc.mem_write(ma60, b''.join(struct.pack('<II', *s) for s in eslots))
        uc.mem_write(MGR + 0xa60, struct.pack('<QII', ma60, eused, ecap))
        extras = []
        ehandles = []
        for j in range(max(0, ne)):
            kind = rng.choice([0, 1, 2, 2, 2])
            ws = [rfloat_bits(rng) for _ in range(4)]
            h = 0
            if kind:
                h = ar.take(0x170)
                r = 0
                if kind == 2:
                    r = ar.take(0x20)
                    w0 = ar.take(4)
                    w3 = ar.take(12)
                    uc.mem_write(w0, struct.pack('<I', ws[0]))
                    uc.mem_write(w3, struct.pack('<III', *ws[1:]))
                    by_extra[r] = (w0, w3)
                uc.mem_write(h + 0x150, struct.pack('<Q', r))
                uc.mem_write(h + 0x164, struct.pack('<I', 1))
            ehandles.append(h)
            extras.append((kind, ws))
        ea = ar.take(8 * max(1, ne))
        uc.mem_write(ea, b''.join(struct.pack('<Q', h) for h in ehandles))
        uc.mem_write(MGR + 0xa80, struct.pack('<iIQ', ne, 0, ea))

        # ShootLeaf handles
        leaves = []
        lh = []
        for j in range(max(0, nl)):
            kind = rng.choice([0, 1, 2, 2, 2])
            h = 0
            ni = -1
            if kind:
                h = ar.take(0x170)
                res = 0
                if kind == 2:
                    ni = node(0)
                    res = nodes[ni][0]
                uc.mem_write(h + 0x150, struct.pack('<Q', res))
                uc.mem_write(h + 0x164, struct.pack('<I', 1))
            lh.append(h)
            leaves.append((kind, ni))
        la = ar.take(8 * max(1, nl))
        uc.mem_write(la, b''.join(struct.pack('<Q', h) for h in lh))
        uc.mem_write(MGR + 0x8a0, struct.pack('<iIQ', nl, 0, la))

        # the blocks
        vtb = ar.take(0x30)
        uc.mem_write(vtb + 0x28, struct.pack('<Q', V28))
        pdata = ar.take(0x2000)
        pinit = bytes(rng.getrandbits(8) for _ in range(0x2000))
        uc.mem_write(pdata, pinit)
        pmem = ar.take(12)
        uc.mem_write(pmem, struct.pack('<IIHBB', rng.getrandbits(32), p_off, 0, rng.randrange(0, 20), 0))
        pmt = ar.take(8)
        uc.mem_write(pmt, struct.pack('<Q', pmem))
        uc.mem_write(MGR + 0xa8, struct.pack('<QQQQ', vtb, 0, pmt, pdata))
        ldata = ar.take(0x2400)
        linit = bytes(rng.getrandbits(8) for _ in range(0x2400))
        uc.mem_write(ldata, linit)
        lmem = ar.take(12)
        uc.mem_write(lmem, struct.pack('<IIHBB', rng.getrandbits(32), l_off, 0, lt_type, 0))
        lmt = ar.take(8)
        uc.mem_write(lmt, struct.pack('<Q', lmem))
        uc.mem_write(MGR + 0x610, struct.pack('<QQQQ', vtb, 0, lmt, ldata))
        uc.mem_write(MGR + 0x65b, bytes([(8 if col3 else 0) | (rng.getrandbits(8) & ~8)]))
        uc.mem_write(MGR + 0x640, struct.pack('<Q', 0))
        uc.mem_write(MGR + 0x828, struct.pack('<I', count))
        uc.mem_write(MGR + 0x840, struct.pack('<iIQ', nb, 0, arr))

        def s_name(x0, x1): return by_res[x0]['np']
        def s_list(x0, x1): return by_res[x0]['lst']
        def s_count(x0, x1): return by_list[x0]['lcount'] & 0xffffffffffffffff
        def s_leaf(x0, x1):
            assert x0 == MGR + 0x880
            return by_leafname[x1]['llook'] & 0xffffffff
        def s_texname(x0, x1): return by_res[x0]['tn']
        def s_tex(x0, x1):
            assert x0 == MGR + 0x6a0
            b = by_texname[x1]
            return 0 if b['texnull'] else b['tw']
        def s_f(x0, x1): return by_res[x0]['fw']
        def s_x0(x0, x1): return by_extra[x0][0]
        def s_x1(x0, x1): return by_extra[x0][1]
        def s_cast(x0, x1): return r64(x0 + 8)
        def s_v28(x0, x1):
            assert x0 in (MGR + 0xa8, MGR + 0x610)
            return rng.choice([1, 0x100, 0x40])
        stubs.clear()
        stubs.update({F_NAME: s_name, F_LIST: s_list, F_COUNT: s_count, F_LEAF: s_leaf, F_TEXNAME: s_texname,
                      F_TEX: s_tex, F_F: s_f, F_X0: s_x0, F_X1: s_x1, CAST: s_cast, V28: s_v28})
        run(0x80cabe50, {UC_ARM64_REG_X0: MGR, UC_ARM64_REG_X1: 0})
        pres = bytes(uc.mem_read(pdata, 0x2000))
        lres = bytes(uc.mem_read(ldata, 0x2400))

        # the case file
        # the header first, then the node tree map (appended above), the rest in order
        rec.insert(0, struct.pack('<Iiiiiiiiii', count, nb, nl, ne, n830, lt_type, int(col3), p_off, l_off, 0))
        w('I', len(nodes))
        for a, b, p in nodes: rec.append(b); w('i', p)
        w('III', ecap, eused, 0)
        rec.append(b''.join(struct.pack('<II', *s) for s in eslots))
        rec.append(b''.join(struct.pack('<I', k) for k in ekeys))
        for br in branches:
            w('IiH', br['kind'], br['ni'], len(br['name']))
            rec.append(br['name'])
            w('iiIII', br['lcount'], br['llook'], int(br['texnull']), br['tex'], br['ff'])
        for kind, ws in extras: w('IIIII', kind, *ws)
        for kind, ni in leaves: w('Ii', kind, ni)
        rec += [pinit, linit, pres, lres]
        out.write(b''.join(rec))
    print(cov, file=sys.stderr)

main()
