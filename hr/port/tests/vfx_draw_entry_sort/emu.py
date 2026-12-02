# Runs the engine's vfx_draw_list_sort 0x8027ce10 (the draw list's std::sort by key: std_sort_vfx_draw_entries
# 0x812afcc0 with f_812b0790 (sort5), f_812b0920 (insertion_sort_incomplete), f_812b0cc0 (the heap sort)) under unicorn
# and writes each case with the engine's order for host_libs.cpp (nn::vfx::SortDrawEntries,
# libs/src/vfx/vfx_DrawEntrySort.cpp).
# Image code run as is (pacibsp patched to nop, retab to ret). The System is a stand-in: +0x50 the per-core draw
# lists (0x18 each), the core's +0 the vector {begin, end, capacity}.
# Cases: 0..2000 entries (16 bytes: the entry's index as the emitter set pointer, the key, a random word); keys from a
# few values (many ties, ±0 both), a few hundred, or any finite float, ±infinity; orders random, sorted, reversed,
# sorted with a few swaps or one entry moved, organ pipe, sawtooth, all equal; ranges the first partition leaves as
# they are with a side of 2..7 entries (the insertion sorts of small sides); median-of-three killers (McIlroy's
# adversary on a model of the sort: the depth runs out, the heap sort).
# File: u32 n; per case: u32 count, the entries before (16 count bytes), the entries after (16 count bytes).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/vfx_draw_entry_sort/emu.py <cases.bin> [n] [seed]
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
SORT = 0x8027ce10
COVER = [(SORT, 23), (0x812afcc0, 683), (0x812b0790, 97), (0x812b0920, 230), (0x812b0cc0, 229)]
SYS, LISTS, VEC, DATA = 0x10000000, 0x10000100, 0x10000200, 0x10010000
STK, END = 0x20000000, 0x30000000
MAXN = 2000

img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for lo, n in COVER:
    for a in range(lo, lo + 4 * n, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd503233f):
            struct.pack_into('<I', img, a - B, 0xd503201f)
        elif w in (0xd65f0fff, 0xd65f0bff):
            struct.pack_into('<I', img, a - B, 0xd65f03c0)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
uc.mem_map(SYS, 0x10000)
uc.mem_map(DATA, 0x10000)
uc.mem_map(STK, 0x10000)
uc.mem_map(END, 0x1000)
uc.mem_write(END, struct.pack('<I', 0xd65f03c0))
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)

COV = set()
for lo, n in COVER:
    COV.update(range(lo, lo + 4 * n, 4))
hits = set()


def block(uc, addr, size, ud):
    for a in range(addr, addr + size, 4):
        if a in COV:
            hits.add(a)


uc.hook_add(UC_HOOK_BLOCK, block)


def fb(x):
    return struct.unpack('<I', struct.pack('<f', x))[0]


def keys(rng, n):
    k = rng.random()
    if k < 0.35:
        pool = [fb(rng.uniform(-100, 0)) for _ in range(rng.randrange(1, 6))]
        if rng.random() < 0.3:
            pool += [0, 0x80000000]
        return [rng.choice(pool) for _ in range(n)]
    if k < 0.6:
        pool = [fb(rng.uniform(-1e4, 0)) for _ in range(rng.randrange(1, 300))]
        return [rng.choice(pool) for _ in range(n)]
    if k < 0.65:
        return [rng.choice([0, 0x80000000, 0xff800000, 0x7f800000, fb(-1.0)]) for _ in range(n)]
    return [fb(rng.uniform(-1e6, 0) if rng.random() < 0.9 else rng.uniform(-1e30, 1e30)) for _ in range(n)]


def key_value(w):
    return struct.unpack('<f', struct.pack('<I', w))[0]


def killer(n):
    # McIlroy's adversary against this introsort's pivot choices, run on a model of it: the keys it forces
    gas = n
    val = [None] * n   # None: gas (not yet fixed)
    nsolid = [0]
    candidate = [0]

    def cmp(i, j):   # i < j ?
        if val[i] is None and val[j] is None:
            if i == candidate[0]:
                val[i] = nsolid[0]; nsolid[0] += 1
            else:
                val[j] = nsolid[0]; nsolid[0] += 1
        if val[i] is None:
            candidate[0] = i
            return False
        if val[j] is None:
            candidate[0] = j
            return True
        return val[i] < val[j]

    a = list(range(n))
    model_sort(a, cmp)
    rest = nsolid[0]
    for i in range(n):
        if val[i] is None:
            val[i] = rest
    return val


def model_sort(a, less):
    # libc++'s introsort as the engine has it, on a list of items with less(item, item)
    def L(i, j):
        return less(a[i], a[j])

    def sw(i, j):
        a[i], a[j] = a[j], a[i]

    def sort3(x, y, z):
        if not L(y, x):
            if not L(z, y):
                return
            sw(y, z)
            if L(y, x):
                sw(x, y)
            return
        if L(z, y):
            sw(x, z)
            return
        sw(x, y)
        if L(z, y):
            sw(y, z)

    def sort4(x1, x2, x3, x4):
        sort3(x1, x2, x3)
        if L(x4, x3):
            sw(x3, x4)
            if L(x3, x2):
                sw(x2, x3)
                if L(x2, x1):
                    sw(x1, x2)

    def sort5(x1, x2, x3, x4, x5):
        sort4(x1, x2, x3, x4)
        if L(x5, x4):
            sw(x4, x5)
            if L(x4, x3):
                sw(x3, x4)
                if L(x3, x2):
                    sw(x2, x3)
                    if L(x2, x1):
                        sw(x1, x2)

    def ins(first, last, guarded):
        for i in range(first + 1, last):
            j = i - 1
            if L(i, j):
                t = a[i]
                k = j
                j = i
                while True:
                    a[j] = a[k]
                    j = k
                    if guarded and j == first:
                        break
                    k -= 1
                    if not less(t, a[k]):
                        break
                a[j] = t

    def ins_incomplete(first, last):
        n = last - first
        if n < 2:
            return True
        if n == 2:
            if L(last - 1, first):
                sw(first, last - 1)
            return True
        if n == 3:
            sort3(first, first + 1, last - 1); return True
        if n == 4:
            sort4(first, first + 1, first + 2, last - 1); return True
        if n == 5:
            sort5(first, first + 1, first + 2, first + 3, last - 1); return True
        j = first + 2
        sort3(first, first + 1, j)
        count = 0
        for i in range(j + 1, last):
            if L(i, j):
                t = a[i]
                k = j
                j = i
                while True:
                    a[j] = a[k]
                    j = k
                    if j == first:
                        break
                    k -= 1
                    if not less(t, a[k]):
                        break
                a[j] = t
                count += 1
                if count == 8:
                    return i + 1 == last
            j = i
        return True

    def heap(first, last):
        a[first:last] = sorted(a[first:last], key=lambda x: (val_key(x)))

    def val_key(x):
        return x

    def part_right(first, last):
        begin = first
        pivot = a[first]
        first += 1
        while less(a[first], pivot):
            first += 1
        if begin == first - 1:
            while first < last:
                last -= 1
                if less(a[last], pivot):
                    break
        else:
            last -= 1
            while not less(a[last], pivot):
                last -= 1
        done = first >= last
        while first < last:
            sw(first, last)
            first += 1
            while less(a[first], pivot):
                first += 1
            last -= 1
            while not less(a[last], pivot):
                last -= 1
        p = first - 1
        if begin != p:
            a[begin] = a[p]
        a[p] = pivot
        return p, done

    def part_left(first, last):
        begin = first
        pivot = a[first]
        if less(pivot, a[last - 1]):
            first += 1
            while not less(pivot, a[first]):
                first += 1
        else:
            first += 1
            while first < last and not less(pivot, a[first]):
                first += 1
        if first < last:
            last -= 1
            while less(pivot, a[last]):
                last -= 1
        while first < last:
            sw(first, last)
            first += 1
            while not less(pivot, a[first]):
                first += 1
            last -= 1
            while less(pivot, a[last]):
                last -= 1
        p = first - 1
        if begin != p:
            a[begin] = a[p]
        a[p] = pivot
        return first

    def intro(first, last, depth, leftmost):
        while True:
            n = last - first
            if n < 2:
                return
            if n == 2:
                if L(last - 1, first):
                    sw(first, last - 1)
                return
            if n == 3:
                sort3(first, first + 1, last - 1); return
            if n == 4:
                sort4(first, first + 1, first + 2, last - 1); return
            if n == 5:
                sort5(first, first + 1, first + 2, first + 3, last - 1); return
            if n < 24:
                ins(first, last, leftmost)
                return
            if depth == 0:
                return   # (the adversary stops here: the heap sort's comparisons do not matter)
            depth -= 1
            half = n // 2
            if n > 128:
                sort3(first, first + half, last - 1)
                sort3(first + 1, first + half - 1, last - 2)
                sort3(first + 2, first + half + 1, last - 3)
                sort3(first + half - 1, first + half, first + half + 1)
                sw(first, first + half)
            else:
                sort3(first + half, first, last - 1)
            if not leftmost and not L(first - 1, first):
                first = part_left(first, last)
                continue
            p, done = part_right(first, last)
            if done:
                fs = ins_incomplete(first, p)
                if ins_incomplete(p + 1, last):
                    if fs:
                        return
                    last = p
                    continue
                if fs:
                    first = p + 1
                    continue
            intro(first, p, depth, leftmost)
            leftmost = False
            first = p + 1

    n = len(a)
    if n:
        intro(0, n, 2 * (n.bit_length() - 1), True)


def order(rng, ks):
    n = len(ks)
    k = rng.random()
    if k < 0.45 or n < 2:
        rng.shuffle(ks)
    elif k < 0.55:
        ks.sort(key=key_value)
    elif k < 0.62:
        ks.sort(key=key_value, reverse=True)
    elif k < 0.72:
        ks.sort(key=key_value)
        for _ in range(rng.randrange(1, 6)):
            i, j = rng.randrange(n), rng.randrange(n)
            ks[i], ks[j] = ks[j], ks[i]
    elif k < 0.78:
        ks.sort(key=key_value)
        ks[:] = ks[0::2] + ks[1::2][::-1]
    elif k < 0.84:
        ks.sort(key=key_value)
        step = rng.randrange(2, 40)
        ks[:] = [ks[i] for s in range(step) for i in range(s, n, step)]
    elif k < 0.88:
        ks[:] = [ks[0]] * n
    elif k < 0.96:
        # sorted but for one entry moved: the partitions find nothing to swap and try insertion sorts
        ks.sort(key=key_value)
        i, j = rng.randrange(n), rng.randrange(n)
        ks.insert(j, ks.pop(i))
    return ks


def partitioned(rng, n):
    # a range the first partition leaves as it is with a side of 2..7 entries: the pivot P first and (tied) in the
    # middle, the side's entries in any order; the other side sorted, nearly sorted or shuffled (insertion sorts that
    # finish or give up)
    k = rng.randrange(2, 8)
    p = rng.randrange(20, 40)
    side = [rng.randrange(0, 20) if rng.random() < 0.8 else rng.choice([p - 1, 0]) for _ in range(k)]
    rest = sorted(rng.randrange(p, p + 30) for _ in range(n - k - 1))
    kind = rng.random()
    if kind < 0.3:
        i, j = rng.randrange(len(rest)), rng.randrange(len(rest))
        rest[i], rest[j] = rest[j], rest[i]
    elif kind < 0.5:
        rng.shuffle(rest)
    if rng.random() < 0.5:
        a = [p] + side + rest           # the small side on the left
        a[n // 2] = p
        a[-1] = max(a[-1], p)
    else:
        side = [p + 31 + x for x in side]
        rest = [p - 1 - x + p - 30 for x in rest]   # (all below p)
        a = [p] + rest + side           # the small side on the right
        if not (a[n // 2] < p):
            return None
        a[-1] = max(a[-1], p)
    return [fb(float(x)) for x in a]


def main():
    out = open(sys.argv[1], 'wb')
    ncases = int(sys.argv[2]) if len(sys.argv) > 2 else 2000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', ncases))
    for ci in range(ncases):
        r = rng.random()
        if r < 0.15:
            n = rng.randrange(0, 30)
        elif r < 0.35:
            n = rng.randrange(24, 64)
        elif r < 0.7:
            n = rng.randrange(30, 300)
        else:
            n = rng.randrange(300, MAXN + 1)
        ks = None
        if rng.random() < 0.1 and n >= 24:
            ks = partitioned(rng, rng.randrange(24, 140))
            if ks is not None:
                n = len(ks)
        if ks is not None:
            pass
        elif rng.random() < 0.06 and n >= 30:
            v = killer(n)   # forced keys: distinct ranks, the depth runs out
            if rng.random() < 0.5:
                v = [x // 2 for x in v]   # (pairs of ties)
            ks = [fb(float(x)) for x in v]
        else:
            ks = order(rng, keys(rng, n))
        entries = b''.join(struct.pack('<QII', 0x1000 + i, ks[i], rng.getrandbits(32)) for i in range(n))
        uc.mem_write(DATA, entries)
        uc.mem_write(VEC, struct.pack('<QQQ', DATA, DATA + 16 * n, DATA + 16 * MAXN))
        uc.mem_write(SYS + 0x50, struct.pack('<Q', LISTS))
        core = rng.randrange(3)
        uc.mem_write(LISTS, bytes(0x48))
        uc.mem_write(LISTS + 0x18 * core, struct.pack('<Q', VEC))
        for i in range(32):
            uc.reg_write(UC_ARM64_REG_Q0 + i, 0)
        uc.reg_write(UC_ARM64_REG_X0, SYS)
        uc.reg_write(UC_ARM64_REG_X1, core)
        uc.reg_write(UC_ARM64_REG_SP, STK + 0x8000)
        uc.reg_write(UC_ARM64_REG_X30, END)
        uc.emu_start(SORT, END, count=50000000)
        assert uc.reg_read(UC_ARM64_REG_PC) == END
        after = bytes(uc.mem_read(DATA, 16 * n))
        out.write(struct.pack('<I', n) + entries + after)
    print('coverage: %d / %d' % (len(hits), len(COV)), file=sys.stderr)
    miss = sorted(COV - hits)
    if miss:
        print('unreached: ' + ' '.join('%x' % a for a in miss[:400]), file=sys.stderr)


main()
