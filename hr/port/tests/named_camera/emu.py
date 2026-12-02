# Runs the engine's FindNamedCamera functions (kind 0: by name 0x8035a0f0, kind 1: by the name's hash 0x83b17090) under
# unicorn, with murmur3_32 0x801939e0 from the image; the mutex calls are logged.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/named_camera/emu.py <cases.bin> [n] [seed]
import sys
sys.path.insert(0, 'hr/port/tests')
from arena import *
emu = Emu(((0x8035a0f0, 0x8035a240), (0x83b17090, 0x83b171d4)), code=((0x801939e0, 0x80193c00),))
emu.on(0x83c62460, lambda: emu.log(1, emu.x(0))); emu.on(0x83c62470, lambda: emu.log(2, emu.x(0)))
emu.on(0x83c62410, lambda: None)
import itertools
def murmur(b):
    M = 0xffffffff; h = 0
    rot = lambda x, r: ((x << r) | (x >> (32 - r))) & M
    for i in range(0, len(b) - 3, 4):
        k = struct.unpack_from('<I', b, i)[0] * 0xcc9e2d51 & M; k = rot(k, 15) * 0x1b873593 & M
        h = (rot(h ^ k, 13) * 5 + 0xe6546b64) & M
    t = b[len(b) & ~3:]
    if t:
        k = int.from_bytes(t, 'little') * 0xcc9e2d51 & M; h ^= rot(k, 15) * 0x1b873593 & M
    h ^= len(b); h ^= h >> 16; h = h * 0x85ebca6b & M; h ^= h >> 13; h = h * 0xc2b2ae35 & M
    return h ^ h >> 16
NAMES = [b'Main', b'Sub', b'Player', b'MiniMap', b'A', b'Photograph', b'Ui01', b'Demo_Camera7']

def case(rng, out):
    emu.begin(rng)
    name = rng.choice(NAMES); want = murmur(name)
    table = emu.alloc(0x140); used = rng.getrandbits(32)
    for i in range(32):
        if rng.random() < 0.6: continue
        n = rng.choice([0, 1, 2, 3, 5, 8])
        hs = [rng.getrandbits(32) for _ in range(n)]
        if n and rng.random() < 0.2: hs[rng.randrange(n)] = want
        if rng.random() < 0.9: hs.sort()
        p = emu.new(struct.pack('<%dI' % (n + 1), *hs, 0))
        g = emu.alloc(0x40)
        emu.put(g, 'IIQi', rng.choice([8, n, max(n - 1, 0)]), 0, p, rng.choice([n, n, n, -1]))
        emu.put(g + 0x38, 'I', rng.choice([rng.randrange(16), rng.randrange(16), 16, 0xffffffff, 0x80000000]))
        emu.put(table + 8 + 8 * i, 'Q', g)
    emu.put(table + 0x108, 'I', used)
    mgr = emu.new(emu.rnd(0x630))
    for i in range(16): emu.put(mgr + 0x30 + 0x18 * i + 0xc, 'i', rng.choice([rng.randrange(32)] * 4 + [-1, -2, 32, 31, 0]))
    for i in range(32): emu.put(mgr + 0x230 + 0x20 * i + 0x18, 'Q', mgr + i)
    g = emu.alloc(0x40); t = table if rng.random() < 0.95 else 0
    emu.put(g + 0x38, 'Q', t); emu.put(0x84eb50a8, 'Q', g); emu.put(DATA + 0x10, 'Q', t)
    s = emu.new(name + bytes(8))
    if rng.random() < 0.5: emu.run(out, 0, 0x8035a0f0, [mgr, emu.new(struct.pack('<Q', s))])
    else: emu.run(out, 1, 0x83b17090, [mgr, want])
main(case, emu.report, 2000)
