# Runs tera_node_get_or_create 0x80a36910 (with tera_node_init, tera_node_attach and the allocator f_8005ebe0) under
# unicorn, 8 calls in a row on one scene per case, and writes the cases for host_libs.cpp. Sizes are powers of two (the
# tscb's are), positions random, on the tiles' edges or near zero; world scales 1, 2 or random; trees from empty. Nodes
# come from a counted array in the region by one of two ways: aligned_alloc (no heap manager) or the heap's virtual +0x30
# (the heap given, or the thread's). The name's format call is done in Python ("%X%X%08X").
# Usage (repository root): work/venv/bin/python -I hr/port/tests/terrain_node_tree/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 mode (0 no manager, 1 heap given, 2 thread's heap, 3 the manager's root heap), 8 x {f32 x,
# z, size}, the region before, 8 x u64 the engine's results, the region after.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *
B, D, RSIZE, STK, STUB = 0x80000000, 0x10000000, 0x8000, 0x20000000, 0x30000000
END = STUB + 0x800
SCENE, NODES, HEAP, MGR, TLS, POS, VT = D, D + 0x3000, D + 0x2e00, D + 0x2e40, D + 0x2e80, D + 0x2f80, D + 0x2fc0
FNS = [(0x80a36910, 0x80a36fe8), (0x80a36ff0, 0x80a371c8), (0x83a6a4e0, 0x83a6a51c), (0x8005ebe0, 0x8005eca0)]
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for lo, hi in FNS:
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
        elif w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
for a, n in ((D, RSIZE), (STK, 0x100000), (STUB, 0x1000)): uc.mem_map(a, n)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
X = [UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2, UC_ARM64_REG_X3, UC_ARM64_REG_X4]
x = lambda i: uc.reg_read(X[i])
st = {'n': 0, 'tls': 0}
hits = set()
def back(): uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
def alloc(uc, a, s, k):
    size, align = (x(1), x(0)) if k == 0 else (x(1), x(2))
    assert (size, align & 0xffffffff) == (0x58, 8), (k, size, align)
    if k: assert x(0) == HEAP
    uc.reg_write(X[0], NODES + 0x60 * st['n']); st['n'] += 1
    assert st['n'] < 0xd0
    back()
uc.hook_add(UC_HOOK_CODE, alloc, begin=0x8005eca0, end=0x8005eca0, user_data=0)
uc.hook_add(UC_HOOK_CODE, alloc, begin=STUB + 0x10, end=STUB + 0x10, user_data=1)
def tls(uc, a, s, u): uc.reg_write(X[0], st['tls']); back()
def fmt(uc, a, s, u):
    p, n = struct.unpack('<QI', uc.mem_read(x(0), 12))
    assert bytes(uc.mem_read(x(1), 9)) == b'%X%X%08X\0'
    t = ('%X%X%08X' % tuple(x(i) & 0xffffffff for i in (2, 3, 4))).encode()[:n - 1]
    uc.mem_write(p, t + b'\0'); uc.reg_write(X[0], len(t)); back()
uc.hook_add(UC_HOOK_CODE, fmt, begin=0x80062b70, end=0x80062b70)
def memcpy(uc, a, s, u):
    if x(2): uc.mem_write(x(0), bytes(uc.mem_read(x(1), x(2))))
    back()
uc.hook_add(UC_HOOK_CODE, memcpy, begin=0x83c62370, end=0x83c62370)
uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, u: hits.add(a), begin=FNS[0][0], end=FNS[0][1] - 4)
TLSGET = 0
for a in range(FNS[0][0], FNS[0][1], 4):                # nn::os::GetTlsValue: the bl after the manager's +0x48 load
    w = struct.unpack_from('<I', img, a - B)[0]
    if w >> 26 == 0x25:
        t = a + ((w & 0x3ffffff) - ((w & 0x2000000) << 1)) * 4
        if t > 0x83c60000: TLSGET = t
uc.hook_add(UC_HOOK_CODE, tls, begin=TLSGET, end=TLSGET)

def main():
    n, rng = int(sys.argv[2]), random.Random(int(sys.argv[3]))
    out = open(sys.argv[1], 'wb'); out.write(struct.pack('<I', n))
    for i in range(n):
        m = bytearray(rng.getrandbits(8) for _ in range(0x100)) * (RSIZE // 0x100)
        def put(f, a, *v): struct.pack_into('<' + f, m, a - D, *v)
        mode = rng.randrange(4)
        put('Q', SCENE + 8, 0)
        sc = rng.choice((1.0, 1.0, 2.0, rng.uniform(0.3, 4)))
        for o, v in ((0x18, rng.choice((0.0, 0.0, 64.0))), (0x1c, rng.choice((0.0, 0.0, -32.0))), (0x24, sc), (0x30, rng.choice((0.0, 100.0))), (0x38, rng.choice((0.0, -7.5)))):
            put('f', SCENE + o, v)
        put('I', SCENE + 0x2db4, rng.choice((0, 5, 0x7ffffffd, 0x7ffffffe)))
        put('Q', HEAP, VT), put('Q', VT + 0x30, STUB + 0x10)
        put('Q', MGR + 8, HEAP), put('I', MGR + 0x48, 3), put('Q', TLS + 0x88, HEAP)
        uc.mem_write(0x84e9f498, struct.pack('<Q', MGR if mode else 0))
        uc.mem_write(0x84e9f668, struct.pack('<Q', MGR))
        st['tls'] = TLS if mode == 2 else 0
        st['n'] = 0
        uc.mem_write(D, bytes(m))
        calls, res = [], []
        base = 2.0 ** rng.randrange(0, 6)
        for j in range(8):
            size = base * 2.0 ** rng.choice((0, 0, 0, 1, 2, -1, -2, 3))
            p = [rng.choice((rng.uniform(-40, 40) * base, rng.randrange(-8, 9) * base, 1e-7, -1e-7, 0.0)) * rng.choice((1, sc)) for _ in range(2)]
            p = list(struct.unpack('<2f', struct.pack('<2f', *p)))
            calls.append((p[0], p[1], size))
            uc.mem_write(POS, struct.pack('<2f', *p))
            uc.reg_write(X[0], SCENE), uc.reg_write(X[1], HEAP if mode == 1 else 0), uc.reg_write(X[2], POS)
            uc.reg_write(UC_ARM64_REG_S0, struct.unpack('<I', struct.pack('<f', size))[0])
            uc.reg_write(UC_ARM64_REG_SP, STK + 0xf0000), uc.reg_write(UC_ARM64_REG_X30, END)
            uc.ctl_flush_tb(); uc.emu_start(FNS[0][0], END)
            assert uc.reg_read(UC_ARM64_REG_PC) == END
            res.append(x(0))
        out.write(struct.pack('<I', mode) + b''.join(struct.pack('<3f', *c) for c in calls) + bytes(m))
        out.write(struct.pack('<8Q', *res) + bytes(uc.mem_read(D, RSIZE)))
    print('coverage: %d / %d' % (len(hits), (FNS[0][1] - FNS[0][0]) // 4), file=sys.stderr)
main()
