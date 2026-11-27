# Runs the engine's foliage parameter id code under unicorn and writes the cases with the engine's results for host.cpp:
#   hash:   murmur3_32 0x801939e0 (string, seed) on random strings (0..300 bytes, all byte values but 0);
#   stem:   f_80cb2320 0x80cb2320 on a 0x100 string object holding a random path ('/', '.', runs of both, <= 0xff);
#   map:    vegetation_res_lists_load's insert 0x82c2875c..0x82c287c4 (keys from the engine's own stem + murmur3 of the
#           set's names, plus random and colliding keys) into a map of capacity 2n, then its value probe
#           0x82c2ba48..0x82c2ba94 / 0x82c2bc54 per key (the found slot's value set to the key's index or -1), then
#           vegetation_shootbranch_id_lookup 0x80cb2560 and vegetation_shootleaf_id_lookup 0x80cb20c0 (whole, libc_memcpy
#           done in Python) on names from the set, other names, empty names and names over 0xff bytes.
# pacibsp / retab are patched to nop / ret. Usage (repository root):
#   work/venv/bin/python -I hr/port/tests/param_id_lookup/emu.py <cases.bin> [n] [seed]
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
img = bytearray(open(IMG, 'rb').read())
for lo, hi in ((0x80cb2560, 0x80cb2690), (0x80cb20c0, 0x80cb21f0), (0x80cb2320, 0x80cb2554), (0x801939e0, 0x80193af8)):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w == 0xd503237f: struct.pack_into('<I', img, a - B, 0xd503201f)
        if w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
DAT, STK = 0x100000, 0x400000
uc.mem_map(DAT, 0x100000)
uc.mem_map(STK, 0x10000)
MGR, SLOTS, STR, ENT, OBJ = DAT, DAT + 0x10000, DAT + 0x20000, DAT + 0x30000, DAT + 0x40000
SP = STK + 0x8000
STOP = 0x10000
uc.mem_map(STOP, 0x1000)
MEMCPY = 0x83c62370
stops = set()

def hook(uc, addr, size, _):
    if addr == MEMCPY:
        d, s, n = (uc.reg_read(r) for r in (UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2))
        if n: uc.mem_write(d, bytes(uc.mem_read(s, n)))
        uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
    elif addr in stops:
        uc.emu_stop()
uc.hook_add(UC_HOOK_CODE, hook)

def run(start, ends, regs):
    global stops
    stops = set(ends)
    uc.reg_write(UC_ARM64_REG_SP, SP)
    uc.reg_write(UC_ARM64_REG_X30, STOP)
    for r, v in regs.items(): uc.reg_write(r, v)
    uc.ctl_flush_tb()   # (unicorn's translation-block cache has let runs go past their stop)
    uc.emu_start(start, STOP, count=2000000)
    pc = uc.reg_read(UC_ARM64_REG_PC)
    assert (pc in ends) if ends else pc == STOP, hex(pc)
    return pc

def cstr(a):
    out = b''
    while True:
        c = bytes(uc.mem_read(a + len(out), 64))
        i = c.find(b'\0')
        if i >= 0: return out + c[:i]
        out += c

def murmur(s, seed):
    uc.mem_write(STR, s + b'\0')
    run(0x801939e0, [], {UC_ARM64_REG_X0: STR, UC_ARM64_REG_X1: seed})
    return uc.reg_read(UC_ARM64_REG_X0) & 0xffffffff

def stem(path):
    # the string object {+0 buffer, +8 capacity 0x100, +0xc buffer}
    uc.mem_write(OBJ, struct.pack('<QI', OBJ + 0xc, 0x100) + path.ljust(0x100, b'\0'))
    outs = OBJ + 0x200
    uc.mem_write(outs, bytes(0x18))
    run(0x80cb2320, [], {UC_ARM64_REG_X0: OBJ, UC_ARM64_REG_X1: outs, UC_ARM64_REG_X2: outs + 8, UC_ARM64_REG_X3: outs + 0x10})
    return cstr(struct.unpack('<Q', uc.mem_read(outs + 8, 8))[0])

def rpart(rng, alpha):
    return bytes(rng.choice(alpha) for _ in range(rng.randrange(0, 12)))

def rpath(rng, maxlen=0xff):
    alpha = b'abcXYZ_09-' + b'..//'
    c = rng.random()
    if c < 0.2:
        p = bytes(rng.choice(alpha) for _ in range(rng.randrange(0, 40)))
    elif c < 0.25:
        p = bytes(rng.randrange(1, 256) for _ in range(rng.randrange(0, 80)))
    else:
        dirs = b'/'.join(rpart(rng, b'abcFoliage') for _ in range(rng.randrange(0, 4)))
        name = rpart(rng, b'abcdeFGH_.') + rng.choice([b'', b'.game__foliage__ResShootBranch.bgyml', b'.game__foliage__ResShootLeaf.gyml', b'.a.b', b'.', b'..'])
        p = dirs + (b'/' if dirs or rng.random() < 0.2 else b'') + name
    return p[:maxlen]

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 5000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    for _ in range(n):
        # hash
        s = bytes(rng.randrange(1, 256) for _ in range(rng.choice([0, 1, 2, 3, 4, 5, 7, 8, rng.randrange(0, 300)])))
        seed = rng.choice([0, rng.getrandbits(32)])
        out.write(struct.pack('<HI', len(s), seed) + s + struct.pack('<I', murmur(s, seed)))
        # stem
        p = rpath(rng)
        st = stem(p)
        out.write(struct.pack('<H', len(p)) + p + struct.pack('<H', len(st)) + st)
        # map
        nset = rng.choice([0, 1, 2, 3, 5, 8, rng.randrange(0, 20)])
        names = [rpath(rng) for _ in range(nset)]
        keys = [murmur(stem(nm), 0) for nm in names]
        cap = 2 * nset
        if cap:
            for j in range(len(keys)):
                c = rng.random()
                if c < 0.1: keys[j] = rng.getrandbits(32)
                elif c < 0.2: keys[j] = (keys[rng.randrange(len(keys))] % cap) + cap * rng.randrange(1, 1000)
                elif c < 0.25: keys[j] = keys[rng.randrange(len(keys))]
                elif c < 0.28: keys[j] = 0
        uc.mem_write(SLOTS, bytes(8 * 64))
        for k in range(cap): uc.mem_write(SLOTS + 8 * k, struct.pack('<I', 0))
        uc.mem_write(MGR + 0x820, struct.pack('<QII', SLOTS, 0, cap))
        if cap:
            for k in keys:
                run(0x82c2875c, [0x82c287c4], {UC_ARM64_REG_X0: k, UC_ARM64_REG_X19: MGR, UC_ARM64_REG_X20: ENT})
        vals = []
        for j, k in enumerate(keys):
            v = rng.choice([j, j, -1])
            vals.append(v)
            uc.mem_write(ENT + 8, struct.pack('<I', k))
            pc = run(0x82c2ba48, [0x82c2ba94, 0x82c2bc54], {UC_ARM64_REG_X19: MGR, UC_ARM64_REG_X26: ENT})
            if pc == 0x82c2bc54:
                x11, x12 = uc.reg_read(UC_ARM64_REG_X11), uc.reg_read(UC_ARM64_REG_X12)
                uc.mem_write(x11 + x12 * 8 + 4, struct.pack('<i', v))
        slots = bytes(uc.mem_read(SLOTS, 8 * cap))
        used = struct.unpack('<I', uc.mem_read(MGR + 0x828, 4))[0]
        out.write(struct.pack('<H', nset) + b''.join(struct.pack('<Ii', k, v) for k, v in zip(keys, vals)) + struct.pack('<I', used) + slots)
        # lookups
        qs = []
        for _ in range(6):
            c = rng.random()
            if c < 0.5 and names: q = rng.choice(names)
            elif c < 0.6: q = b''
            elif c < 0.7 and names: q = (b'Work/x/' * 40)[:rng.randrange(0xe0, 0x110)] + stem(rng.choice(names)) + b'.y.gyml'
            else: q = rpath(rng, 0x140)
            fn = rng.choice([0x80cb2560, 0x80cb20c0])
            if fn == 0x80cb20c0:
                uc.mem_write(MGR + 0x880, struct.pack('<QII', SLOTS, used, cap))
            uc.mem_write(STR, q + b'\0')
            run(fn, [], {UC_ARM64_REG_X0: MGR + (0x820 if fn == 0x80cb2560 else 0x880), UC_ARM64_REG_X1: STR})
            r = uc.reg_read(UC_ARM64_REG_X0) & 0xffffffff
            qs.append((q, r))
        out.write(b''.join(struct.pack('<H', len(q)) + q + struct.pack('<I', r) for q, r in qs))

main()
