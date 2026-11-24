"""Program selection: the shading model and program index the game picks for (material, shape, pass slot).

    work/venv/bin/python -I tools/dump/program_select.py select <file.bfres.zs> [--material NAME] [--slot S] [--weight N]
    work/venv/bin/python -I tools/dump/program_select.py check [--romfs DIR] [--jobs 8]
    work/venv/bin/python -I tools/dump/program_select.py drawn <run log> --models <list> [--index <reflect/index.json>]

The rules are docs/graphics/program-selection.md (gsys model_material_static_key_build 0x80451460,
shape_material_list_driver 0x80443000, g3d's key search):
- static key: every static option's default, then the material's options by name (unknown names / values ignored), then
  five gsys options from the render infos (RULES);
- dynamic key: gsys_weight = the shape's skin weight count, gsys_assign_type = the pass slot's type after the fallback
  chain (SLOTS, FALLBACK); other dynamic options default;
- the sets: "<model>_meshlet_taskmesh_override" / "<model>_meshlet_mesh_override" before the model itself when the
  material's gsys_meshlet_override render info asks for one; a slot takes the first set whose gsys_assign_type has its
  type, and falls back to the next set when no program matches.
For a meshlet override set the gsys_meshlet_* dynamic options come from runtime data (the shape resource +0x6a0) that
the files do not give: they are left free (every matching program is returned).

select: per material and shape, per slot: set, program index (or the candidates when free options remain).
check: every romfs Model/*.bfres.zs: shapes with an exact static range, and per slot shapes with a program.
drawn: a run's draw log (debug.drawlog) against the programs predicted for the models in --models (a bfres basename a
  line, e.g. from tools/shadercensus/shadermap.py scene). Drawn programs are joined to archive programs by their stages'
  code keys through pass_manifest.py's reflect index (work/graphics/manifest/reflect/index.json); a code-key set names
  every program sharing those binaries, so a draw matches when that set meets the prediction, and matches one to one
  when exactly one predicted program is in it.
"""
import argparse
import bisect
import collections
import glob
import json
import os
import re
import sys

_HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:] = [p for p in sys.path if os.path.abspath(p or '.') != _HERE] + [_HERE]
import bfsha  # noqa: E402
import bfres  # noqa: E402

SLOTS = ['material', 'zonly', 'zprepass', 'gbuffer', 'depth_silhouette', 'dilate', 'reflection', 'cubemap',
         'depthshadow', 'xlu_zprepass', 'visualize', 'user0', 'user1', 'user2', 'user3'] + ['dynamic%d' % i for i in range(8)]
FALLBACK = [23, 0, 1, 1, 1, 0, 7, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0]     # table 0x83f4ac78
MODE = {'opaque': 0, 'mask': 1, 'translucent': 2, 'custom': 3}
FACE = {'both': 0, 'front': 1, 'back': 2, 'none': 3}
FUNC = {n: i for i, n in enumerate(['never', 'less', 'equal', 'lequal', 'greater', 'nequal', 'gequal', 'always'])}
PASS = {'seal': 1, 'xlu_water': 2, 'reduced_buffer': 3}
# gsys_meshlet_override -> the set (model_material_shading_models_find 0x80450d50); k 0 "_override" is not tied to a
# render info and is not modelled
OVERRIDE = {'mesh': '%s_meshlet_mesh_override', 'taskmesh': '%s_meshlet_taskmesh_override',
            'computemesh': '%s_meshlet_mesh_override'}


def render_info(mat, name):
    v = mat['render_infos'].get(name)
    return v[0] if v else ''


def gsys_static(mat):
    """The five static options gsys writes after the material's own (they win)"""
    ri = lambda n: render_info(mat, n)
    return {'gsys_renderstate': MODE.get(ri('gsys_render_state_mode'), 0),
            'gsys_alpha_test_func': FUNC.get(ri('gsys_alpha_test_func'), 4),
            'gsys_alpha_test_enable': int(ri('gsys_alpha_test_enable') == 'true'),
            'gsys_pass': PASS.get(ri('gsys_pass'), 0),
            'gsys_display_face_type': FACE.get(ri('gsys_render_state_display_face'), 1)}


def _put(key, word, opt, c):
    key[word] = (key[word] & ~opt.mask) | ((c << opt.shift) & 0xffffffff)


class Model:
    """One shading model with its lookups"""
    def __init__(self, sm):
        self.sm = sm
        self.name = sm.name
        self.static = {o.name: o for o in sm.static_options}
        self.dynamic = {o.name: o for o in sm.dynamic_options}
        L = sm.static_key_len
        self.skeys = [tuple(k[:L]) for k in sm.keys]        # sorted (g3d_shading_model_find_program_range)
        at = self.dynamic.get('gsys_assign_type')
        self.assign_types = set(at.choices) if at else set()

    def static_key(self, mat):
        key = [0] * self.sm.static_key_len
        for o in self.sm.static_options:
            _put(key, o.word, o, o.default)
        for name, val in mat['options'].items():
            o = self.static.get(name)
            if o and val is not None and val in o.choices:
                _put(key, o.word, o, o.choices.index(val))
        for name, c in gsys_static(mat).items():
            o = self.static.get(name)
            if o:
                _put(key, o.word, o, c)
        return tuple(key)

    def range(self, skey):
        return bisect.bisect_left(self.skeys, skey), bisect.bisect_right(self.skeys, skey)

    def find(self, rng, want):
        """Programs in the static range whose dynamic options equal want's (options not in want: the default; the
        gsys_meshlet_* ones are free)"""
        sm, L = self.sm, self.sm.static_key_len
        fixed = []
        for o in sm.dynamic_options:
            if o.name.startswith('gsys_meshlet_'):
                continue
            v = want.get(o.name)
            c = o.choices.index(v) if v is not None and v in o.choices else o.default
            fixed.append((o, c))
        return [i for i in range(*rng) if all(o.choice_of(sm.keys[i], L) == c for o, c in fixed)]


class Selector:
    def __init__(self, archives):
        self.models = {}      # (archive, model name) -> Model
        for arc_name, path in archives.items():
            for sm in bfsha.load(path).models:
                self.models[(arc_name, sm.name)] = Model(sm)

    def sets(self, mat):
        a = mat.get('assign')
        if not a:
            return []
        out = []
        ov = OVERRIDE.get(render_info(mat, 'gsys_meshlet_override'))
        if ov and (a['archive'], ov % a['shading_model']) in self.models:
            out.append(self.models[(a['archive'], ov % a['shading_model'])])
        if (a['archive'], a['shading_model']) in self.models:
            out.append(self.models[(a['archive'], a['shading_model'])])
        return out

    def select(self, mat, weight, slot):
        """[(model, [program indices])] for one slot: the first set with a program; [] when none"""
        sets = self.sets(mat)
        if not sets:
            return None
        t = slot
        first = None
        while True:
            first = next((i for i, m in enumerate(sets) if 'gsys_assign_' + SLOTS[t] in m.assign_types), None)
            if first is not None or t == 23:
                break
            t = FALLBACK[t]
            if t == 23:
                break
        if first is None:
            t, first = 0, 0
        want = {'gsys_weight': str(weight), 'gsys_assign_type': 'gsys_assign_' + SLOTS[t]}
        for m in sets[first:]:
            rng = m.range(m.static_key(mat))
            got = m.find(rng, want)
            if got:
                return m, got
        return None


def default_archives(romfs):
    return {'Model': glob.glob(os.path.join(romfs, 'Shader', 'Model.*.bfsha.zs'))[0]}


def shapes_of(path):
    f = bfres.load(path)
    for mdl in f.models:
        for shp in mdl['shapes']:
            yield mdl, shp, mdl['materials'][shp['material']]


def cmd_select(a):
    sel = Selector(default_archives(a.romfs))
    slots = [int(a.slot)] if a.slot is not None and a.slot.isdigit() else \
        [SLOTS.index(a.slot)] if a.slot else range(23)
    for mdl, shp, mat in shapes_of(a.bfres):
        if a.material and mat['name'] != a.material:
            continue
        w = a.weight if a.weight is not None else shp['skin_count']
        print('%s shape %s material %s weight %d' % (mdl['name'], shp['name'], mat['name'], w))
        for s in slots:
            r = sel.select(mat, w, s)
            print('  slot %2d %-16s %s' % (s, SLOTS[s], '%s %s' % (r[0].name, r[1] if len(r[1]) > 1 else r[1][0])
                                            if r else 'none'))


_SEL = None


def _check_one(args):
    path, romfs = args
    global _SEL
    if _SEL is None:
        _SEL = Selector(default_archives(romfs))
    out = collections.Counter()
    misses = []
    try:
        for mdl, shp, mat in shapes_of(path):
            sets = _SEL.sets(mat)
            if not sets or mat['assign']['archive'] != 'Model':
                continue
            out['shapes'] += 1
            m = sets[-1]
            lo, hi = m.range(m.static_key(mat))
            if lo == hi:
                out['static miss'] += 1
                misses.append((os.path.basename(path), mat['name']))
                continue
            out['static hit'] += 1
            for s in range(23):
                out['slot %02d %s' % (s, 'ok' if _SEL.select(mat, shp['skin_count'], s) else 'none')] += 1
    except Exception as e:      # (a file the reader does not take)
        out['unreadable'] += 1
        misses.append((os.path.basename(path), repr(e)))
    return out, misses


def model_files(romfs):
    return [p for p in sorted(glob.glob(os.path.join(romfs, 'Model', '*.bfres.zs')))
            if '_Animation' not in p and '.anim.' not in p]


def cmd_check(a):
    from concurrent.futures import ProcessPoolExecutor
    files = model_files(a.romfs)
    tot, misses = collections.Counter(), []
    with ProcessPoolExecutor(a.jobs) as ex:
        for o, m in ex.map(_check_one, [(f, a.romfs) for f in files], chunksize=8):
            tot.update(o)
            misses += m
    print('%d files' % len(files))
    for k in sorted(tot):
        print('  %-20s %d' % (k, tot[k]))
    for m in misses[:50]:
        print('  miss', *m)


DRAW = re.compile(r'direct: drawlog .*?: ([a-z+ ]+?) prog ([0-9a-f]+) codes ([0-9a-f/]+)')


def option_diff(model, mat, prog):
    """The static options where the material's key and program prog differ: {name: (material's, program's)}"""
    sm, L = model.sm, model.sm.static_key_len
    k = model.static_key(mat)
    return {o.name: (o.choices[o.choice_of(k, L)] if o.choice_of(k, L) < len(o.choices) else '?',
                     o.choices[o.choice_of(sm.keys[prog], L)] if o.choice_of(sm.keys[prog], L) < len(o.choices) else '?')
            for o in sm.static_options if o.choice_of(k, L) != o.choice_of(sm.keys[prog], L)}


def cmd_drawn(a):
    sel = Selector(default_archives(a.romfs))
    index = json.load(open(a.index))
    names = [l.strip() for l in open(a.models) if l.strip()]
    # the prediction: (archive file, program) -> [(bfres, material, shape, slot)]
    pred = collections.defaultdict(list)
    mats = []
    for n in names:
        p = os.path.join(a.romfs, 'Model', n)
        if not os.path.exists(p):
            continue
        for mdl, shp, mat in shapes_of(p):
            if not mat.get('assign') or mat['assign']['archive'] != 'Model':
                continue
            mats.append((n, mat))
            for s in range(23):
                r = sel.select(mat, shp['skin_count'], s)
                if r:
                    for i in r[1]:
                        pred[('Model__%s.json' % r[0].name, i)].append((n, mat['name'], shp['name'], s))
    # the drawn programs
    drawn = collections.Counter()
    for line in open(a.log, errors='replace'):
        m = DRAW.search(line)
        if m:
            drawn[(m.group(2), m.group(3))] += 1
    stats = collections.Counter()
    misses = []
    for (prog, codes), n in drawn.items():
        cands = None
        for c in codes.split('/'):
            got = {(f, i) for f, idx in index.get(c, []) for i in idx}
            cands = got if cands is None else cands & got
        cands = cands or set()
        model_c = {x for x in cands if x[0] in ('Model__model.json', 'Model__model_meshlet_taskmesh_override.json')}
        if not model_c:
            stats['other archive or unknown' if cands else 'no archive program'] += 1
            continue
        stats['Model programs drawn'] += 1
        hit = model_c & set(pred)
        if not hit:
            stats['miss'] += 1
            misses.append((prog, codes, n, sorted(model_c)[:4]))
        else:
            stats['in predicted set'] += 1
            stats['one to one' if len(hit) == 1 else 'ambiguous (%d predicted share the binaries)' % len(hit)] += 1
    print('%d models, %d Model shapes\' materials, %d predicted programs' % (len(names), len(mats), len(pred)))
    for k, v in sorted(stats.items()):
        print('  %-50s %d' % (k, v))
    for prog, codes, n, mc in misses:
        print('  miss prog %s codes %s draws %d candidates %s' % (prog, codes, n, mc))
        # the nearest predicted material: fewest static option differences to a candidate
        best = None
        for f, i in mc:
            m = sel.models[('Model', f[len('Model__'):-len('.json')])]
            for bn, mat in mats:
                if mat['assign']['shading_model'] not in (m.name, m.name.replace('_meshlet_taskmesh_override', '')):
                    continue
                d = option_diff(m, mat, i)
                if best is None or len(d) < len(best[2]):
                    best = (bn, mat['name'], d, (f, i), m.options_of_dyn(i) if hasattr(m, 'options_of_dyn') else
                            {o.name: o.choices[o.choice_of(m.sm.keys[i], m.sm.static_key_len)]
                             for o in m.sm.dynamic_options if o.name in ('gsys_weight', 'gsys_assign_type')})
        if best:
            print('    nearest: %s %s program %s %s, differs in %s' % (best[0], best[1], best[3], best[4], best[2]))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    sub = ap.add_subparsers(dest='cmd', required=True)
    s = sub.add_parser('select')
    s.add_argument('bfres')
    s.add_argument('--material')
    s.add_argument('--slot', help='0..22 or a name (material, zonly, ...)')
    s.add_argument('--weight', type=int)
    c = sub.add_parser('check')
    c.add_argument('--jobs', type=int, default=8)
    d = sub.add_parser('drawn')
    d.add_argument('log')
    d.add_argument('--models', required=True)
    d.add_argument('--index', default='work/graphics/manifest/reflect/index.json')
    for p in (s, c, d):
        p.add_argument('--romfs', default=None)
    a = ap.parse_args()
    a.romfs = a.romfs or bfres.default_romfs()
    {'select': cmd_select, 'check': cmd_check, 'drawn': cmd_drawn}[a.cmd](a)


if __name__ == '__main__':
    main()
