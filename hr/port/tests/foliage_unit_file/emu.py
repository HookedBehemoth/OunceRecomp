# Runs the engine's foliage_unit_placement_file_load 0x80c63b80 under unicorn, with the image's string formatting, and
# writes the cases for host_libs.cpp. Stubbed: the load request f_8002f220 (its path and label kept), the refusal's
# debug print f_80383950, the libc string calls.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/foliage_unit_file/emu.py <cases.bin> [n] [seed]
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG, B = 'work/re/oot/export/image.bin', 0x80000000
img = bytearray(open(IMG, 'rb').read())
for a in range(0x80380000, 0x80390000, 4):
    n = {0xd503233f: 0xd503201f, 0xd503237f: 0xd503201f, 0xd65f0bff: 0xd65f03c0, 0xd65f0fff: 0xd65f03c0,
         0xd50323bf: 0xd503201f, 0xd50323ff: 0xd503201f}.get(struct.unpack_from('<I', img, a - B)[0])
    if n: struct.pack_into('<I', img, a - B, n)
DATA, STK, STOP = 0x10000000, 0x20000000, 0x30000000
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (max(len(img), 0x05800000) + 0xffff) & ~0xffff); uc.mem_write(B, bytes(img))
for a in (DATA, STK, STOP): uc.mem_map(a, 0x20000)
reached, request = set(), []
def cstr(a):
    b = bytes(uc.mem_read(a, 0x200))
    return b[:b.index(0)]
def rq(a): return struct.unpack('<Q', bytes(uc.mem_read(a, 8)))[0]
def x(n): return uc.reg_read(UC_ARM64_REG_X0 + n)
# the PLT's memcpy, memset, strlen and their kin, by the label table's addresses
CALLS = {0x8002f220: 'load', 0x80383950: 'print', 0x83c62370: 'memcpy', 0x83c62360: 'memset'}
def hook(uc, a, sz, ud):
    k = CALLS[a]
    if k == 'load': request.append((cstr(rq(x(2))), x(3)))
    elif k == 'memcpy': uc.mem_write(x(0), bytes(uc.mem_read(x(1), x(2))))
    elif k == 'memset': uc.mem_write(x(0), bytes([x(1) & 255]) * x(2))
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
for a in CALLS: uc.hook_add(UC_HOOK_CODE, hook, begin=a, end=a)
uc.hook_add(UC_HOOK_BLOCK, lambda uc, a, sz, ud: reached.update(range(a, a + sz, 4)), begin=0x80c63b80, end=0x80c63e6b)
def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 1000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    def name():
        return bytes(rng.choice(b'abcXYZ019_-') for _ in range(rng.choice([0, 1, 8, 20, 60, 120, 240])))
    for _ in range(n):
        uc.mem_write(DATA, bytes(0x10000))
        rec, handle, folder, banc, load, text = (DATA + 0x1000 * k for k in range(6))
        fl, kind, en = rng.getrandbits(8), rng.choice([0, 1, 0, 1, 2, 7, rng.getrandbits(32)]), rng.choice([0, 1, 1, 1, rng.getrandbits(32)])
        st, st1, status = rng.getrandbits(8), rng.getrandbits(8), rng.getrandbits(32)
        fo, ba = name(), name()
        uc.mem_write(rec + 8, struct.pack('<III', fl, kind, en))
        uc.mem_write(load + 0x2e0, struct.pack('<QI', text, 0x100)); uc.mem_write(text, b'previous\0')
        uc.mem_write(handle, struct.pack('<BBHIQ', st, st1, 0, status, rng.choice([0, load])))
        uc.mem_write(folder, fo + b'\0'); uc.mem_write(banc, ba + b'\0')
        request.clear()
        for k, v in enumerate((rec, handle, folder, banc)): uc.reg_write(UC_ARM64_REG_X0 + k, v)
        uc.reg_write(UC_ARM64_REG_SP, STK + 0x10000); uc.reg_write(UC_ARM64_REG_X30, STOP)
        try: uc.emu_start(0x80c63b80, STOP)
        except UcError as e:
            print(hex(uc.reg_read(UC_ARM64_REG_PC)), hex(uc.reg_read(UC_ARM64_REG_X30)), file=sys.stderr); raise
        label = path = b''
        if request:
            path = request[0][0]
            args = request[0][1]
            label = None
            for o in (0x20, 0x28, 0x30, 0x58, 0x60, 0x68, 0x70, 0x8):
                try: s = cstr(rq(args + o))
                except Exception: continue
                if s.startswith(b'Foliage:'): label = s
            assert label is not None, bytes(uc.mem_read(args, 0x80)).hex()
        g = struct.unpack('<BBHI', bytes(uc.mem_read(handle, 8)))
        out.write(struct.pack('<III', fl, kind, en) + struct.pack('<BBHI', st, st1, 0, status))
        out.write(fo.ljust(0x100, b'\0') + ba.ljust(0x100, b'\0'))
        out.write(bytes(uc.mem_read(rec + 8, 4)) + struct.pack('<BBHI', *g) + struct.pack('<I', len(request)))
        out.write(path.ljust(0x100, b'\0') + label.ljust(0x100, b'\0'))
    total = [a for a in range(0x80c63b80, 0x80c63e6c, 4) if struct.unpack_from('<I', img, a - B)[0] not in (0, 0xd503201f)]
    print(f'coverage: {len([a for a in total if a in reached])} / {len(total)}', file=sys.stderr)
main()
