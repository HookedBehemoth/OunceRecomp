"""agl shader archive (.sharcb, magic BAHS, version 11) reader: programs, their option variations, stage binaries and
the reflection each stage record carries (uniform blocks, uniforms with offsets, samplers, attributes).

    work/venv/bin/python -I tools/dump/sharcb.py <file.sharcb> [--program NAME] [--key STAGEKEY] [--dump DIR]

The archives live inside Lib/{agl,gsys,Terrain}/*_resource.*.sarc.zs and Shader/ApplicationPackage.*.sarc.zs
(AglShader.sharcb, FoliageShader.sharcb); unpack those with tools/dump/sarc.py first (docs/graphics/sharcb.md). Layout:

  header   +0x00 "BAHS", +0x04 u32 11, +0x08 u32 file size, +0x14 u32 data start D, +0x18 u32 code blob size,
           +0x1c u32 code blob start B; +0x150 the string pool (NUL-terminated names; reflection refers to them by
           offset from +0x150)
  D+0x150  u32 program table offset (from D+0x150), u32 stage count; stage records from D+0x158
  stage    u32 record bytes, u32 kind (0 vertex, 1 fragment, 3 compute, 4 task, 5 mesh), u32, u32,
           u64 code offset in the blob, u32 control bytes (0xd8), s32 control section (from record+0x10),
           then the reflection lists (below); a record whose control is shared points backwards
  programs u32 table bytes, u32 count; each {u32 bytes, u32 name bytes, u32 kinds (a bit per stage kind), u32 first
           stage, name, u32 options bytes, u32 option count, options {u32 bytes, u32 name bytes, u32 value count,
           u32 ?, name, values (NUL-terminated strings)}, ...}
  A program's variations are its run of stages up to the next program's first stage, one stage per kind bit each.
  Variation v selects option values in mixed radix with the last option varying fastest (checked on hdr_compose: the
  tonemap FS is variation 1920 = BLOOM_COMPOSE 2, TONEMAPPING 1, the rest 0, which its code matches; first-fastest
  contradicts it).
  Reflection: from record+0x24, six lists {u32 count, u32 offset from record+0x10, u32 0}: uniform blocks
  ({name, 0, location L -> c(3+L), size}), storage buffers (four words), attributes / varyings ({name, 0, location}),
  uniforms ({name, 0, byte offset in its block}), samplers ({name, 0, location L -> c2 + 0x20 + 8L}), images ({name,
  0, location}); names are string-pool offsets. A uniform's block is not recorded: the uniforms come block by block in
  the blocks' order, each block's in offset order, and only those the stage uses (blocks() places a name where the single-block
  stages put it, else splits where the offset goes back or passes the block's size; a struct array's [0] shares its
  offset with its first member).

Stage keys are the renderer's code keys (tools/dump/pass_manifest.py code_key: FNV-1a over the 0xd8 control bytes then
the code area up to the control's +0x44), so a manifest program's stage codes find their archive entry directly.
"""
import argparse
import os
import struct
import sys

_HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:] = [p for p in sys.path if os.path.abspath(p or '.') != _HERE] + [_HERE]

KINDS = {0: 'vertex', 1: 'fragment', 2: 'geometry', 3: 'compute', 4: 'task', 5: 'mesh'}
POOL = 0x150


def fnv1a(data, h=0xcbf29ce484222325):
    for x in data:
        h = ((h ^ x) * 0x100000001b3) & 0xFFFFFFFFFFFFFFFF
    return h


def code_key(ctl, code):
    end = struct.unpack_from('<I', ctl, 0x44)[0]
    return fnv1a(code[:end] if end <= len(code) else code, fnv1a(ctl[:0xd8]))


class Sharcb:
    def __init__(self, data):
        assert data[:4] == b'BAHS', data[:4]
        self.d = d = data
        self.version = struct.unpack_from('<I', d, 4)[0]
        self.base, self.blob_size, self.blob = struct.unpack_from('<III', d, 0x14)
        table, count = struct.unpack_from('<II', d, self.base + 0x150)
        self.stages = []
        at = self.base + 0x158
        for i in range(count):
            step, kind, _, _ = struct.unpack_from('<4I', d, at)
            off, cbytes, rel = struct.unpack_from('<QIi', d, at + 16)
            c = at + 16 + rel
            ctl = d[c:c + 0xd8]
            end = struct.unpack_from('<I', ctl, 0x44)[0]
            code = d[self.blob + off:self.blob + off + end]
            self.stages.append(dict(index=i, at=at, bytes=step, kind=KINDS.get(kind, kind), control=ctl, code=code,
                                    key='%016x' % code_key(ctl, code), words=struct.unpack_from('<%dI' % (step // 4), d, at)))
            at += step
        t = table + self.base + 0x150
        _, n = struct.unpack_from('<II', d, t)
        at = t + 8
        self.programs = []
        for _ in range(n):
            size, nlen, kinds, first = struct.unpack_from('<4I', d, at)
            name = d[at + 16:at + 16 + nlen].split(b'\0')[0].decode()
            o = at + 16 + nlen
            obytes, ocount = struct.unpack_from('<II', d, o)
            opts, p = [], o + 8
            for _ in range(ocount):
                ob, onl, nv, _ = struct.unpack_from('<4I', d, p)
                strs = d[p + 16:p + ob].split(b'\0')
                opts.append((strs[0].decode(), [s.decode() for s in strs[1:1 + nv]]))
                p += ob
            self.programs.append(dict(name=name, kinds=kinds, width=max(1, bin(kinds).count('1')), first=first, options=opts))
            at += size
        order = sorted(self.programs, key=lambda p: p['first'])
        for i, p in enumerate(order):
            p['last'] = order[i + 1]['first'] if i + 1 < len(order) else len(self.stages)
            p['variations'] = (p['last'] - p['first']) // p['width']

    def string(self, off):
        a = POOL + off
        return self.d[a:self.d.find(b'\0', a)].decode('latin1')

    def program_of(self, stage_index):
        for p in self.programs:
            if p['first'] <= stage_index < p['last']:
                return p, (stage_index - p['first']) // p['width']
        return None, None

    def variation_options(self, program, v):
        """Option values of variation v: mixed radix, the LAST option varying fastest (checked on hdr_compose: variation
        1920 of the frame's tonemap decodes to BLOOM_COMPOSE 2, TONEMAPPING 1, the rest 0, which its code shows)"""
        out = {}
        for name, values in reversed(program['options']):
            n = max(1, len(values))
            out[name] = values[v % n] if values else None
            v //= n
        return dict(reversed(list(out.items())))

    def lists(self, stage):
        """The stage's six reflection lists as (name, word, word, ...) tuples (the layout in the module doc)"""
        w = stage['words']
        out = {}
        for k, i, width in (('blocks', 9, 4), ('storage', 12, 4), ('attributes', 15, 3), ('uniforms', 18, 3),
                            ('samplers', 21, 3), ('images', 24, 3)):
            n, off = w[i], w[i + 1]
            a = (0x10 + off) // 4
            out[k] = [(self.string(w[a + width * j]),) + tuple(w[a + width * j + 1:a + width * (j + 1)]) for j in range(n)]
        return out

    def known_blocks(self):
        """Each uniform name's blocks (name, size) in the stages that have a single block (where its block is certain)"""
        if not hasattr(self, '_known'):
            self._known = {}
            for st in self.stages:
                ls = self.lists(st)
                if len(ls['blocks']) != 1: continue
                for u in ls['uniforms']:
                    self._known.setdefault(u[0], set()).add((ls['blocks'][0][0], ls['blocks'][0][3]))
        return self._known

    def blocks(self, stage):
        """The stage's uniform blocks: {name, location, size, members [(name, offset)]}. The uniforms come in the
        blocks' order; a name the single-block stages place in exactly one of the blocks still ahead moves to it, else a
        uniform starts the next block where the offset goes back or passes the block's size"""
        ls = self.lists(stage)
        blocks = [dict(name=n, location=loc, size=size, members=[]) for n, _, loc, size in ls['blocks']]
        known = self.known_blocks() if len(blocks) > 1 else {}
        k, prev = 0, None
        for name, _, off in ls['uniforms']:
            ahead = [j for j in range(k, len(blocks)) if (blocks[j]['name'], blocks[j]['size']) in known.get(name, ())]
            if len(ahead) == 1:
                k = ahead[0]
            else:
                if prev is not None and (off < prev[1] or (off == prev[1] and not prev[0].endswith('[0]'))):
                    k += 1
                while k < len(blocks) and off >= blocks[k]['size']:
                    k += 1
            if k < len(blocks): blocks[k]['members'].append((name, off))
            prev = (name, off)
        return blocks

    def reflection(self, stage):
        """Name references in a stage record: (name, the two words after it). For the records checked, uniform blocks
        appear as (block name, slot, size?), uniforms as (name, block, byte offset), samplers as (name, 0, location)."""
        w = stage['words']
        out = []
        for i in range(8, len(w) - 2):
            o = w[i]
            if 0x10 <= o < self.base - POOL and self.d[POOL + o - 1] == 0:
                s = self.string(o)
                if len(s) >= 2 and s[0].isalpha() and all(c.isalnum() or c in '_[]' for c in s):
                    out.append((s, w[i + 1], w[i + 2]))
        return out


def print_blocks(s, program=None, block=None, merged=None):
    """Each block of each program (or one), its members merged over the variations: a member a variation does not use
    is missing from that variation's list, so a block's members are the union. With block: that block only, merged over
    every program that declares it (into merged, printed by the caller)."""
    for p in s.programs:
        if program and p['name'] != program: continue
        if block is None: merged = {}
        for st in s.stages[p['first']:p['last']]:
            for b in s.blocks(st):
                if block is not None and b['name'] != block: continue
                m = merged.setdefault(b['name'], dict(location=b['location'], sizes=set(), members={}))
                m['sizes'].add(b['size'])
                for name, off in b['members']:
                    m['members'].setdefault(name, set()).add(off)
                m.setdefault('programs', set()).add(p['name'])
        if block is None: print_merged(merged, p['name'])


def print_merged(merged, owner):
    for bname, m in merged.items():
        print('%s %s location %d size %s' % (owner, bname, m['location'], '/'.join('%#x' % x for x in sorted(m['sizes']))))
        for name, offs in sorted(m['members'].items(), key=lambda x: (min(x[1]), not x[0].endswith(']'))):
            print('  +%-8s %s' % ('/'.join('%#x' % o for o in sorted(offs)), name))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('file')
    ap.add_argument('--program')
    ap.add_argument('--key', action='append', default=[])
    ap.add_argument('--index', action='store_true', help='file is a folder: every stage key of every .sharcb under it, as TSV (key, file, program, variation, kind)')
    ap.add_argument('--blocks', action='store_true', help="each uniform block's members with their offsets (with --program: of all its variations; else of every program)")
    ap.add_argument('--block', help='with --blocks: only this block, merged over every program (file or folder) that declares it')
    ap.add_argument('--dump', help='write each selected stage as <key>.bin (control + code, the seed format)')
    a = ap.parse_args()
    if a.index:
        for top, _, names in sorted(os.walk(a.file)):
            for n in sorted(names):
                if n.endswith('.sharcb'):
                    f = os.path.join(top, n)
                    s = Sharcb(open(f, 'rb').read())
                    for st in s.stages:
                        p, v = s.program_of(st['index'])
                        print('%s\t%s\t%s\t%s\t%s' % (st['key'], os.path.relpath(f, a.file), p['name'] if p else '?', v, st['kind']))
        return
    if a.blocks and a.block:
        merged = {}
        files = [os.path.join(t, n) for t, _, ns in sorted(os.walk(a.file)) for n in sorted(ns) if n.endswith('.sharcb')] \
            if os.path.isdir(a.file) else [a.file]
        archives = [Sharcb(open(f, 'rb').read()) for f in files]
        known = {}
        for s in archives:   # (a name's block as any archive's single-block stages give it)
            for name, bs in s.known_blocks().items(): known.setdefault(name, set()).update(bs)
        for s in archives:
            s._known = known
            print_blocks(s, a.program, a.block, merged)
        for m in merged.values(): print('# programs:', ', '.join(sorted(m['programs'])))
        print_merged(merged, os.path.basename(a.file.rstrip('/')))
        return
    s = Sharcb(open(a.file, 'rb').read())
    if a.blocks:
        print_blocks(s, a.program)
        return
    if not a.program and not a.key:
        for p in s.programs:
            print('%-40s kinds %#x stages %d-%d variations %d options %s' % (p['name'], p['kinds'], p['first'], p['last'],
                  p['variations'], ', '.join('%s(%d)' % (n, len(v)) for n, v in p['options'])))
        return
    for st in s.stages:
        p, v = s.program_of(st['index'])
        if (a.key and st['key'] not in a.key) or (a.program and (not p or p['name'] != a.program)):
            continue
        print('stage %d %s key %s program %s variation %d' % (st['index'], st['kind'], st['key'], p['name'] if p else '?', v))
        print('  options', s.variation_options(p, v))
        for name, x, y in s.reflection(st):
            print('  %-40s %#x %#x' % (name, x, y))
        if a.dump:
            os.makedirs(a.dump, exist_ok=True)
            open(os.path.join(a.dump, st['key'] + '.bin'), 'wb').write(st['control'] + st['code'])


if __name__ == '__main__':
    main()
