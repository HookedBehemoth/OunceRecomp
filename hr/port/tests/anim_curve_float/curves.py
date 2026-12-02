# Random animation curves for the tests that evaluate them (anim_curve_float, model_anim_objs)
import struct

def make(emu, rng, integer, target=0):
    """a curve's 0x30 bytes, its frames and keys in the arena; also its first and last frame. The frames are halves of
    integers at most, so a turn around the curve is exact in floats."""
    pick = rng.choice
    ft, kt, pre, post = rng.randrange(3), rng.randrange(3), rng.randrange(4), rng.randrange(4)
    cached = rng.getrandbits(1)
    ct = rng.randrange(4, 8) if integer else rng.randrange(4 if cached else 3)
    if integer and cached and ct == 4: kt = 0     # (a fused value would be cut off to an integer: test anim_curve_int)
    scaled = cached and ft and rng.getrandbits(1)
    nk = rng.randrange(2, 12)
    start = pick([0, 0, rng.randrange(0, 40)]) if ft == 2 else pick([0, rng.randrange(0, 40), -rng.randrange(1, 30)])
    frames = [start]
    for _ in range(nk - 1): frames.append(frames[-1] + rng.randrange(1, 9))
    end, fscale = frames[-1], 1.0
    if scaled:
        fscale = pick([1.0, 0.5, 2.0])
        fb = struct.pack('<%d%s' % (nk, 'H' if ft == 1 else 'B'), *[x - start for x in frames])
        end = start + (end - start) * fscale
    elif ft == 0: fb = struct.pack('<%df' % nk, *frames)
    elif ft == 1: fb = struct.pack('<%dh' % nk, *[32 * x + (rng.randrange(31) if 0 < i < nk - 1 else 0) for i, x in enumerate(frames)])
    else: fb = bytes(frames)
    if cached and ct == 2: nk = int(end - start) + 1     # (a key a frame)
    big = pick([1.0, 30.0, 900.0])
    words = struct.pack('<128f', *[rng.uniform(-big, big) for _ in range(128)])
    raw = bytes(rng.getrandbits(8) for _ in range(0x200))
    if integer: keys = words if cached and not (ct == 6 or (ct == 4 and kt)) else raw
    elif kt == 0 or (cached and ct == 2): keys = words
    else: keys = (struct.pack('<ff', rng.uniform(-.1, .1), rng.uniform(-3, 3)) + raw[8:]) if cached and ct == 0 else raw
    flags = ft | kt << 2 | ct << 4 | pre << 8 | post << 12 | rng.getrandbits(1) << 15 | (0x4000 | (0x400 if scaled else 0) if cached else 0)
    b = struct.pack('<QQHHIff', emu.new(fb.ljust(0x40, b'\x7f')), emu.new(keys), flags, nk, target, start, end)
    if cached: b += struct.pack('<ffff', fscale, rng.uniform(-2, 2), rng.uniform(-90, 90), rng.uniform(-40, 40))
    elif integer: b += struct.pack('<fiiI', 1.0, rng.randrange(-1000, 1000), rng.randrange(-50, 50), 0)
    else: b += struct.pack('<ffff', pick([1.0, rng.uniform(-3, 3)]), pick([0.0, rng.uniform(-90, 90)]), rng.uniform(-40, 40), 0.0)
    return b, start, end
