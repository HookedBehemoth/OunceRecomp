# Runs the engine's tera_normalmap_draw 0x809f1e80 whole under unicorn on random inputs and writes the cases with the
# engine's call log for host.cpp. pacibsp / retab / autibsp patched; every callee a logging stub: os_get_tls_value
# (returns 1: core 0), f_809f3900 (logs the target the core record holds at +0x170), shader_program_bind,
# f_809f2c40 (returns the scratch view), libc_memcpy (done), shader_program_texture_bind, the NVN procs through their
# pfn slots (UpdateUniformBuffer with its 16 bytes, BindVertexAttribState / StreamState, BufferGetAddress (returns the
# buffer + 0x1000), BindVertexBuffer, DrawElements, Barrier), f_809f2f10, f_809f13a0, f_80939bd0, dta_alloc (logs the
# 0x38-byte description, returns a temporary), dta_free. The inline command flag [g_84ca2dd8] is 0 (the proc forms),
# the program's +0x14 sync word 0, the views' descriptor words +0x68 -1.
# Usage (repository root):
#   work/venv/bin/python -I hr/port/tests/terrain_normalmap_pass/emu.py <cases.bin> [n] [seed]
# File: u32 n, then per case: u32 chunk count, chunks (u64 address, u32 length, bytes), f32 s, u32 log entries
# (u32 id, u64 a[6], 64 bytes).
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
FN, FN_END = 0x809f1e80, 0x809f2c40
img = bytearray(open(IMG, 'rb').read())
for a in range(FN, FN_END, 4):
    w = struct.unpack_from('<I', img, a - B)[0]
    if w == 0xd503237f: struct.pack_into('<I', img, a - B, 0xd503201f)
    if w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
    if w == 0xd50323ff: struct.pack_into('<I', img, a - B, 0xd503201f)
DATA, DSIZE = 0x10000000, 0x20000            # host.cpp maps the same address
GPTR, G, CORE, PCHAIN, PROG, SLOTS = 0x10000000, 0x10001000, 0x10002000, 0x10005000, 0x10005100, 0x10005200
CTX, CMD, OUT, INP, SCR, TMP = 0x10006000, 0x10006100, 0x10006200, 0x10006400, 0x10006600, 0x10006800
UBO, PS, VBUFS, DRAW, DEV, DTA, PFN, FLAG = (0x10007000, 0x10008000, 0x1000a000, 0x1000c000, 0x1000d000, 0x1000e000,
                                             0x1000f000, 0x1000f800)
NVB = 4
GOT = {0x84c9f1e8: GPTR, 0x84cb4fd0: UBO - 0x100, 0x84ca2dd8: FLAG, 0x84ca9c38: PS - 0x100, 0x84ca9c30: DRAW - 0x100,
       0x84ca2d60: DEV - 0x100, 0x84ca9c68: DTA - 0x100, 0x84ca78d0: FLAG + 0x10}
PROCS = [0x84cadae8, 0x84cad9b0, 0x84cad9b8, 0x84ca9c40, 0x84cad9d8, 0x84ca9c50, 0x84cadaa8]
for a, v in GOT.items(): struct.pack_into('<Q', img, a - B, v)
for i, a in enumerate(PROCS): struct.pack_into('<Q', img, a - B, PFN + 8 * i)
STK, STUBS = 0x20000000, 0x20100000
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
uc.mem_map(DATA, DSIZE); uc.mem_map(STK, 0x10000); uc.mem_map(STUBS, 0x1000)
uc.mem_write(STUBS, struct.pack('<I', 0xd65f03c0) * 0x400)
SP, RET = STK + 0x8000, STUBS + 0x800
# ids: 1 dta_alloc, 2 set target, 3 program bind, 4 texture bind, 5 uniform update, 6 attrib state, 7 stream state,
# 8 buffer address, 9 vertex buffer, 10 draw elements, 11 unbind, 12 barrier, 13 mips, 14 copy, 15 dta_free
BL = {0x8005ed00: 1, 0x809f3900: 2, 0x802a1760: 3, 0x802a67c0: 4, 0x809f2f10: 11, 0x809f13a0: 13, 0x80939bd0: 14,
      0x802737a0: 15, 0x851095f0: 100, 0x809f2c40: 101, 0x8572f020: 102}
PROC_ID = {STUBS + 0x10 * i: v for i, v in enumerate([5, 6, 7, 8, 9, 10, 12])}

st = {}
def hook(uc, a, sz, ud):
    i = BL.get(a) or PROC_ID.get(a)
    if i is None: return
    x = [uc.reg_read(getattr(arm64_const, f'UC_ARM64_REG_X{k}')) for k in range(6)]
    r, extra, args = 0, bytes(64), [0] * 6
    if i == 100: r = 1
    elif i == 101: r = SCR
    elif i == 102: uc.mem_write(x[0], bytes(uc.mem_read(x[1], x[2]))); r = x[0]
    else:
        if i == 1: args = [x[0], x[1], 0, x[3] & 0xffffffff]; extra = bytes(uc.mem_read(x[2], 0x38)) + bytes(8); r = TMP
        elif i == 2: args = [x[0], x[1], struct.unpack('<Q', uc.mem_read(CORE + 0x170, 8))[0]]
        elif i in (3, 11, 13): args = [x[0], x[1]]
        elif i == 4: args = [x[0], x[1], x[2] & 0xffffffff, x[3]]
        elif i == 5: args = x[:6]; extra = bytes(uc.mem_read(x[5], 16)) + bytes(48); args[5] = 0
        elif i in (6, 7): args = [x[0], x[1] & 0xffffffff, x[2]]
        elif i == 8: args = [x[0]]; r = x[0] + 0x1000
        elif i == 9: args = [x[0], x[1] & 0xffffffff, x[2], x[3]]
        elif i == 10: args = [x[0], x[1] & 0xffffffff, x[2] & 0xffffffff, x[3] & 0xffffffff, x[4]]
        elif i == 12: args = [x[0], x[1] & 0xffffffff]
        elif i == 14: args = [x[0], x[1], x[2]]
        elif i == 15: args = [x[0], x[1]]
        args = (list(args) + [0] * 6)[:6]
        st['log'].append(struct.pack('<I6Q', i, *args) + extra)
    uc.reg_write(UC_ARM64_REG_X0, r)
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
for a in BL: uc.hook_add(UC_HOOK_CODE, hook, begin=a, end=a)
uc.hook_add(UC_HOOK_CODE, hook, begin=STUBS, end=STUBS + 0x100)

def rb(rng, n): return bytes(rng.getrandbits(8) for _ in range(n))
FMT_ROWS = 0x100   # format indices drawn (b[output +0xb8] is a byte)
FMT_A = [img[0x83f47b44 + 0x15 * k + 0xa - B] for k in range(FMT_ROWS)]

def rfloat(rng):
    if rng.random() < 0.15:
        return struct.unpack('<f', struct.pack('<I', rng.choice([0, 0x80000000, 0x7f800000, 0xff800000, 0x7fc00000, 0x7f800001, 1])))[0]
    return rng.choice([1.0, 8.0, 0.5, rng.uniform(-4, 4)])

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 3000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    seen = set()
    for _ in range(n):
        ch = []
        put = lambda a, b: ch.append((a, bytes(b)))
        put(GPTR, struct.pack('<Q', G))
        g = bytearray(0xb00)
        struct.pack_into('<Q', g, 0x78, PCHAIN)
        g[0xaa8] = rng.getrandbits(8)
        struct.pack_into('<I', g, 0x1c0, rng.randrange(1, 4)); struct.pack_into('<Q', g, 0x1c8, CORE)
        put(G, g)
        put(CORE, bytes(0x1268))
        # [PCHAIN+0x750] = PCHAIN+0x10, [PCHAIN+0x10+8] = PCHAIN+0x20, [PCHAIN+0x20+0x10] = PROG
        pc = bytearray(0x760)
        struct.pack_into('<Q', pc, 0x750, PCHAIN + 0x10)
        struct.pack_into('<Q', pc, 0x18, PCHAIN + 0x20)
        struct.pack_into('<Q', pc, 0x30, PROG)
        put(PCHAIN - 0x0, pc[:0x40]); put(PCHAIN + 0x750, pc[0x750:0x758])
        prog = bytearray(0x48)
        struct.pack_into('<I', prog, 0x38, rng.choice([0, 1, 2, 3, 4, 5, 6, 6, 6, rng.getrandbits(32)]))
        struct.pack_into('<Q', prog, 0x40, SLOTS)
        put(PROG, prog)
        slots = bytearray(0x60)
        for k in range(6):
            struct.pack_into('<i', slots, 0x10 * k, -1 if rng.random() < 0.15 else rng.choice([0x10 * k, rng.getrandbits(32) - (1 << 31)]))
        put(SLOTS, slots)
        put(CTX + 0xd8, struct.pack('<Q', CMD))
        put(CMD, bytes(0x20))
        fmt = rng.randrange(FMT_ROWS)
        if rng.random() < 0.5:
            want = rng.choice([0, 1, 2, 3])
            c = [k for k in range(FMT_ROWS) if FMT_A[k] == want]
            if c: fmt = rng.choice(c)
        o = bytearray(0xc0)
        struct.pack_into('<H', o, 0x40, rng.choice([0, 1, 2, 256, 260, rng.getrandbits(16)]))
        o[0x49] = rng.choice([0, 1, 1, 9, rng.getrandbits(8)]); o[0xb8] = fmt
        put(OUT, o)
        iv = bytearray(rb(rng, 0xc0))
        struct.pack_into('<H', iv, 0x40, rng.choice([0, 1, 260, 2080, rng.getrandbits(16)]))
        struct.pack_into('<i', iv, 0x68, -1)
        put(INP, iv)
        sv = bytearray(0xf0); struct.pack_into('<i', sv, 0x68, -1); put(SCR, sv)
        put(UBO - 0x100, struct.pack('<Q', UBO))
        put(UBO, struct.pack('<Q', 0) * 7 + struct.pack('<Q', rng.getrandbits(40)) + bytes(0x38) + struct.pack('<Q', rng.getrandbits(40)))
        put(FLAG, bytes(0x20))
        put(PFN, b''.join(struct.pack('<Q', STUBS + 0x10 * i) for i in range(len(PROCS))))
        put(PS - 0x100, struct.pack('<Q', PS))
        ps = bytearray(0x1500)
        nv = rng.randrange(NVB + 1)
        struct.pack_into('<I', ps, 0x13d0, nv); struct.pack_into('<Q', ps, 0x13d8, VBUFS)
        put(PS, ps)
        vb = bytearray(0x2000)
        for i in range(NVB):
            struct.pack_into('<Q', vb, 8 * i, 0 if rng.random() < 0.2 else VBUFS + 0x100 + 0x200 * i)
            struct.pack_into('<I', vb, 0x100 + 0x200 * i + 0x120, rng.getrandbits(32))
        put(VBUFS, vb)
        put(DRAW - 0x100, struct.pack('<Q', DRAW))
        dr = bytearray(0x500)
        struct.pack_into('<II', dr, 0x4b0, rng.getrandbits(32), rng.getrandbits(32))
        struct.pack_into('<I', dr, 0x4d8, rng.choice([0, 6, rng.getrandbits(32)]))
        put(DRAW, dr)
        put(DEV - 0x100, struct.pack('<Q', DEV))
        dv = bytearray(0xa00); struct.pack_into('<I', dv, 0x9cc, rng.getrandbits(32)); put(DEV, dv)
        put(DTA - 0x100, struct.pack('<Q', DTA))
        s = rfloat(rng)
        uc.mem_write(DATA, bytes(DSIZE))
        for a, b in ch: uc.mem_write(a, b)
        uc.mem_write(STK, b'\xa5' * 0x10000)
        st['log'] = []
        uc.reg_write(UC_ARM64_REG_SP, SP)
        uc.reg_write(UC_ARM64_REG_X0, CTX); uc.reg_write(UC_ARM64_REG_X1, OUT); uc.reg_write(UC_ARM64_REG_X2, INP)
        uc.reg_write(UC_ARM64_REG_X30, RET)
        uc.reg_write(UC_ARM64_REG_V0, struct.unpack('<I', struct.pack('<f', s))[0])
        uc.ctl_flush_tb()
        uc.emu_start(FN, RET, count=200000)
        assert uc.reg_read(UC_ARM64_REG_PC) == RET, hex(uc.reg_read(UC_ARM64_REG_PC))
        seen.add((FMT_A[fmt], tuple(e[0] for e in (struct.unpack_from('<I', l) for l in st['log']))))
        out.write(struct.pack('<I', len(ch)))
        for a, b in ch: out.write(struct.pack('<QI', a, len(b)) + b)
        out.write(struct.pack('<fI', s, len(st['log'])) + b''.join(st['log']))
    print(len(seen), 'distinct (format byte, id sequence) shapes', file=sys.stderr)

main()
