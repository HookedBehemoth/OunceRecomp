"""The terrain tile meshes (the grids: zoo/render/terrain.cpp; the hiatus seams: docs/graphics/terrain.md "The seams the zoo does not draw"): the generator, checked against a capture's 'I'/'V' records.

work/venv/bin/python -I tools/dump/terrain_mesh.py <run> <prog> <index addr> <vertex addr> <N>
    e.g. terrain_mesh_kokiri c03eaa16b910a708 0x15e797640 0x15e27b740 32
"""
import sys, os, numpy as np
HERE = os.path.dirname(os.path.abspath(__file__))
# (bd.py, the capture reader, stays with the captures' tools in work/handover/tools)
sys.path.insert(0, HERE); sys.path.insert(0, os.path.join(HERE, '..', '..', 'work', 'handover', 'tools'))

def grid_vertices(N, band=6):
    """(x, z) in 0..N, in the game's order: column bands (the first 7 columns, then 6 more each), each band row-major."""
    order, c0 = [], 0
    while c0 < N + 1:
        cols = range(c0, min(c0 + band + (1 if c0 == 0 else 0), N + 1))
        order += [(x, z) for z in range(N + 1) for x in cols]
        c0 = cols[-1] + 1
    return order

def grid_indices(N, band=6):
    """u16 triangle-strip indices: per band of 6 cells and per cell row z, the strip (x,z),(x,z+1) for x = b0..b1; strips joined
    by two 0xffff (primitive restart)."""
    pos = {p: i for i, p in enumerate(grid_vertices(N, band))}
    out = []
    for b0 in range(0, N, band):
        for z in range(N):
            if out: out += [0xffff, 0xffff]
            for x in range(b0, min(b0 + band, N) + 1): out += [pos[(x, z)], pos[(x, z + 1)]]
    return out

def hiatus(axis, N=32):
    """the 66-vertex, 190-index seam strips: 33 pairs along one axis (u = i/32, the other coordinate 0 / 1); a separate
    4-index strip per segment, joined by two 0xffff. axis 'x' (tera_render_hiatus_x): vertices (i/32, 0), (i/32, 1),
    strip (i+1)a, (i)a, (i+1)b, (i)b; axis 'z': vertices (0, i/32), (1, i/32), strip i a, (i+1) a, i b, (i+1) b."""
    v, ix = [], []
    for i in range(N + 1):
        v += [(i / N, 0.0), (i / N, 1.0)] if axis == 'x' else [(0.0, i / N), (1.0, i / N)]
    for i in range(N):
        if ix: ix += [0xffff, 0xffff]
        a, b = 2 * i, 2 * i + 2
        ix += [b, a, b + 1, a + 1] if axis == 'x' else [a, b, a + 1, b + 1]
    return v, ix

if __name__ == '__main__':
    from bd import load, data
    run, prog, ia, va, N = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4], int(sys.argv[5])
    rows, B = load(run)
    rec = {(r['type'], r['addr']): r for r in rows if r['prog'] == prog and r['type'] in ('I', 'V')}
    ix = np.frombuffer(data(B, rec[('I', ia)]), '<u2').tolist()
    v = np.frombuffer(data(B, rec[('V', va)]), '<f4').reshape(-1, 2)
    if N in (16, 32):
        print('vertices match', [tuple(p) for p in (v * N).tolist()] == [(float(x), float(z)) for x, z in grid_vertices(N)],
              'indices match', ix == grid_indices(N))
    else:
        for axis in 'xz':
            hv, hi = hiatus(axis)
            print('hiatus', axis, 'vertices match', np.allclose(v, hv), 'indices match', ix == hi)
