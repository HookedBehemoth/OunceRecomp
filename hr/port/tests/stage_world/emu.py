# Runs the engine's f_8083b100 under unicorn with the name's getter and its $parent walk from the image. Stubbed: the casts
# (the result is [object+8]). Logged: the mutex calls, the resource's name, the state's reload, the world's selection.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/stage_world/emu.py <cases.bin> [n] [seed]
import struct, sys
sys.path.insert(0, 'hr/port/tests')
from arena import *
emu = Emu(((0x8083b100, 0x8083b248), (0x8083f640, 0x8083f69c)), code=((0x80839a90, 0x80839b40), (0x80839480, 0x80839530)))
imgq = lambda a: struct.unpack_from('<Q', emu.img, a - B)[0]
DEFAULT = imgq(0x84c9e618)
S_CAST = emu.stub(lambda: emu.u64(emu.x(0) + 8))
def text(p): return bytes(emu.uc.mem_read(p, 8))
emu.on(0x83c62460, lambda: emu.log(1, emu.x(0))); emu.on(0x83c62470, lambda: emu.log(2, emu.x(0)))
def name():
    p, n = emu.u64(emu.x(1)), emu.u32(emu.x(1) + 8)
    emu.log(3, emu.x(0), n, text(p)[0], emu.uc.mem_read(p + n - 1, 1)[0])
emu.on(0x80cb1480, name)
emu.on(0x80efd180, lambda: emu.log(4, emu.x(0), emu.u32(emu.x(0) + 0x10)))
emu.on(0x803edb40, lambda: emu.log(5, emu.x(0), 1 if emu.x(1) == DEFAULT else 0, 0 if emu.x(1) == DEFAULT else emu.u64(emu.x(1))))
for gd in (0x84df44c8, 0x84e5e1b8): emu.uc.mem_write(gd, b'\x01')
emu.uc.mem_write(imgq(0x84c9e840), b'\x01')

def header(b, parents):
    rng = emu.rng
    struct.pack_into('<QQ', b, 0, emu.vt, rng.choice([1] * 6 + [0]))
    struct.pack_into('<QQ', b, 0x10, 0, 0)
    if not parents or rng.random() < 0.1: return
    gen = rng.getrandbits(32)
    obj = emu.new(q(emu.vt, rng.choice(parents + parents + [0])))
    blk = emu.new(struct.pack('<QII', rng.choice([obj, obj, obj, 0]), 0, gen if rng.random() < 0.9 else gen ^ 1))
    struct.pack_into('<QQI', b, 0x10, rng.choice([1, 1, 1, 0]), blk, gen)
def case(rng, out):
    emu.begin(rng)
    emu.vt = emu.vtable(v0=S_CAST)
    buffer_size = rng.choice([1, 2, 8, 0x40])
    buffer = emu.new(emu.rnd(0x48))
    made = []
    for _ in range(rng.choice([1, 2, 3])):
        b = emu.rnd(0x3d8); header(b, made)
        n = rng.choice([0, 0, 1, 5, 7, 8, 30])
        text_at = emu.new(bytes(rng.randrange(1, 256) for _ in range(n)) + bytes(8))
        struct.pack_into('<Q', b, 0x290, rng.choice([text_at, text_at, text_at, text_at, buffer]))
        b[0x372] = rng.choice([0, 1, 1]); made.append(emu.new(b))
    resource = emu.rnd(0x168); struct.pack_into('<Q', resource, 0x150, made[-1])
    handle = emu.new(q(emu.new(resource)))
    mgr = bytearray(rng.randbytes(0x4090)); struct.pack_into('<Qi', mgr, 0x9a8, buffer, buffer_size)
    emu.run(out, 0, 0x8083b100, [emu.new(mgr), handle])
main(case, emu.report, 2000)
