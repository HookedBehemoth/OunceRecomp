# Runs the engine's particle draw-order sort vfx_particle_sort_runs 0x81291800 (with its std::sort instances
# f_81292180 (sort kind 1), f_81293b80 (kind 2), f_81294aa0 (kind 3) and their helpers) under unicorn on random / edge
# inputs and writes the cases with the engine's results for host_libs.cpp (libs' ParticleRenderer::SortParticles).
# The image's code runs with pacibsp / retab patched to nop / ret. Two calls are logging stubs: the per-particle matrix
# f_81291390 (returns the case's next matrix in q0..q3; libs declares it as ParticleRenderer::CalcParticleMatrix) and
# the system's sort callback (System +0x938, kind 4). The emitter getters f_805eaba0 / f_805eabb0 / f_805e9f50 /
# f_8003d220 and f_812ae180 run from the image.
# Keys: random, small integers (ties), pools, near-tie chains (within the 1e-6 tolerance: the comparators of kinds 1
# and 3 are then not strict weak orders), sorted / reversed / sawtooth / organ-pipe runs, McIlroy's adversary (through
# a Python copy of the sort, to spend the depth limit and reach the heap sort), and specials (NaN, inf, zeros,
# denormals: class 2), shuffled chunks of an ascending run (already partitioned ranges for the bounded insertion
# sort). Kind 2 takes its keys either straight from the position (identity matrix, the view's z row
# picking x, w = 1: exact), from small-integer matrices / positions / view columns (exact: every product and sum is
# exact, so the engine's fused multiply-adds round as the host's separate ones) or from random floats (class 1: the
# keys may differ in the last bits and two keys a few ulps apart may then swap).
# Usage (repository root):
#   work/venv/bin/python -I hr/port/tests/vfx_particle_sort/emu.py <cases.bin> [n] [seed]
# File: u32 case count; per case: u32 chunk count, chunks (u64 address, u32 length, bytes) of the data region (zero
# elsewhere), u64 params[4] (renderer, runs, out count, render info), u32 class, u32 kind, u32 return word count,
# words (16 per matrix call), u32 log length, log, u64 top, u32 out length, out (the data region DATA..top after the
# call). Log entry: u32 id, u32 value count, u64 values, u32 block length, block.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
SORT_RUNS = 0x81291800
img = bytearray(open(IMG, 'rb').read())
COVER = [(0x81291800, 0x81291874), (0x81291878, 0x812918b8), (0x812918c0, 0x81291a28), (0x81291a2c, 0x81291ad8),
          (0x81291ae0, 0x81291b24),
          (0x81291b28, 0x81291de4),
          (0x81292180, 0x812921dc),
          (0x812921e0, 0x81292898),
          (0x812928a0, 0x81292b10),
          (0x81292b20, 0x81292de4),
          (0x81292dfc, 0x81292e30),
          (0x81292e40, 0x812930d0),
          (0x812930e0, 0x81293154),
          (0x81293160, 0x81293170),
          (0x81293180, 0x812932b8),
          (0x812932c0, 0x812933ac),
          (0x812933b0, 0x812935e8),
          (0x81293600, 0x81293a78),
          (0x81293a80, 0x81293a98),
          (0x81293aa0, 0x81293b74),
          (0x81293b80, 0x81293bd4),
          (0x81293be0, 0x81293f54),
          (0x81293f60, 0x81294140),
          (0x81294158, 0x812941f8),
          (0x81294200, 0x812942f0),
          (0x81294300, 0x8129477c),
          (0x81294780, 0x81294afc),
          (0x81294b00, 0x812951b8),
          (0x812951c0, 0x81295430),
          (0x81295440, 0x81295704),
          (0x8129571c, 0x81295750),
          (0x81295760, 0x812959f0),
          (0x81295a00, 0x81295a74),
          (0x81295a80, 0x81295a90),
          (0x81295aa0, 0x81295bd8),
          (0x81295be0, 0x81295ccc),
          (0x81295cd0, 0x81295f08),
          (0x81295f20, 0x81296398),
          (0x812963a0, 0x812963b8),
          (0x812963c0, 0x81296494)]
for lo, hi in ((0x81291800, 0x81291e00), (0x81292180, 0x812964a0)):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)   # pacibsp / autibsp
        if w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)                  # retab -> ret
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
DATA, DSIZE = 0x10000000, 0x400000          # host_libs.cpp maps the same addresses
STUBS = 0x30000000                          # stub k at STUBS + 16k (a ret); its log id is k
STK, STOP = 0x20000000, 0x20100000
uc.mem_map(DATA, DSIZE)
uc.mem_map(STUBS, 0x10000)
uc.mem_write(STUBS, struct.pack('<I', 0xd65f03c0) * 0x4000)
uc.mem_map(STK, 0x100000)
uc.mem_map(STOP, 0x1000)
SP = STK + 0x80000
ID_MATRIX, ID_CALLBACK = 0x100, 0x200
MATRIX_FN = 0x81291390
def stub(k): return STUBS + 16 * k

SPECIAL = [0x7fc00000, 0xffc00000, 0x7f800001, 0x7fa00000, 0x7f800000, 0xff800000, 0, 0x80000000, 1, 0x80000001,
           0x007fffff, 0x00800000, 0x7f7fffff, 0xff7fffff]
def fbits(x): return struct.unpack('<I', struct.pack('<f', x))[0]
def f32(x): return struct.unpack('<f', struct.pack('<f', x))[0]

# ---- a Python copy of the engine's std::sort (libs/include/nn/util/util_Sort.h), for McIlroy's adversary ----

def py_sort(a, less):
    n = len(a)
    if n == 0: return
    def swap(i, j): a[i], a[j] = a[j], a[i]
    def sort3(x, y, z):
        if not less(a[y], a[x]):
            if not less(a[z], a[y]): return
            swap(y, z)
            if less(a[y], a[x]): swap(x, y)
            return
        if less(a[z], a[y]): swap(x, z); return
        swap(x, y)
        if less(a[z], a[y]): swap(y, z)
    def sort4(x1, x2, x3, x4):
        sort3(x1, x2, x3)
        if less(a[x4], a[x3]):
            swap(x3, x4)
            if less(a[x3], a[x2]):
                swap(x2, x3)
                if less(a[x2], a[x1]): swap(x1, x2)
    def sort5(x1, x2, x3, x4, x5):
        sort4(x1, x2, x3, x4)
        if less(a[x5], a[x4]):
            swap(x4, x5)
            if less(a[x4], a[x3]):
                swap(x3, x4)
                if less(a[x3], a[x2]):
                    swap(x2, x3)
                    if less(a[x2], a[x1]): swap(x1, x2)
    def ins(first, last, guarded):
        if first == last: return
        for i in range(first + 1, last):
            j = i - 1
            if less(a[i], a[j]):
                t = a[i]; k = j; j = i
                while True:
                    a[j] = a[k]; j = k
                    if guarded and j == first: break
                    k -= 1
                    if not less(t, a[k]): break
                a[j] = t
    def ins_incomplete(first, last):
        ln = last - first
        if ln < 2: return True
        if ln == 2:
            if less(a[last - 1], a[first]): swap(first, last - 1)
            return True
        if ln == 3: sort3(first, first + 1, last - 1); return True
        if ln == 4: sort4(first, first + 1, first + 2, last - 1); return True
        if ln == 5: sort5(first, first + 1, first + 2, first + 3, last - 1); return True
        j = first + 2
        sort3(first, first + 1, j)
        moves = 0
        i = j + 1
        while i != last:
            if less(a[i], a[j]):
                t = a[i]; k = j; j = i
                while True:
                    a[j] = a[k]; j = k
                    if j == first: break
                    k -= 1
                    if not less(t, a[k]): break
                a[j] = t
                moves += 1
                if moves == 8: return i + 1 == last
            j = i
            i += 1
        return True
    def part_left(first, last):
        begin = first; pivot = a[first]
        if less(pivot, a[last - 1]):
            first += 1
            while not less(pivot, a[first]): first += 1
        else:
            first += 1
            while first < last and not less(pivot, a[first]): first += 1
        if first < last:
            last -= 1
            while less(pivot, a[last]): last -= 1
        while first < last:
            swap(first, last)
            first += 1
            while not less(pivot, a[first]): first += 1
            last -= 1
            while less(pivot, a[last]): last -= 1
        p = first - 1
        if begin != p: a[begin] = a[p]
        a[p] = pivot
        return first
    def part_right(first, last):
        begin = first; pivot = a[first]
        first += 1
        while less(a[first], pivot): first += 1
        if begin == first - 1:
            while first < last:
                last -= 1
                if less(a[last], pivot): break
        else:
            last -= 1
            while not less(a[last], pivot): last -= 1
        done = first >= last
        while first < last:
            swap(first, last)
            first += 1
            while less(a[first], pivot): first += 1
            last -= 1
            while not less(a[last], pivot): last -= 1
        p = first - 1
        if begin != p: a[begin] = a[p]
        a[p] = pivot
        return p, done
    def heap(first, last):
        ln = last - first
        def sift_down(length, start):
            child = start - first
            if length < 2 or (length - 2) // 2 < child: return
            child = 2 * child + 1
            ci = first + child
            if child + 1 < length and less(a[ci], a[ci + 1]): ci += 1; child += 1
            if less(a[ci], a[start]): return
            top = a[start]
            while True:
                a[start] = a[ci]; start = ci
                if (length - 2) // 2 < child: break
                child = 2 * child + 1
                ci = first + child
                if child + 1 < length and less(a[ci], a[ci + 1]): ci += 1; child += 1
                if less(a[ci], top): break
            a[start] = top
        for s in range((ln - 2) // 2, -1, -1): sift_down(ln, first + s)
        m = ln
        while m > 1:
            top = a[first]
            hole = first; ci = first; child = 0
            while True:
                ci += child + 1
                child = 2 * child + 1
                if child + 1 < m and less(a[ci], a[ci + 1]): ci += 1; child += 1
                a[hole] = a[ci]; hole = ci
                if child > (m - 2) // 2: break
            back = last - 1
            if hole == back: a[hole] = top
            else:
                a[hole] = a[back]; hole += 1; a[back] = top
                length = hole - first
                if length > 1:
                    length = (length - 2) // 2
                    p = first + length
                    l2 = hole - 1
                    if less(a[p], a[l2]):
                        t = a[l2]
                        while True:
                            a[l2] = a[p]; l2 = p
                            if length == 0: break
                            length = (length - 1) // 2
                            p = first + length
                            if not less(a[p], t): break
                        a[l2] = t
            last -= 1; m -= 1
    def intro(first, last, depth, leftmost):
        while True:
            ln = last - first
            if ln < 2: return
            if ln == 2:
                if less(a[last - 1], a[first]): swap(first, last - 1)
                return
            if ln == 3: sort3(first, first + 1, last - 1); return
            if ln == 4: sort4(first, first + 1, first + 2, last - 1); return
            if ln == 5: sort5(first, first + 1, first + 2, first + 3, last - 1); return
            if ln < 24: ins(first, last, leftmost); return
            if depth == 0: heap(first, last); return
            depth -= 1
            half = ln // 2
            if ln > 128:
                sort3(first, first + half, last - 1)
                sort3(first + 1, first + half - 1, last - 2)
                sort3(first + 2, first + half + 1, last - 3)
                sort3(first + half - 1, first + half, first + half + 1)
                swap(first, first + half)
            else:
                sort3(first + half, first, last - 1)
            if not leftmost and not less(a[first - 1], a[first]):
                first = part_left(first, last)
                continue
            p, done = part_right(first, last)
            if done:
                ls = ins_incomplete(first, p)
                if ins_incomplete(p + 1, last):
                    if ls: return
                    last = p
                    continue
                if ls:
                    first = p + 1
                    continue
            intro(first, p, depth, leftmost)
            leftmost = False
            first = p + 1
    intro(0, n, 2 * (n.bit_length() - 1), True)

def adversary(n):
    """McIlroy's killer input for the sort above: distinct ranks 0..n-1 that make it pick bad pivots"""
    gas = n
    val = [gas] * n
    st = {'solid': 0, 'cand': 0}
    def freeze(x):
        val[x] = st['solid']; st['solid'] += 1
    def less(x, y):
        if val[x] == gas and val[y] == gas:
            freeze(x if x == st['cand'] else y)
        if val[x] == gas: st['cand'] = x
        elif val[y] == gas: st['cand'] = y
        return val[x] < val[y]
    py_sort(list(range(n)), less)
    for i in range(n):
        if val[i] == gas: freeze(i)
    return val

# ---- unicorn plumbing ----

class Mem:
    """The data region: a bump allocator; every chunk goes to unicorn and into the case."""
    def __init__(self):
        self.chunks, self.top = [], DATA
    def alloc(self, n, align=16):
        self.top = (self.top + align - 1) & ~(align - 1)
        a = self.top
        self.top += n
        assert self.top <= DATA + DSIZE
        return a
    def put(self, a, b):
        b = bytes(b)
        uc.mem_write(a, b)
        self.chunks.append((a, b))
    def new(self, b, align=16):
        a = self.alloc(len(b), align)
        self.put(a, b)
        return a

class Case:
    rng = None
    matrix = None
    rets, log = [], []

XR = [UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2, UC_ARM64_REG_X3]
QR = [UC_ARM64_REG_Q0, UC_ARM64_REG_Q1, UC_ARM64_REG_Q2, UC_ARM64_REG_Q3]
def x(r): return uc.reg_read(r)
def rd(a, n): return bytes(uc.mem_read(a, n))
def q(a): return struct.unpack('<Q', rd(a, 8))[0]

def on_matrix():
    Case.log.append((ID_MATRIX, [x(XR[0]), x(XR[1]), x(XR[2]) & 0xffffffff], b''))
    words = Case.matrix(Case.rng)
    Case.rets += words
    for c in range(4):
        v = 0
        for k in range(4): v |= words[4 * c + k] << (32 * k)
        uc.reg_write(QR[c], v)

def on_callback():
    x0, x1, x2 = x(XR[0]), x(XR[1]), x(XR[2])
    args = rd(x2, 0x20)
    emitter, acc, view, camera = struct.unpack('<4Q', args)
    blk = bytearray(rd(acc, 0x30))
    blk[4:8] = b'\0\0\0\0'          # the accessor's +0x04: never stored (vfx_particle_sort_runs sp+0x94): undefined
    Case.log.append((ID_CALLBACK, [x0, x1, struct.unpack('<I', rd(x1, 4))[0], emitter, int(acc != 0), view, camera],
                     bytes(blk)))

covered = set()
def hooks():
    def on_image(uc, a, sz, ud):
        on_matrix()
        uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
    def on_stubs(uc, a, sz, ud):
        k = (a - STUBS) // 16
        assert k == ID_CALLBACK, hex(a)
        on_callback()
        uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
    def on_block(uc, a, sz, ud):
        covered.add((a, sz))
    uc.hook_add(UC_HOOK_CODE, on_image, begin=MATRIX_FN, end=MATRIX_FN)
    uc.hook_add(UC_HOOK_CODE, on_stubs, begin=STUBS, end=STUBS + 0xffff)
    uc.hook_add(UC_HOOK_BLOCK, on_block, begin=0x81291800, end=0x812964a0)

def run(pc, regs):
    for i, v in enumerate(regs): uc.reg_write(XR[i], v)
    uc.reg_write(UC_ARM64_REG_SP, SP)
    uc.mem_write(SP - 0x4000, bytes([0xa5]) * 0x4000)
    uc.reg_write(UC_ARM64_REG_X30, STOP)
    uc.ctl_flush_tb()
    uc.emu_start(pc, STOP, count=200000000)
    assert uc.reg_read(UC_ARM64_REG_PC) == STOP, hex(uc.reg_read(UC_ARM64_REG_PC))

# ---- the keys ----

def keys_for(rng, n, mode, desc=False):
    """n key bit patterns in entry order (newest particle first); the mode's class: 0 plain, 2 specials"""
    if mode == 'random': return [fbits(rng.uniform(-1000, 1000)) for _ in range(n)]
    if mode == 'ints':
        k = rng.choice([1, 2, 3, 10, 100])
        return [fbits(float(rng.randint(-k, k))) for _ in range(n)]
    if mode == 'pool':
        pool = [fbits(rng.uniform(-50, 50)) for _ in range(rng.randint(1, 8))]
        return [rng.choice(pool) for _ in range(n)]
    if mode == 'near':
        # chains of keys a few 1e-7 apart: within the 1e-6 tolerance of their neighbours, not of the chain's ends
        base = rng.uniform(-2, 2)
        out, v = [], base
        for _ in range(n):
            if rng.random() < 0.1: v = rng.uniform(-2, 2)
            v += rng.choice([-1, 1]) * rng.choice([0, 1e-7, 2e-7, 3e-7, 5e-7, 9e-7, 1e-6, 1.1e-6])
            out.append(fbits(v))
        return out
    if mode in ('sorted', 'reverse', 'saw', 'organ', 'mostly'):
        v = [float(i) * rng.choice([1.0, 0.5, 1e-7, 3.0]) for i in range(n)]
        if mode == 'reverse': v.reverse()
        if mode == 'saw':
            m = rng.randint(2, 40)
            v = [float(i % m) for i in range(n)]
        if mode == 'organ': v = [float(min(i, n - 1 - i)) for i in range(n)]
        if mode == 'mostly':
            for _ in range(rng.randint(1, 4)):
                if n > 1:
                    i, j = rng.randrange(n), rng.randrange(n)
                    v[i], v[j] = v[j], v[i]
        return [fbits(t) for t in v]
    if mode == 'chunks':
        # ascending runs of shuffled chunks: already partitioned ranges whose insides the bounded insertion sort meets
        v, i = [], 0
        while i < n:
            m = rng.randint(2, 30)
            c = list(range(i, min(n, i + m)))
            rng.shuffle(c)
            v += c
            i += m
        if desc: v = [-t for t in v]
        return [fbits(float(t)) for t in v]
    if mode == 'special':
        out = []
        for _ in range(n):
            r = rng.random()
            out.append(rng.choice(SPECIAL) if r < 0.3 else fbits(float(rng.randint(-3, 3))) if r < 0.6
                       else fbits(rng.uniform(-10, 10)))
        return out
    raise ValueError(mode)

MODES = ['random', 'ints', 'pool', 'near', 'sorted', 'reverse', 'saw', 'organ', 'mostly', 'chunks', 'adversary', 'special']
MODE_WEIGHTS = [10, 10, 6, 10, 3, 3, 3, 3, 4, 8, 4, 4]

def pick_n(rng):
    r = rng.random()
    if r < 0.05: return 0
    if r < 0.25: return rng.randint(1, 6)
    if r < 0.50: return rng.randint(7, 40)
    if r < 0.75: return rng.randint(41, 140)
    if r < 0.93: return rng.randint(141, 400)
    return rng.choice([rng.randint(401, 1200), 1024, 513, 129, 128, 127, 24, 23, 25])

def f4(words): return struct.pack('<4I', *words)

# ---- one case ----

def make_case(rng, m):
    Case.rng = rng
    Case.rets, Case.log = [], []
    r = rng.random()
    kind = rng.choice([1, 2, 3, 4]) if r < 0.95 else rng.choice([0, 5, 6, -1, 0x7fffffff, -0x80000000])
    n = pick_n(rng)
    if kind == 4 and n > 200: n = rng.randint(0, 200)
    mode = rng.choices(MODES, MODE_WEIGHTS)[0]
    cls = 2 if mode == 'special' else 0
    if mode == 'adversary' and n < 24: n = rng.randint(24, 600)
    # the ring: records counted back from the head; capacity at least n but for a few cases (records then repeat)
    r = rng.random()
    if r < 0.85: cap = n + rng.choice([0, 0, 1, 2, rng.randint(0, 64)]); head = rng.randrange(max(cap, 1))
    elif r < 0.93: cap = rng.randint(1, max(1, n)); head = rng.randrange(cap)
    else: cap = n + rng.randint(1, 8); head = rng.choice([-1, cap, 2 * cap + 1, rng.randint(-cap, 3 * cap)])
    cap = max(cap, 1)
    records = [(head + cap - i) - int((head + cap - i) / cap) * cap for i in range(n)]   # (C's %)
    lo = min(records + [0])
    keys = keys_for(rng, n, mode, kind == 1) if mode != 'adversary' else None
    if mode == 'adversary':
        ranks = adversary(n)
        # kind 1 sorts larger first: negate the ranks so its comparisons see the adversary's order
        keys = [fbits(float(-t if kind == 1 else t)) for t in ranks]

    # the attribute storages (records lo..cap-1, also the negative ones a head < 0 gives)
    pre = -lo
    life = bytearray(rng.randbytes(8 * (cap + pre)))
    cpu = bytearray(rng.randbytes(0x34 * (cap + pre)))
    stride = rng.choice([4, 8, 12, 16, 0x20, 0x34, 0x40])
    attr = bytearray(rng.randbytes(stride * (cap + pre) + 16))
    value_src = rng.choice([1, 1, 6, 7, 8, 9, 0, 2, 3, 4, 5, 10, -1, 0x7fffffff])
    pos_src = rng.choice([3, 3, 4, 5, 0, 1, 2, 6, 9, 10, -1])
    value_off = rng.randrange(0, stride - 3, 4)
    pos_off = rng.randrange(0, stride - 3, 4) if stride >= 12 else 0
    if pos_src not in (3, 4, 5) and stride < 12: pos_src = 3

    # kind 2: the key mode (direct / exact integers / floats)
    view = bytearray(rng.randbytes(0x208))
    kmode = rng.choice(['direct', 'direct', 'exact', 'float'])
    if kind == 2 and kmode != 'direct': cls = 1 if kmode == 'float' else 0   # the keys come from the positions
    def rnd_vec():
        if kmode == 'exact': return [fbits(float(rng.randint(-6, 6)) * rng.choice([1.0, 0.5, 0.25])) for _ in range(3)]
        return [fbits(rng.uniform(-100, 100)) for _ in range(3)]
    def put_key(rec, i):
        """entry i's key (value sorts) or position (depth sort) into its record's storage"""
        if kind == 2:
            if kmode == 'direct': vec = [keys[i], fbits(rng.uniform(-9, 9)), fbits(rng.uniform(-9, 9))]
            else: vec = rnd_vec()
            if pos_src in (3, 4, 5):
                off = 0x34 * (rec + pre) + {3: 0, 4: 0xc, 5: 0x28}[pos_src]
                cpu[off:off + 12] = struct.pack('<3I', *vec)
            else:
                off = stride * (rec + pre) + pos_off
                attr[off:off + 12] = struct.pack('<3I', *vec)
            return
        if value_src == 1:
            struct.pack_into('<I', life, 8 * (rec + pre), keys[i])
        elif value_src in (6, 7, 8, 9):
            struct.pack_into('<I', cpu, 0x34 * (rec + pre) + 0x18 + 4 * (value_src - 6), keys[i])
        else:
            struct.pack_into('<I', attr, stride * (rec + pre) + value_off, keys[i])
    for i, rec in enumerate(records): put_key(rec, i)

    if kind == 2:
        if kmode == 'direct':
            cols = [[1.0, 0.0, 1.0, 0.0], [0.0, 1.0, 0.0, 0.0], [0.0, 0.0, 0.0, 0.0], [0.0, 0.0, 0.0, 1.0]]
            for c in range(4):
                struct.pack_into('<4f', view, 0x40 + 0x10 * c, *cols[c])
            def matrix(rng):
                w = [fbits(v) for v in (1.0, 0.0, 0.0)] + [rng.getrandbits(32)] + \
                    [fbits(v) for v in (0.0, 1.0, 0.0)] + [rng.getrandbits(32)] + \
                    [fbits(v) for v in (0.0, 0.0, 1.0)] + [rng.getrandbits(32)] + \
                    [fbits(0.0)] * 3 + [rng.getrandbits(32)]
                return w
        elif kmode == 'exact':
            for c in range(4):
                for k in range(4):
                    struct.pack_into('<f', view, 0x40 + 0x10 * c + 4 * k, float(rng.randint(-4, 4)))
            def matrix(rng):
                w = []
                for c in range(4):
                    w += [fbits(float(rng.randint(-3, 3))) for _ in range(3)] + [rng.getrandbits(32)]
                return w
        else:
            for c in range(4):
                for k in range(4):
                    struct.pack_into('<f', view, 0x40 + 0x10 * c + 4 * k, rng.uniform(-2, 2))
            for o in (0x4c, 0x5c, 0x6c): struct.pack_into('<f', view, o, rng.uniform(-0.01, 0.01))
            struct.pack_into('<f', view, 0x7c, rng.uniform(30, 60))          # w = 30..60 +- 27: away from 0
            def matrix(rng):
                w = []
                for c in range(4):
                    w += [fbits(rng.uniform(-3, 3)) for _ in range(3)] + [rng.getrandbits(32)]
                return w
        Case.matrix = matrix
    else:
        Case.matrix = lambda rng: [rng.getrandbits(32) for _ in range(16)]

    life_a = m.new(life) + 8 * pre
    cpu_a = m.new(cpu) + 0x34 * pre
    attr_a = m.new(attr) + stride * pre
    em = bytearray(rng.randbytes(0x990))
    struct.pack_into('<i', em, 0x7c, cap)
    struct.pack_into('<i', em, 0xc8, head)
    struct.pack_into('<QQQ', em, 0x1f8, attr_a, rng.getrandbits(64), stride)
    struct.pack_into('<QQIi', em, 0x758, rng.getrandbits(64), value_off, rng.getrandbits(32), value_src)
    struct.pack_into('<QQIi', em, 0x770, rng.getrandbits(64), pos_off, rng.getrandbits(32), pos_src)
    struct.pack_into('<Q', em, 0x970, life_a)
    struct.pack_into('<Q', em, 0x988, cpu_a)
    em_a = m.new(em)
    view_a = m.new(view)
    sysb = bytearray(rng.randbytes(0x950))
    struct.pack_into('<Q', sysb, 0x938, stub(ID_CALLBACK) if rng.random() < 0.8 else 0)
    sys_a = m.new(sysb)
    cam_a = m.new(rng.randbytes(0xf8))
    info = bytearray(rng.randbytes(0xd0))
    struct.pack_into('<QQ', info, 0x30, view_a, sys_a)
    struct.pack_into('<QQQQQ', info, 0x48, em_a, em_a + 0x1f8, em_a + 0x970, em_a + 0x988, cam_a)
    info_a = m.new(info)
    kind_a = m.new(struct.pack('<i', kind) + rng.randbytes(12))
    ren = bytearray(rng.randbytes(0x220))
    struct.pack_into('<Q', ren, 0x218, kind_a)
    ren_a = m.new(ren)
    m.new(rng.randbytes(0x40))                                   # before the buffer
    buf_a = m.new(rng.randbytes(8 * max(n, 1) + 0x40))
    runs_a = m.new(struct.pack('<QiIH', buf_a, n, rng.getrandbits(32), 1) + bytes(6))
    out_a = m.new(rng.randbytes(16))
    params = [ren_a, runs_a, out_a, info_a]
    run(SORT_RUNS, params)
    out = rd(DATA, m.top - DATA)
    return params, cls, kind, out

def main():
    path = sys.argv[1]
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 2000
    seed = int(sys.argv[3]) if len(sys.argv) > 3 else 1
    rng = random.Random(seed)
    hooks()
    f = open(path, 'wb')
    f.write(struct.pack('<I', n))
    classes = [0, 0, 0]
    for _ in range(n):
        m = Mem()
        uc.mem_write(DATA, bytes(DSIZE))
        params, cls, kind, out = make_case(rng, m)
        classes[cls] += 1
        f.write(struct.pack('<I', len(m.chunks)))
        for a, b in m.chunks: f.write(struct.pack('<QI', a, len(b)) + b)
        f.write(struct.pack('<4Q', *params))
        f.write(struct.pack('<III', cls, kind & 0xffffffff, len(Case.rets)))
        f.write(struct.pack('<%dI' % len(Case.rets), *Case.rets))
        log = b''.join(struct.pack('<II', k, len(v)) + struct.pack('<%dQ' % len(v), *v) +
                       struct.pack('<I', len(blk)) + blk for k, v, blk in Case.log)
        f.write(struct.pack('<I', len(log)) + log)
        f.write(struct.pack('<QI', m.top, len(out)) + out)
    f.close()
    ins = set()
    for a, sz in covered:
        for p in range(a, a + sz, 4): ins.add(p)
    total = set(p for lo, hi in COVER for p in range(lo, hi, 4))
    reached = ins & total
    miss = sorted(total - reached)
    spans, i = [], 0
    while i < len(miss):
        j = i
        while j + 1 < len(miss) and miss[j + 1] == miss[j] + 4: j += 1
        spans.append('%x' % miss[i] if i == j else '%x-%x' % (miss[i], miss[j]))
        i = j + 1
    print('classes: %d plain, %d float keys (kind 2), %d specials' % tuple(classes), file=sys.stderr)
    print('coverage: %d / %d' % (len(reached), len(total)), file=sys.stderr)
    print('unreached: ' + ' '.join(spans), file=sys.stderr)

main()
