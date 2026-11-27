# The two Python halves of hr/port/tests/replay.sh (run from the repository root, with work/venv's unicorn):
#
#   replay.py engine <function> <snapdir> <outdir> [--call x0=..,x1=..,s0=..]
#       runs the engine's function from the snapshot under unicorn (work/handover/tools/snap_load.py) to its return
#       and writes to <outdir>: regs.bin (the entry registers the host's adapter reads), calls.bin (the hooked
#       callees' calls, functions.py), engine.bin (every byte that differs from the snapshot after the run, outside
#       the function's stack frame) and engine.txt (the coverage and the counts). --call starts at the function's
#       entry with these registers instead of the snapshot's pc (the snapshot's memory and sp: a call the game did
#       not make, on its state).
#   replay.py compare <function> <snapdir> <outdir>
#       reads host.bin (the host's dirty pages) and compares the bytes either side changed, bitwise; prints the
#       differences by address and struct field, and the summary line replay.sh puts in results.tsv.
import os, struct, subprocess, sys
sys.dont_write_bytecode = True   # (no __pycache__ in the tree)

sys.path.insert(0, 'work/handover/tools')
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import snap_load
from functions import FUNCTIONS
from unicorn import UC_HOOK_BLOCK, UC_HOOK_MEM_WRITE
from unicorn.arm64_const import *

PAGE = snap_load.PAGE
STACK = 1 << 20   # (the bytes below an entry sp that are the frame of the function or a callee: not compared)


def _x(uc, i): return uc.reg_read(UC_ARM64_REG_X0 + i) if i < 29 else uc.reg_read((UC_ARM64_REG_X29, UC_ARM64_REG_X30)[i - 29])
def _q(uc, i): v = uc.reg_read(UC_ARM64_REG_Q0 + i); return v & (1 << 64) - 1, v >> 64
def _reg(uc, name):
    if name == 'sp': return uc.reg_read(UC_ARM64_REG_SP)
    k, i = name[0], int(name[1:])
    return _x(uc, i) if k == 'x' else _q(uc, i)[0] & (0xffffffff if k == 's' else (1 << 64) - 1)


def _blob(b): return struct.pack('<I', len(b)) + b


def image_original(s):
    """The image's bytes as snap_load maps them (image.bin overlaid with the snapshot's live image pages)"""
    size = (s.image_size + PAGE - 1) & ~(PAGE - 1)
    img = bytearray(open(snap_load.IMAGE_BIN, 'rb').read())
    img += bytes(size - len(img)) if len(img) < size else b''
    del img[size:]
    for a in range(0, size, PAGE):
        for l in s.layers:
            p = l.page(s.image_mem + a)
            if p is not None:
                img[a:a + PAGE] = p if p else bytes(PAGE)
                break
    return img


def engine(fn, snapdir, out, call):
    cfg = FUNCTIONS[fn]
    s = snap_load.Snapshot(snapdir)
    names = {}
    calls, active = [], []

    def host_call(name, work):
        def f(snap, uc):
            c = dict(name=name, x=[_x(uc, i) for i in range(8)], d=[_q(uc, i)[0] for i in range(8)],
                     sp=uc.reg_read(UC_ARM64_REG_SP), ins=[], w=[])
            work(snap, uc)
            c['rx'] = [_x(uc, 0), _x(uc, 1)]
            c['rq'] = [_q(uc, i) for i in range(4)]
            if not any(k.get('rec') for k in active): calls.append(c)
        return f
    for sym, name in cfg.get('host', {}).items():
        snap_load.HOST_BY_SYMBOL[sym] = host_call(name, HOST_WORK[name])

    uc = s.unicorn()
    if call:
        if s.pc != cfg['entry']: s.pc = cfg['entry']
        uc.reg_write(UC_ARM64_REG_PC, cfg['entry'])
        for kv in call.split(','):
            k, v = kv.split('=')
            v = int(v, 0)
            if k[0] == 'x': uc.reg_write(UC_ARM64_REG_X0 + int(k[1:]) if int(k[1:]) < 29 else (UC_ARM64_REG_X29, UC_ARM64_REG_X30)[int(k[1:]) - 29], v)
            elif k[0] in 'sdq': uc.reg_write(UC_ARM64_REG_Q0 + int(k[1:]), v)
            else: raise SystemExit('replay.py: --call: unknown register ' + k)
    elif s.pc != cfg['entry']:
        raise SystemExit('replay.py: the snapshot is at pc %#x, %s is %#x (give --call)' % (s.pc, fn, cfg['entry']))
    sp0 = uc.reg_read(UC_ARM64_REG_SP)
    with open(os.path.join(out, 'regs.bin'), 'wb') as f:
        f.write(struct.pack('<31Q', *[_x(uc, i) for i in range(31)]) + struct.pack('<Q', sp0))
        for i in range(32): f.write(struct.pack('<QQ', *_q(uc, i)))
        f.write(struct.pack('<Q', uc.reg_read(UC_ARM64_REG_FPCR)))
    img0 = bytes(s._img_keep)

    lo, hi = cfg['range']
    hooks = cfg.get('hooks', {})
    reached = set()
    written = []   # (every engine store: (address, size); for the written-bytes count)

    census = {}   # (the function's direct callees: address -> calls)

    def recording(): return any(c.get('rec') for c in active)

    def on_block(uc, a, size, _):
        if lo <= a < hi: reached.update(range(a, min(a + size, hi), 4))
        if active:
            c = active[-1]
            if a == c['lr'] and uc.reg_read(UC_ARM64_REG_SP) == c['sp'] or a == snap_load.SENTINEL:
                active.pop()
                if c.get('rec'):
                    c['rx'] = [_x(uc, 0), _x(uc, 1)]
                    c['rq'] = [_q(uc, i) for i in range(4)]
                    ws = [(wa, n) for wa, n in c['w'] if not (c['sp'] - STACK <= wa < c['sp'])]
                    c['w'] = [(wa, bytes(uc.mem_read(wa, n))) for wa, n in ws]
                return
        sp, lr = uc.reg_read(UC_ARM64_REG_SP), _x(uc, 30)
        if a in hooks and not recording():
            name, ins = hooks[a]
            c = dict(name=name, x=[_x(uc, i) for i in range(8)], d=[_q(uc, i)[0] for i in range(8)],
                     sp=sp, lr=lr, w=[], rec=True)
            c['ins'] = [(int(r[1:]), bytes(uc.mem_read(_reg(uc, r), n)) if _reg(uc, r) else b'') for r, n in ins]
            calls.append(c)
            active.append(c)
            if len(active) == 1: census[a] = census.get(a, 0) + 1
        elif not active and not (lo <= a < hi) and lo <= lr < hi:
            census[a] = census.get(a, 0) + 1
            active.append(dict(sp=sp, lr=lr))

    def on_write(uc, acc, a, n, v, _):
        written.append((a, n))
        for c in reversed(active):
            if c.get('rec'): c['w'].append((a, n)); break
    uc.hook_add(UC_HOOK_BLOCK, on_block)
    uc.hook_add(UC_HOOK_MEM_WRITE, on_write)
    ret = s.run_to_return(uc, count=cfg.get('count', 500000000))

    with open(os.path.join(out, 'calls.bin'), 'wb') as f:
        f.write(struct.pack('<I', len(calls)))
        for c in calls:
            f.write(_blob(c['name'].encode()) + struct.pack('<8Q8QQ', *c['x'], *c['d'], c['sp']))
            f.write(struct.pack('<I', len(c['ins'])))
            for r, b in c['ins']: f.write(struct.pack('<I', r) + _blob(b))
            f.write(struct.pack('<2Q', *c['rx']) + b''.join(struct.pack('<QQ', *q) for q in c['rq']))
            f.write(struct.pack('<I', len(c['w'])))
            for wa, b in c['w']: f.write(struct.pack('<Q', wa) + _blob(b))

    # (the bytes that differ from the snapshot: the lazily mapped pages, then the image (one buffer, two addresses))
    changed = {}
    for p in sorted(s.mapped):
        o = s.page(p)
        if o is None: continue   # (a page of host code pointers)
        n = bytes(uc.mem_read(p, PAGE))
        if n != o:
            for i in range(PAGE):
                if n[i] != o[i] and not (sp0 - STACK <= p + i < sp0): changed[p + i] = n[i]
    img1 = bytes(s._img_keep)
    if img1 != img0:
        for p in range(0, len(img0), PAGE):
            if img0[p:p + PAGE] != img1[p:p + PAGE]:
                for i in range(p, p + PAGE):
                    if img0[i] != img1[i]: changed[s.image_mem + i] = img1[i]
    with open(os.path.join(out, 'engine.bin'), 'wb') as f:
        for a in sorted(changed): f.write(struct.pack('<QB', a, changed[a]))
    wset = set()
    for a, n in written:
        if not (sp0 - STACK <= a < sp0):
            if s.image_base <= a < s.image_base + s.image_size: a += s.image_mem - s.image_base
            wset.update(range(a, a + n))
    with open(os.path.join(out, 'written.bin'), 'wb') as f:
        for a in sorted(wset): f.write(struct.pack('<Q', a))
    unreached = sorted(set(range(lo, hi, 4)) - reached)
    runs = []
    for a in unreached:
        if runs and runs[-1][1] == a: runs[-1][1] = a + 4
        else: runs.append([a, a + 4])
    with open(os.path.join(out, 'engine.txt'), 'w') as f:
        f.write('return: x0 %#x\n' % ret)
        f.write('coverage: %d / %d\n' % (len(reached), (hi - lo) // 4))
        f.write('unreached: %s\n' % ' '.join('%#x..%#x' % (a, b) for a, b in runs))
        labels = {}
        for line in open('games/oot/labels.txt'):
            t = line.split()
            if len(t) >= 2 and all(ch in '0123456789abcdef' for ch in t[0]): labels[int(t[0], 16)] = t[1]
        f.write('callees: %s\n' % ', '.join('%#x %s %d%s' % (a, labels.get(a, ''), n, ' (hook)' if a in hooks else '')
                                           for a, n in sorted(census.items())))
        f.write('engine: %d bytes written outside its frame, %d changed; %d hooked calls (%s)\n' %
                (len(wset), len(changed), len(calls), ', '.join('%s %d' % (n, sum(c['name'] == n for c in calls))
                                                              for n in sorted({c['name'] for c in calls}))))
    print(open(os.path.join(out, 'engine.txt')).read(), end='')


# The work of the host (HLE) functions functions.py names (a fixed tick: both sides see the same value)
def _tick(snap, uc): uc.reg_write(UC_ARM64_REG_X0, 0x123456789)
HOST_WORK = {'os_get_system_tick': _tick}


# ---- compare --------------------------------------------------------------------------------------------------------

_layouts = {}
def layout(typ, header):
    """[(offset, size, path)] of the type's leaf fields from clang's record layout, and its size"""
    if typ in ('float', 'uint32_t', 'int32_t'): return [(0, 4, '')], 4
    if typ in ('uint8_t', 'int8_t'): return [(0, 1, '')], 1
    if typ in ('uint16_t', 'int16_t'): return [(0, 2, '')], 2
    if typ in ('uint64_t', 'int64_t', 'double'): return [(0, 8, '')], 8
    if typ in _layouts: return _layouts[typ]
    src = '#include <cstdint>\n#include "%s"\nint replay_layout_probe = sizeof(%s);\n' % (header, typ)
    r = subprocess.run(['clang++', '-std=c++20', '-Ihr', '-fsyntax-only', '-Xclang', '-fdump-record-layouts',
                        '-x', 'c++', '-'], input=src, capture_output=True, text=True)
    # the type's own dump: "*** Dumping AST Record Layout" then "  0 | struct ns::T" then fields "  off |   type name"
    fields, size, cur, stack = [], 0, None, []
    want = typ.split('::')[-1]
    for line in r.stdout.splitlines():
        if line.startswith('*** Dumping AST Record Layout'): cur = None; stack = []; continue
        if '|' not in line or 'sizeof=' in line:
            if cur is not None and 'sizeof=' in line and size == 0:
                size = int(line.split('sizeof=')[1].split(',')[0])
                _layouts[typ] = (fields, size)
                return fields, size
            continue
        off, rest = line.split('|', 1)
        off = off.strip()
        if ':' in off: off = off.split(':')[0]   # (bit-fields)
        depth = (len(rest) - len(rest.lstrip())) // 2
        rest = rest.strip()
        if cur is None:
            if rest.split()[-1].split('::')[-1] == want: cur = typ
            continue
        if cur is None: continue
        parts = rest.split()
        name = parts[-1]
        stack[depth - 1:] = [name]
        fields.append((int(off), depth, '.'.join(stack[:depth])))
    _layouts[typ] = (fields, size)
    return fields, size


def field_name(fields, off):
    best = None
    for o, d, p in fields:   # (the deepest field starting at or before off)
        if o <= off and (best is None or o > best[0] or o == best[0] and d > best[1]): best = (o, d, p)
    return '%s+%#x' % (best[2], off - best[0]) if best and off != best[0] else (best[2] if best else '+%#x' % off)


def compare(fn, snapdir, out, seed):
    cfg = FUNCTIONS[fn]
    s = snap_load.Snapshot(snapdir)
    img = image_original(s)
    def orig_page(p):
        if s.image_mem <= p < s.image_mem + s.image_size: return bytes(img[p - s.image_mem:p - s.image_mem + PAGE])
        return s.page(p)
    regs = open(os.path.join(out, 'regs.bin'), 'rb').read()
    x = struct.unpack_from('<31Q', regs)
    sp0, = struct.unpack_from('<Q', regs, 31 * 8)
    eng = {}
    raw = open(os.path.join(out, 'engine.bin'), 'rb').read()
    for a, v in struct.iter_unpack('<QB', raw): eng[a] = v
    eng_stored = set(struct.unpack('<%dQ' % (os.path.getsize(os.path.join(out, 'written.bin')) // 8), open(os.path.join(out, 'written.bin'), 'rb').read()))
    hb = open(os.path.join(out, 'host.bin'), 'rb').read()
    host, hpages, o = {}, {}, 0
    while o < len(hb):
        p, = struct.unpack_from('<Q', hb, o)
        hpages[p] = hb[o + 8:o + 8 + PAGE]
        o += 8 + PAGE
    for p, n in hpages.items():
        orig = orig_page(p)
        if orig is None: continue
        for i in range(PAGE):
            if n[i] != orig[i]: host[p + i] = n[i]
    page_cache = {}
    def orig_byte(a):
        k = a & ~(PAGE - 1)
        if k not in page_cache: page_cache[k] = orig_page(k)
        p = page_cache[k]
        return p[a & (PAGE - 1)] if p is not None else None
    wset = [a for a, in struct.iter_unpack('<Q', open(os.path.join(out, 'written.bin'), 'rb').read())]
    written = len(wset)
    # (the bytes either side changed, and every byte the engine stored: its value after the run either side; a byte
    # the engine stored on a page the port never wrote is a difference even when the value was already there)
    every = sorted(set(eng) | set(host) | set(wset))
    diffs = []
    for a in every:
        o = orig_byte(a)
        e, h = eng.get(a, o), host.get(a, o)
        if e != h: diffs.append((a, e, h, 'engine only' if h == o else 'port only' if e == o else 'both'))
        elif a not in host and (a & ~(PAGE - 1)) not in hpages and a in eng_stored:
            diffs.append((a, e, h, 'engine stored, the port never wrote the page'))

    # (the objects a difference is named in)
    objs = []
    def addr(expr):
        if expr.startswith('['):
            r, off = expr[1:-1].split('+', 1)
            base = x[int(r[1:])] + sum(int(t, 0) for t in off.split('+'))
            return struct.unpack('<Q', s.read(base, 8))[0]
        return x[int(expr[1:])]
    for label, expr, typ, header in cfg.get('objects', []):
        try: a = addr(expr)
        except Exception: continue
        if a: objs.append((a, label, typ, header))
    objs.sort()
    def name(a):
        best = None
        for o in objs:
            if o[0] <= a: best = o
        if best is None: return '?'
        base, label, typ, header = best
        try: fields, size = layout(typ, header)
        except Exception: return '%s+%#x' % (label, a - base)
        off = a - base
        if size and off >= size: return '%s[%d].%s' % (label, off // size, field_name(fields, off % size)) if fields else '%s+%#x' % (label, off)
        return '%s.%s' % (label, field_name(fields, off)) if fields else '%s+%#x' % (label, off)

    hook_differ = 0
    hp = os.path.join(out, 'host.txt')
    hooklines = [l for l in open(hp).read().splitlines() if l.startswith('hook ')] if os.path.exists(hp) else []
    hook_differ = len(hooklines)
    runs = []
    for a, e, h, k in diffs:
        if runs and runs[-1][0] + len(runs[-1][1]) == a and runs[-1][3] == k:
            runs[-1][1].append(e); runs[-1][2].append(h)
        else: runs.append([a, [e], [h], k])
    for a, e, h, k in runs[:60]:
        hx = lambda v: ''.join('%02x' % b if b is not None else '..' for b in reversed(v))
        print('differ %#x +%d (%s): %s: engine %s port %s' % (a, len(e), k, name(a), hx(e), hx(h)))
    if len(runs) > 60: print('... %d more runs' % (len(runs) - 60))
    for l in hooklines[:40]: print(l)
    print('compared: %d bytes (%d changed by the engine, %d by the port; the engine wrote %d outside its frame); '
          '%d differ in %d runs (engine only %d, port only %d, both %d, stored on a page the port never wrote %d); %d hook differences' %
          (len(every), len(eng), len(host), written, len(diffs), len(runs), sum(d[3] == 'engine only' for d in diffs),
           sum(d[3] == 'port only' for d in diffs), sum(d[3] == 'both' for d in diffs), sum(d[3].startswith('engine stored') for d in diffs), hook_differ))
    print('summary\t%d\t%d' % (len(every), len(diffs) + hook_differ))


if __name__ == '__main__':
    import argparse
    ap = argparse.ArgumentParser()
    ap.add_argument('mode', choices=('engine', 'compare'))
    ap.add_argument('function'), ap.add_argument('snapdir'), ap.add_argument('out')
    ap.add_argument('--call')
    a = ap.parse_args()
    if a.function not in FUNCTIONS: raise SystemExit('replay.py: no function %s in functions.py' % a.function)
    if a.mode == 'engine': engine(a.function, a.snapdir, a.out, a.call)
    else: compare(a.function, a.snapdir, a.out, None)
