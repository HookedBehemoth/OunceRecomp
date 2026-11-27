# Runs the engine's sun_shadow_record_refit f_807318b0 under unicorn on the cases of
# ../sun_shadow_lispsm_fit/emu.py (loaded from there: the same image setup, records, bodies, light views and
# projections, [[g_84ca5858]]; sun_shadow_lispsm_fit and cascade_planes_build native), with this test's record
# fields: the fit byte R+0x614 mostly 1 (else 0, 2 or random: no write), the plane count R+0x490 0..30, negative or
# random, the planes R+0x494.. random, and the light view's row 2 sometimes zero, tiny, huge (infinite length) or NaN.
# uc.ctl_flush_tb() before every run; the stop pc asserted.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/sun_shadow_record_refit/emu.py <cases.bin> [n] [seed]
# File: as sun_shadow_lispsm_fit's (host.cpp reads the region before and after).
import importlib.util, os, random, struct, sys

spec = importlib.util.spec_from_file_location(
    'lispsm_emu', os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'sun_shadow_lispsm_fit', 'emu.py'))
E = importlib.util.module_from_spec(spec)
spec.loader.exec_module(E)

def prep(mem):
    rng = E.rng
    mem[0x614] = rng.choice([1, 1, 1, 1, 0, 2, rng.getrandbits(8)])
    struct.pack_into('<i', mem, 0x490, rng.choice([0, 0, 1, 3, 6, 12, 23, 24, 25, 30, -1, rng.getrandbits(32) - (1 << 31)]))
    if rng.random() < 0.5:
        struct.pack_into('<96I', mem, 0x494, *[E.rf(2.0) for _ in range(96)])
    r = rng.random()
    if r < 0.05: struct.pack_into('<3I', mem, 0x178, 0, 0, 0)
    elif r < 0.1: struct.pack_into('<3I', mem, 0x178, *[E.fb(rng.uniform(-1e-13, 1e-13)) for _ in range(3)])
    elif r < 0.15: struct.pack_into('<3I', mem, 0x178, *[E.fb(rng.uniform(-3e38, 3e38)) for _ in range(3)])
    elif r < 0.18: struct.pack_into('<I', mem, 0x178 + 4 * rng.randrange(3), rng.choice(E.SPECIAL))

E.ENTRY, E.PREP = 0x807318b0, prep
n = int(sys.argv[2]) if len(sys.argv) > 2 else 2000
E.rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
E.cover([(0x807318b0, 74)])                                       # sun_shadow_record_refit
with open(sys.argv[1], 'wb') as out:
    out.write(struct.pack('<I', n))
    for _ in range(n): out.write(E.case())
E.report()
