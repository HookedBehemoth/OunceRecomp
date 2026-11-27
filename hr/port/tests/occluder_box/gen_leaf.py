# Transplants the leaf functions as callable symbols: cull_frustum_aabb, cull_submesh_next_visible, cascade_box_test.
import capstone, re, sys
img = open('work/re/oot/export/image.bin', 'rb').read(); B = 0x80000000
fns = [('e_frustum', 0x80029240, 0x800292e8), ('e_next', 0x800a8120, 0x800a83e4), ('e_cascade', 0x836225e0, 0x83622778)]
md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)
out = ['.text']
for name, s, e in fns:
    out += ['.global ' + name, '.p2align 2', name + ':']
    have = set(a for a, *_ in md.disasm_lite(img[s - B:e - B], s))
    for a, sz, mn, op in md.disasm_lite(img[s - B:e - B], s):
        out.append('L_%08x:' % a)
        m = re.search(r'#0x([0-9a-f]+)$', op)
        if mn == 'adr':
            t = int(m.group(1), 16); r = op.split(',')[0]
            out += ['  movz %s, #0x%x' % (r, t & 0xffff), '  movk %s, #0x%x, lsl #16' % (r, t >> 16)]; continue
        br = mn in ('b', 'bl', 'cbz', 'cbnz', 'tbz', 'tbnz') or mn.startswith('b.')
        if br and m:
            t = int(m.group(1), 16)
            if t not in have: raise SystemExit('exit %x' % t)
            op = op[:m.start()] + 'L_%08x' % t
        out.append('  %s %s' % (mn, op))
open(sys.argv[1], 'w').write('\n'.join(out) + '\n')
