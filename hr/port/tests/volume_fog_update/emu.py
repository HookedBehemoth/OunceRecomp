# Runs the engine's volume_fog_update 0x80491580 under unicorn, with f_831fadc0, the two packs and math_mtx44_inverse from
# the image. powf, exp2f and memmove are computed here; the thread slots and the core's number are logged. A wait on a ring
# fails the run: there is one thread.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/volume_fog_update/emu.py <cases.bin> [n] [seed]
import math, struct, sys
sys.path.insert(0, 'hr/port/tests')
from arena import *
emu = Emu(((0x80491580, 0x80492364),),
          code=((0x831fadc0, 0x831faf60), (0x803b1910, 0x803b1a1c), (0x803b1a20, 0x803b1c10), (0x802a5b60, 0x802a5e20)))
G_PLAYER, G_GSYS, G_TIMER, G_MODE, G_CORESLOT = 0x84e5e258, 0x84e41668, 0x84eb4b20, 0x84eb7dd8, 0x84e9f7ac
G_THREADS, G_REGISTRY, G_HISTORY = 0x84eb0d90, 0x84e9f668, 0x84eb7648
def powf():
    try: v = f32(math.pow(bf(emu.s(0)), bf(emu.s(1))))
    except (ValueError, OverflowError): v = float('nan')
    emu.set_s(0, fb(v))
def exp2f(): emu.set_s(0, fb(f32(2.0 ** bf(emu.s(0)))))
def memmove():
    n = emu.x(2)
    if n: emu.uc.mem_write(emu.x(0), bytes(emu.uc.mem_read(emu.x(1), n)))
emu.on(0x83c61d10, powf); emu.on(PLT_EXP2F, exp2f); emu.on(0x83c623f0, memmove)
emu.on(0x83c61e50, lambda: None)   # (the ring's notify)
T_TLS, T_CORE = 6, 7
def tls():
    r = emu.tls.get(emu.x(0) & 0xffffffff, 0); emu.log(T_TLS, emu.x(0) & 0xffffffff, r); return r
emu.on(0x83c61cf0, tls)
def core():
    r = emu.rng.randrange(8); emu.log(T_CORE, r); return r
emu.on(0x83c61f60, core)

def floats(n, r): return struct.pack('<%df' % n, *(emu.rng.uniform(-r, r) for _ in range(n)))
def timer():
    rng, b = emu.rng, emu.rnd(0x1c8)
    for o in (0, 8, *range(0x20, 0x140, 0x30), *range(0x28, 0x140, 0x30)): struct.pack_into('<f', b, o, rng.choice([0.5, 1.0, 2.0, 3.0]))
    struct.pack_into('<I', b, 0x1c4, rng.choice([0, 1, 1, 1]))
    jobs = emu.rnd(0x70); ids = [0x100 + i for i in range(6)]
    struct.pack_into('<6I', jobs, 0x20, *ids); struct.pack_into('<I', jobs, 0x68, 0x200)
    system = emu.rnd(0x458); struct.pack_into('<Q', system, 0x80, emu.new(jobs) if rng.random() < 0.9 else 0); struct.pack_into('<I', system, 0x450, 0x300)
    registry = emu.rnd(0x50); struct.pack_into('<I', registry, 0x48, 11)
    thread = emu.rnd(0xd8)
    struct.pack_into('<I', thread, 0xa8, rng.choice([*ids, 0x200, 0x300, 0x300, 0x400])); struct.pack_into('<I', thread, 0xd0, rng.choice([0x10] * 8 + [0x11, 0]))
    emu.tls = {11: emu.new(thread) if rng.random() < 0.9 else 0, 12: rng.choice([0, 1, 2, 3, 4, 5, 6, 7, 8])}
    return [emu.new(b), emu.new(system), emu.new(registry)], rng.choice([12, 12, 13])
def fog_set():
    rng, b = emu.rng, emu.rnd(0x74)
    for o in range(7): b[o] = rng.choice([0, 1, 1, 2, 3])
    struct.pack_into('<27f', b, 8, *(rng.choice([0.0, 1.0, rng.random(), rng.uniform(-3, 3)]) for _ in range(27)))
    return bytes(b)
def record():
    rng, b = emu.rng, emu.rnd(0xb8)
    # (few values, so that the sort's later keys decide)
    struct.pack_into('<24f', b, 0, *(rng.choice([-2.0, 0.0, 3.0]) for _ in range(24)))
    struct.pack_into('<f', b, 0x60, rng.choice([1.0, 8.0, rng.uniform(0, 100)]))
    for o in (0x70, 0x71, 0x72): b[o] = rng.choice([0, 1, 2])
    struct.pack_into('<17f', b, 0x74, *(rng.uniform(-9, 9) for _ in range(17)))
    return bytes(b) + fog_set() + fog_set()
def ring(items):
    rng = emu.rng
    cap = rng.choice([c for c in (4, 8, 64) if c >= len(items)])
    read = rng.choice([0, 5, 0xfffffffe, rng.randrange(1 << 40)])
    s = bytearray(emu.rnd(16 * cap))
    for i in range(cap):
        struct.pack_into('<QQ', s, 16 * ((read + i) & (cap - 1)), items[i] if i < len(items) else 0, read + i + (1 if i < len(items) else 0))
    return struct.pack('<iIQQQQ', cap, 0, emu.new(s), read, read + len(items), 0)
def rotation():
    rng = emu.rng; v = [rng.gauss(0, 1) for _ in range(4)]; n = math.sqrt(sum(a * a for a in v)); w, x, y, z = (a / n for a in v)
    return [[1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)], [2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)],
            [2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)]]
def case(rng, out):
    emu.begin(rng)
    frame, slot = timer()
    for a, v in zip((G_TIMER, G_THREADS, G_REGISTRY), frame): emu.put(a, 'Q', v)
    emu.put(G_CORESLOT, 'I', slot)
    gsys = emu.rnd(0x500); gsys[0x46c:0x470] = floats(1, 3); gsys[0x478:0x484] = floats(3, 3); gsys = emu.new(gsys)
    mode = emu.rnd(0x28); struct.pack_into('<I', mode, 0x20, rng.choice([0, 1, 1, 2])); mode = emu.new(mode)
    history = emu.rnd(0x498); history[0x490] = rng.choice([0, 0, 0, 1, 2, 0xfd]); history = emu.new(history)
    light = emu.rnd(0x1b0); light[0x128:0x138] = floats(4, 2); struct.pack_into('<f', light, 0x178, rng.uniform(0, 60))
    light[0x198:0x1a4] = rng.choice([floats(3, 1), floats(3, 1), struct.pack('<3f', 0, 0, 0), floats(3, 1e-15), floats(3, 3e19)])
    scene = emu.rnd(0xdb0)
    owner = 0
    if rng.random() < 0.85:
        cascades = emu.rnd(0x7408)
        for i in range(30): struct.pack_into('<f', cascades, 0x6f54 + 16 * i, rng.uniform(0, 10)) if i < 27 else None
        owner = emu.rnd(0x20); struct.pack_into('<Q', owner, 0x18, emu.new(cascades)); owner = emu.new(owner)
    struct.pack_into('<Q', scene, 0x9a8, emu.new(light)); struct.pack_into('<Q', scene, 0xb28, owner)
    struct.pack_into('<f', scene, 0xda8, rng.uniform(-4, 6))
    player = emu.rnd(0x1f0); struct.pack_into('<Q', player, 0x1e8, emu.new(scene)); player = emu.new(player)
    for a, v in zip((G_PLAYER, G_GSYS, G_MODE, G_HISTORY), (player, gsys, mode, history)): emu.put(a, 'Q', v)
    emu.uc.mem_write(DATA + 8, q(*frame, slot, player, gsys, mode, history))
    # the areas
    pool = emu.alloc(0x1a0 * 40)
    for i in range(40): emu.uc.mem_write(pool + 0x1a0 * i, record())
    free = list(range(40)); rng.shuffle(free)
    live = [pool + 0x1a0 * free.pop() for _ in range(rng.choice([0, 1, 2, 5, 30, 32]))]
    new = [pool + 0x1a0 * free.pop() for _ in range(rng.choice([0, 0, 1, 3, 4]))]
    gone = [a for a in rng.sample(live, min(len(live), rng.choice([0, 0, 1, 3])))]
    if rng.random() < 0.1: gone.append(pool + 0x1a0 * free[0])
    capacity = rng.choice([32, 32, len(live), max(len(live), 4)])
    f = emu.rnd(0x1300)
    f[0x18] = rng.choice([0, 1, 1, 1, 1, 1, 2]); f[0x19] = rng.choice([0, 1, 1])
    struct.pack_into('<i', f, 0x1c, rng.choice([0, 0, 0, 1, 2, -1])); f[0x1a:0x1c] = bytes(2); f[0x20:0x24] = bytes((rng.choice([0, 1, 2]), rng.choice([0, 1, 2]), 0, 0))
    struct.pack_into('<Ii', f, 0x24, rng.choice([0, 2, 3, 1, 2]), rng.choice([0, 1, 2, -1, -2, -5]))
    f[0xc88:0xc8c] = floats(1, 90); f[0xc90:0xe30] = record()
    for i in range(5): f[0xe30 + 0x74 * i:0xe30 + 0x74 * (i + 1)] = fog_set()
    f[0x1078:0x10a0] = ring(new); f[0x10a0:0x10c8] = ring(gone)
    struct.pack_into('<iiQQQ', f, 0x10c8, len(live), capacity, emu.new(q(*(live + [0] * (40 - len(live))))), pool, rng.randrange(1000) << 32 | rng.randrange(40))
    near = rng.choice([0.5, 1, 4, 4, 5, 30])
    rot, pos = rotation(), [rng.uniform(-50, 50) for _ in range(3)]
    prev = [p + rng.uniform(-near, near) for p in pos]
    def view(at): return [v for r in rot for v in r + [-sum(a * b for a, b in zip(r, at))]]
    f[0x10e8:0x1128] = struct.pack('<16f', *view(prev), 0, 0, 0, 1); f[0x1128:0x1168] = floats(16, 5)
    a, b = floats(3, 5), floats(3, 5)
    f[0x1168:0x1174] = floats(3, 5); f[0x1180:0x118c] = a; f[0x118c:0x1198] = b
    f[0x1174:0x1180] = rng.choice([a, b, a[:4] + b[4:8] + a[8:], a[:8] + b[8:], b[:8] + a[8:], floats(3, 5)])
    f[0x1198:0x11a4] = floats(3, 50)
    struct.pack_into('<3f', f, 0x11a4, rng.uniform(0, 0.3), rng.uniform(0.4, 1.1), rng.uniform(0.5, 1))
    struct.pack_into('<5f', f, 0x11b0, *(rng.uniform(-4, 6) for _ in range(5)))
    struct.pack_into('<f', f, 0x11c4, rng.choice([5, 20, 50.0]))
    f[0x11c8:0x1250] = emu.block(0x39e0)
    f[0x1258:0x1268] = struct.pack('<4f', rng.choice([0, 0.005, 1, 3]), rng.uniform(10, 300), rng.choice([0, 0.5, 1.0, rng.random()]), rng.uniform(0, 10))
    f[0x1268] = rng.choice([0, 0, 1, 2]); f[0x126c:0x1270] = floats(1, 2)
    f[0x1277] = rng.choice([0, 1]); f[0x1278:0x129c] = floats(9, 3)
    ctx = emu.rnd(0x39e0)
    # (only floats and zeros, as the engine keeps it: some of it stays as it is)
    ctx = bytearray(floats(0xe78, 5))
    ctx = emu.new(ctx); struct.pack_into('<Q', f, 0x1250, ctx)
    camera = emu.rnd(0x480); camera[0:0x30] = struct.pack('<12f', *view(pos)); camera[0x30:0x60] = floats(12, 5); camera[0x1a8:0x1e8] = floats(16, 3)
    v = emu.rnd(0x20); struct.pack_into('<Q', v, 0x18, emu.new(camera))
    model = emu.rnd(0x3b48); struct.pack_into('<f', model, 0x3b40, rng.choice([0.0, 1.0, 1.0, -1.0]))
    emu.run(out, 0, 0x80491580, [emu.new(f), emu.new(model), emu.new(v)])
main(case, emu.report, 1000)
