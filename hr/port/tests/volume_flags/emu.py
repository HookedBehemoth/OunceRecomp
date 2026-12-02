# Runs the engine's gfx_volume_flags_read 0x80b021e0 with 0x80b02a20, 0x80b02bf0, 0x80b027d0, 0x83330860 and 0x8332bee0 under
# unicorn. Logged: f_80b02db0 and the release filter (always refusing). An object's word +8 says which type it casts to.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/volume_flags/emu.py <cases.bin> [n] [seed]
import sys
sys.path.insert(0, 'hr/port/tests')
from arena import *
emu = Emu(((0x80b021e0, 0x80b027c8), (0x80b02a20, 0x80b02be4), (0x80b02bf0, 0x80b02dac), (0x83330860, 0x83330888)),
          code=((0x80b027d0, 0x80b02a20), (0x8332bee0, 0x8332bf90)))
imgq = lambda a: struct.unpack_from('<Q', emu.img, a - B)[0]
for g in (0x84cab920, 0x84cab940): emu.uc.mem_write(imgq(g), b'\x01')
TYPES = {imgq(0x84cab918): 1, imgq(0x84cab938): 2}
S_CAST = emu.stub(lambda: emu.x(0) if emu.u32(emu.x(0) + 8) == TYPES[emu.x(1)] else 0)
emu.on(0x80b02db0, lambda: emu.log(1, emu.x(0), emu.x(1)))
S_FILTER = emu.stub(lambda: (emu.log(2, emu.x(0), emu.x(1)), 0)[1])
KEYS = [0x77668456, 0xa111530f, 0x4e000d81, 0x552950d7, 0x8472bd33, 0xe3ca3043, 0x21a31b6a, 0x40048493]

def case(rng, out):
    emu.begin(rng); vt = emu.vtable(v0=S_CAST)
    def chain(n, size, kind, fill):
        objs = []
        for i in range(n):
            b = emu.rnd(size); struct.pack_into('<QII', b, 0, vt, kind, 0); fill(b)
            if objs:
                gen = rng.getrandbits(32); link = emu.new(struct.pack('<QII', rng.choice([objs[-1]] * 5 + [0]), 0, gen))
                struct.pack_into('<QQI', b, 0x10, rng.choice([1, 1, 1, 0]), rng.choice([link] * 5 + [0]), rng.choice([gen] * 5 + [gen ^ 1]))
            else: struct.pack_into('<QQI', b, 0x10, 0, 0, 0)
            objs.append(emu.new(b))
        return objs[-1]
    def ranges(b):
        struct.pack_into('<ff', b, 0x74, rng.choice([rng.uniform(-1, 5), rng.uniform(0, 5), float('nan')]), rng.uniform(0, 8))
        b[0x7c] = rng.choice([0, 1, 2]); b[0x7d] = rng.choice([0, 1, 2])
    light = lambda kind=2: chain(rng.choice([1, 2, 3]), 0x80, kind, ranges)
    def volume(b):
        struct.pack_into('<QQ', b, 0x178, light(rng.choice([2, 2, 3])), light())
        struct.pack_into('<ff', b, 0x18c, rng.uniform(-5, 5), rng.uniform(-5, 5))
        for o in (0x1b1, 0x1b4, 0x1b5, 0x1b9): b[o] = rng.choice([0, 1, 2])
    def resource(count):
        r = emu.rnd(0x168); struct.pack_into('<Q', r, 0x150, chain(rng.choice([1, 2, 3]), 0x1c0, 1, volume)); struct.pack_into('<I', r, 0x164, count); return emu.new(r)
    src = resource(rng.choice([1, 2, 7]))
    queue = emu.alloc(0x80); emu.put(queue + 0x18, 'Q', emu.new(q(emu.vtable(v20=S_FILTER), 0)))
    emu.put(imgq(0x84ca0448), 'Q', queue); emu.put(DATA + 0x10, 'Q', queue)
    n = rng.choice([1, 5, 8, 11, 16, 0]); slots = [(0, 0)] * n
    for k in rng.sample(KEYS + [rng.getrandbits(32) for _ in range(4)], rng.randrange(13)):
        if not n: break
        i = k % n
        for _ in range(n):
            if slots[i][0] == 0: slots[i] = (k, rng.getrandbits(32)); break
            i = (i + 1) % n
    if n and rng.random() < 0.3: slots[rng.randrange(n)] = (0, 0)   # (a gap in a run)
    m = emu.rnd(0xc0); struct.pack_into('<QII', m, 0xb0, emu.new(b''.join(struct.pack('<II', *s) for s in slots) or bytes(8)) if rng.random() < 0.93 else 0, 0, n)
    v = emu.rnd(0x210)
    struct.pack_into('<Q', v, 0x30, emu.new(m) if rng.random() < 0.9 else 0)
    struct.pack_into('<Q', v, 0x110, src); v[0x1e2] = rng.choice([0, 1, 1, 2])
    struct.pack_into('<Q', v, 0x1e8, rng.choice([0, resource(rng.choice([1, 1, 2, 5])), src]))
    emu.run(out, 0, 0x80b021e0, [emu.new(v)])
main(case, emu.report, 2500)
