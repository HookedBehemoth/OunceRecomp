# Runs the scene's folder (f_80a34ab0) and the path function below it (f_80a37310) under unicorn and writes the cases for
# host_libs.cpp. Stubs: memcpy, and the number printing f_80062b70 and its two wrappers (here in Python).
# Paths are short enough for every buffer: the engine never ends on a part of 0x100 or more characters.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/terrain_scene_folder/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 kind, u32 separator, u32 switch, u32 flags before, the path (0x100 bytes); then the folder
# (0x100 bytes), u32 flags after, i32 the name's offset in the folder.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *
B, D, STK = 0x80000000, 0x10000000, 0x20000000
SCENE, PATH, PTR, END = D, D + 0x4000, D + 0x4800, D + 0x5000
FNR = ((0x80a34ab0, 0x80a34cf8), (0x80a37310, 0x80a37fac), (0x80a37fb0, 0x80a37fd8), (0x80a37fe0, 0x80a38108))
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for lo, hi in FNR:
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
        elif w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff), uc.mem_write(B, bytes(img))
for a, n in ((D, 0x6000), (STK, 0x100000)): uc.mem_map(a, n)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
X = [UC_ARM64_REG_X0 + i for i in range(8)]
x = lambda i: uc.reg_read(X[i])
hits = set()
def text(p):
    b = b''
    while not b.endswith(b'\0'): b += bytes(uc.mem_read(p + len(b), 1))
    return b[:-1]
def ret(): uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
def memcpy(uc, a, s, u):
    if x(2): uc.mem_write(x(0), bytes(uc.mem_read(x(1), x(2))))
    ret()
def write(p, t):
    top, size = struct.unpack('<Qi', uc.mem_read(p, 12))
    t = t[:size - 1]
    uc.mem_write(top, t + b'\0'); uc.reg_write(X[0], len(t)); ret()
def fmt(uc, a, s, u): write(x(0), text(x(1)).replace(b'%s', text(x(2))))
def char(uc, a, s, u): write(x(0), text(x(2)).replace(b'%c', bytes([x(3) & 255])))
for a, f in ((0x83c62370, memcpy), (0x80062b70, fmt), (0x8022a4b0, char), (0x82e37da0, char)): uc.hook_add(UC_HOOK_CODE, f, begin=a, end=a)
for lo, hi in FNR: uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, u: hits.add(a), begin=lo, end=hi - 4)
PARTS = [b'a', b'Field', b'..', b'..', b'.', b'.', b'', b'x.y', b'..b', b'.c', b'%V%', b'%', b'a%b', b'%%', b'Z:', b'host:', b'...']

def main():
    n, rng = int(sys.argv[2]), random.Random(int(sys.argv[3]))
    out = open(sys.argv[1], 'wb'); out.write(struct.pack('<I', n))
    for i in range(n):
        path = b''
        for k in range(rng.randrange(8)): path += (rng.choice((b'/', b'/', b'\\')) if k else b'') + rng.choice(PARTS)
        if rng.random() < 0.2: path = rng.choice((b'/', b'\\')) + path
        if rng.random() < 0.2: path += rng.choice((b'/', b'/.', b'/..', b'%'))
        kind, sep, switch, flags = rng.randrange(2), rng.choice((0x2f, 0x2f, 0x5c, 0x3a)), rng.randrange(2), rng.getrandbits(32)
        path = path[:0xff].ljust(0x100, b'\0')
        uc.mem_write(D, bytes(0x6000))
        uc.mem_write(SCENE, struct.pack('<I', flags)), uc.mem_write(SCENE + 0x2db8, struct.pack('<Qi', SCENE + 0x2dc8, 0x100))
        uc.mem_write(SCENE + 0x2dc8, rng.randbytes(0xff)), uc.mem_write(PATH, path), uc.mem_write(PTR, struct.pack('<Q', PATH))
        for r, v in zip(X, (SCENE + 0x2db8, PTR, sep, switch) if kind == 0 else (SCENE, PTR, switch)): uc.reg_write(r, v)
        uc.reg_write(UC_ARM64_REG_SP, STK + 0xf0000), uc.reg_write(UC_ARM64_REG_X30, END)
        uc.ctl_flush_tb()
        uc.emu_start((0x80a37310, 0x80a34ab0)[kind], END, count=2000000)
        assert uc.reg_read(UC_ARM64_REG_PC) == END, (i, path)
        folder = bytes(uc.mem_read(SCENE + 0x2dc8, 0x100))
        after, name = struct.unpack('<I', uc.mem_read(SCENE, 4))[0], struct.unpack('<Q', uc.mem_read(SCENE + 0x48, 8))[0]
        out.write(struct.pack('<4I', kind, sep, switch, flags) + path + folder + struct.pack('<Ii', after, name - SCENE - 0x2dc8 if kind else 0))
    print('coverage: %d / %d' % (len(hits), sum(h - l for l, h in FNR) // 4), file=sys.stderr)
main()
