# Runs the engine's texture_mip_chain_draw 0x809f13a0 (f_809f13a0) whole under unicorn on random targets (+0x40 w,
# +0x42 h, +0x44 d, +0x49 levels, +0x4a type, +0x10 the barrier word) and writes the cases with the engine's event log
# for host.cpp, which compares hr/port/terrain/normalmap_draw.cpp tera_mip_levels with it. pacibsp / retab patched; every
# callee a logging stub: f_8028c7b0 (the render target over the texture: its +0x70 descriptor word set to -1),
# libc_memcpy (done), f_802a2bf0, draw_state_blend, draw_viewport_scissor (logs the rect words +8..+0x14), f_802aa8f0,
# draw_set_render_targets, the five draw functions (log their s0 / s1 / w3 / w4 and the render target's level +0xde /
# layer +0xdc and the view's LOD pair +0xd0 / +0xd4), the render target's vfunc +0x28 (one per layer: logs level,
# layer and the LOD pair) and nvnCommandBufferBarrier through its pfn slot. The target's descriptor word +0x68 is -1 and
# the viewport mode word [g_84cb4c38] 0 (no swap), so no descriptor or mutex path runs.
# Usage (repository root):
#   work/venv/bin/python -I hr/port/tests/terrain_mip_levels/emu.py <cases.bin> [n] [seed]
# File: u32 n, then per case: u16 w, h, d, u8 levels, u8 pad, u16 type, u32 word10, u32 devflags, u32 events, then per
# event u32 id, u32 v[7] (id 1 barrier {bits}; 2 viewport {x, y, w, h words}; 3..7 draw f_809f1bf0, f_83558d70,
# f_83558c80, f_83558e50, f_83558f40 {s0, s1, w3, w4, level, layer, lod min}; 8 layer end {level, layer, lod min,
# lod max}).
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
FN, FN_END = 0x809f13a0, 0x809f1bf0
img = bytearray(open(IMG, 'rb').read())
for a in range(FN, FN_END, 4):
    w = struct.unpack_from('<I', img, a - B)[0]
    if w == 0xd503237f: struct.pack_into('<I', img, a - B, 0xd503201f)    # pacibsp
    if w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)    # retab
DATA, DSIZE = 0x10000000, 0x10000
TGT, CTX, CMD, DEV, MODE, VT, PFN = (0x10000000, 0x10001000, 0x10001100, 0x10002000, 0x10003000, 0x10004000,
                                     0x10005000)
STK, STUBS = 0x20000000, 0x20100000
GOT = {0x84ca9c70: VT - 0x10, 0x84ca2d60: DEV - 0x100, 0x84cb4c38: MODE, 0x84cadaa8: PFN}
for a, v in GOT.items(): struct.pack_into('<Q', img, a - B, v)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
uc.mem_map(DATA, DSIZE); uc.mem_map(STK, 0x10000); uc.mem_map(STUBS, 0x1000)
uc.mem_write(STUBS, struct.pack('<I', 0xd65f03c0) * 0x400)
SP, RET = STK + 0x8000, STUBS + 0x800
VFN, BARRIER = STUBS + 0x100, STUBS + 0x200
DRAWS = {0x809f1bf0: 3, 0x83558d70: 4, 0x83558c80: 5, 0x83558e50: 6, 0x83558f40: 7}
PLAIN = [0x802a2bf0, 0x802a2fc0, 0x802aa8f0, 0x80265760]
VIEWPORT, RT, MEMCPY = 0x802a46e0, 0x8028c7b0, 0x8572f020

st = {}
f32 = lambda r: struct.unpack('<I', struct.pack('<f', struct.unpack('<f', struct.pack('<I', r & 0xffffffff))[0]))[0]
def u32(a): return struct.unpack('<I', uc.mem_read(a, 4))[0]
def ev(i, *v): st['log'].append(struct.pack('<I7I', i, *((list(v) + [0] * 7)[:7])))

def hook(uc, a, sz, ud):
    x = [uc.reg_read(getattr(arm64_const, f'UC_ARM64_REG_X{k}')) for k in range(6)]
    sp = uc.reg_read(UC_ARM64_REG_SP)
    if a == RT:
        uc.mem_write(x[0], bytes(0x100)); uc.mem_write(x[0] + 0x70, struct.pack('<i', -1))
    elif a == MEMCPY:
        uc.mem_write(x[0], bytes(uc.mem_read(x[1], x[2])))
    elif a == VIEWPORT:
        ev(2, *(u32(x[0] + 8 + 4 * k) for k in range(4)))
    elif a in DRAWS:
        s = [uc.reg_read(UC_ARM64_REG_S0), uc.reg_read(UC_ARM64_REG_S1)]
        rt = sp + 0x1a8   # the caller's render target (its frame: the callee has not moved sp)
        ev(DRAWS[a], s[0] & 0xffffffff, s[1] & 0xffffffff, x[3] & 0xffffffff, x[4] & 0xffffffff,
           uc.mem_read(rt + 0xde, 1)[0], struct.unpack('<H', uc.mem_read(rt + 0xdc, 2))[0], u32(x[1] + 0xd0))
    elif a == VFN:
        rt = sp + 0x1a8
        ev(8, uc.mem_read(rt + 0xde, 1)[0], struct.unpack('<H', uc.mem_read(rt + 0xdc, 2))[0], u32(sp + 0x180),
           u32(sp + 0x184))
    elif a == BARRIER:
        ev(1, x[1] & 0xffffffff)
    elif a not in PLAIN:
        return
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
for a in [RT, MEMCPY, VIEWPORT, VFN, BARRIER] + list(DRAWS) + PLAIN: uc.hook_add(UC_HOOK_CODE, hook, begin=a, end=a)
def bad(uc, *a): return False
uc.hook_add(UC_HOOK_MEM_UNMAPPED, bad)

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 3000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    for _ in range(n):
        w = rng.choice([0, 1, 2, 3, 256, 260, 1024, rng.getrandbits(16), rng.randrange(1, 64)])
        h = rng.choice([0, 1, 2, 5, 256, 260, 1024, rng.getrandbits(16), rng.randrange(1, 64), w])
        d = rng.choice([0, 1, 2, 6, 12, 13, rng.randrange(1, 40), rng.getrandbits(16) & 0x3f])
        levels = rng.choice([0, 1, 2, 3, 5, 9, 12, rng.randrange(1, 18), rng.getrandbits(8) & 0x1f, 34, 40])
        typ = rng.choice(list(range(12)) + [rng.getrandbits(16)])
        w10 = rng.choice([0, 0, 1, rng.getrandbits(32)])
        dev = rng.getrandbits(32)
        uc.mem_write(DATA, bytes(DSIZE))
        t = bytearray(0xc0)
        struct.pack_into('<I', t, 0x10, w10)
        struct.pack_into('<HHH', t, 0x40, w, h, d)
        t[0x49] = levels
        struct.pack_into('<H', t, 0x4a, typ)
        struct.pack_into('<i', t, 0x68, -1)
        uc.mem_write(TGT, bytes(t))
        uc.mem_write(CTX + 0xd8, struct.pack('<Q', CMD))
        uc.mem_write(DEV - 0x100, struct.pack('<Q', DEV))
        uc.mem_write(DEV + 0x9cc, struct.pack('<I', dev))
        uc.mem_write(MODE, struct.pack('<I', 0))
        uc.mem_write(VT + 0x28, struct.pack('<Q', VFN))
        uc.mem_write(PFN, struct.pack('<Q', BARRIER))
        uc.mem_write(STK, b'\xa5' * 0x10000)
        st['log'] = []
        uc.reg_write(UC_ARM64_REG_SP, SP)
        uc.reg_write(UC_ARM64_REG_X0, TGT); uc.reg_write(UC_ARM64_REG_X1, CTX)
        uc.reg_write(UC_ARM64_REG_X30, RET)
        uc.ctl_flush_tb()
        uc.emu_start(FN, RET, count=5000000)
        assert uc.reg_read(UC_ARM64_REG_PC) == RET, hex(uc.reg_read(UC_ARM64_REG_PC))
        out.write(struct.pack('<HHHBBHII', w, h, d, levels, 0, typ, w10, dev))
        out.write(struct.pack('<I', len(st['log'])) + b''.join(st['log']))

main()
