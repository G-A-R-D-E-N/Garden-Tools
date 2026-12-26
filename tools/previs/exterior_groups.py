import argparse
import collections
import math
import os
import random
import struct
import sys
import zlib

import fo4data

COMMONWEALTH = 0x3C
SECTOR_SPLIT = 2048.0
CELL_SIZE = 4096.0
SIZE_DIAGONAL = 224.0
FLAG_DELETED = 0x20
FLAG_DISABLED = 0x800
GROUP_PERSISTENT = 8
GROUP_TEMPORARY = 9
FLAG_NON_OCCLUDER = 0x10
SMALL_RADIUS = 100.0
ANIMATED_PARTS = ('Controller', 'Interpolator', 'PSys', 'Billboard')
ANIMATED_TYPES = ('BSOrderedNode', 'BSBehaviorGraphExtraData')
LINK_KEYWORD_IGNORED = 0x195411
PLACED_ACTORS = {'ACHR', 'PGRE', 'PHZD', 'PMIS', 'PARW', 'PBAR', 'PBEA', 'PCON', 'PFLA'}
DYNAMIC_SUBRECORDS = {'XATR', 'XLRT', 'XEMI'}
WORKSHOP_PRIMITIVE_KEYWORD = 'WorkshopLinkedPrimitive'
WORKSHOP_POINT_LIFT = 3.0
FLAG_MARKER = 0x00800000
LEVELS_XY = 2
LEVELS_Z = 4
STALE_CELL_LAST_STAMP = (15 << 9) | (5 << 5) | 20


def is_marker_model(model):
    path = model.lower().replace(fo4data.BACKSLASH, '/')
    name = path.rsplit('/', 1)[-1]
    if path.startswith('markers/'):
        return True
    stem = name[:-4] if name.endswith('.nif') else None
    if stem is None or 'marker' not in stem:
        return False
    head = stem.split('marker', 1)[0]
    tail = stem.split('marker', 1)[1]
    return all(c.isalpha() or c == '_' for c in head) and all(c.isalnum() or c == '_' for c in tail)


class Workshop:
    def __init__(self, recipe_items, boxes):
        self.items = recipe_items
        self.boxes = boxes

    def covers(self, base, data):
        if base not in self.items:
            return False
        point = (data[0], data[1], data[2] + WORKSHOP_POINT_LIFT)
        for centre, rot, half, reach in self.boxes:
            delta = [point[a] - centre[a] for a in range(3)]
            if delta[0] * delta[0] + delta[1] * delta[1] + delta[2] * delta[2] > reach:
                continue
            if all(abs(sum(rot[a][k] * delta[a] for a in range(3))) <= half[k] for k in range(3)):
                return True
        return False


def build_workshop(recipe_created, form_lists, keywords, primitives):
    items = set(recipe_created)
    for created in recipe_created:
        items.update(form_lists.get(created, ()))
    wanted = keywords.get(WORKSHOP_PRIMITIVE_KEYWORD)
    boxes = []
    for data, bounds, links in primitives:
        if wanted in links:
            boxes.append((data[:3], rotation(*data[3:6]), bounds, (math.sqrt(sum(b * b for b in bounds)) + WORKSHOP_POINT_LIFT) ** 2))
    return Workshop(items, boxes)


def _read_world_stat(sig, flags, first, subs):
    obnd = struct.unpack('<6h', first['OBND'][:12]) if 'OBND' in first else None
    entry = dict(model=first.get('MODL', b'').rstrip(b'\0').decode('latin1'), obnd=obnd, flags=flags)
    if sig == 'SCOL':
        entry['parts'] = scol_parts(subs)
    return entry


def _read_world_refr(flags, group, first, subs):
    primitive = None
    if 'XPRM' in first:
        links = {struct.unpack_from('<I', v, 0)[0] for n, v in subs if n == 'XLKR'}
        primitive = (struct.unpack_from('<6f', first['DATA'], 0), struct.unpack_from('<3f', first['XPRM'], 0), links)
    ref = dict(
        base=struct.unpack('<I', first['NAME'])[0], data=struct.unpack_from('<6f', first['DATA'], 0),
        scale=struct.unpack('<f', first['XSCL'])[0] if 'XSCL' in first else 1.0,
        flags=flags, group=group, scripted='VMAD' in first, parented='XESP' in first,
        linked=any(n == 'XLKR' and struct.unpack_from('<I', v, 0)[0] != LINK_KEYWORD_IGNORED for n, v in subs),
        dynamic=bool(DYNAMIC_SUBRECORDS & first.keys()))
    return primitive, ref


def _record_global_entry(rec, first, subs, state):
    sig, flags, form_id, _, _, _, _ = rec
    if sig == 'COBJ':
        if 'CNAM' in first:
            state['recipe_created'].add(struct.unpack('<I', first['CNAM'])[0])
    elif sig == 'FLST':
        state['form_lists'][form_id] = [struct.unpack('<I', v)[0] for n, v in subs if n == 'LNAM']
    elif sig == 'KYWD':
        state['keywords'][first.get('EDID', b'').rstrip(b'\0').decode('latin1')] = form_id
    elif sig in ('STAT', 'SCOL'):
        state['stat'][form_id] = _read_world_stat(sig, flags, first, subs)
        if sig == 'SCOL':
            state['pending'].append(form_id)
    else:
        return False
    return True


def _record_commonwealth_entry(rec, first, subs, state):
    sig, flags, form_id, _, _, cell, group = rec
    if sig == 'CELL' and 'XCLC' in first and 'XCRI' in first:
        grid = struct.unpack_from('<ii', first['XCLC'], 0)
        state['cells'][form_id] = dict(grid=grid, xcri=first['XCRI'], pcmb='PCMB' in first, xpri='XPRI' in first)
    elif sig == 'LAND' and 'VHGT' in first:
        state['land'][cell] = land_min(first['VHGT'])
    elif sig == 'REFR' and 'NAME' in first and 'DATA' in first:
        primitive, ref = _read_world_refr(flags, group, first, subs)
        if primitive is not None:
            state['primitives'].append(primitive)
        state['refs'][cell][form_id] = ref


def _finalize_world(cells, refs, link_targets, stat, pending):
    by_grid = {c['grid']: form_id for form_id, c in cells.items()}
    for cell in [c for c in refs if c not in cells]:
        for form_id, ref in list(refs[cell].items()):
            home = by_grid.get((math.floor(ref['data'][0] / 4096), math.floor(ref['data'][1] / 4096)))
            if ref['group'] != GROUP_TEMPORARY and home is not None:
                refs[home][form_id] = ref
    for cell_refs in refs.values():
        for form_id, ref in cell_refs.items():
            ref['link_target'] = form_id in link_targets
    for form_id in pending:
        stat[form_id]['part_models'] = sorted({stat[b]['model'] for b, _ in stat[form_id]['parts'] if b in stat and stat[b]['model']})


def load_world(data_dir):
    stamps, base_sig, link_targets = {}, {}, set()
    state = dict(stat={}, pending=[], cells={}, refs=collections.defaultdict(dict), land={},
                 recipe_created=set(), form_lists={}, keywords={}, primitives=[])
    wanted = {'CELL', 'STAT', 'SCOL', 'REFR', 'LAND', 'COBJ', 'FLST', 'KYWD'} | PLACED_ACTORS
    for rec in fo4data.walk_esm(os.path.join(data_dir, 'Fallout4.esm'), wanted, stamps):
        sig, _, form_id, payload, world, _, _ = rec
        base_sig[form_id] = sig
        if payload is None:
            continue
        subs = list(fo4data.subrecords(payload))
        first = {}
        for name, value in subs:
            first.setdefault(name, value)
        link_targets.update(struct.unpack_from('<I', v, 4)[0] for n, v in subs if n == 'XLKR' and len(v) >= 8 and struct.unpack_from('<I', v, 0)[0] != LINK_KEYWORD_IGNORED)
        if not _record_global_entry(rec, first, subs, state) and world == COMMONWEALTH:
            _record_commonwealth_entry(rec, first, subs, state)
    _finalize_world(state['cells'], state['refs'], link_targets, state['stat'], state['pending'])
    workshop = build_workshop(state['recipe_created'], state['form_lists'], state['keywords'], state['primitives'])
    return base_sig, state['stat'], state['cells'], state['refs'], state['land'], workshop, stamps


def scol_parts(subs):
    parts = []
    base = None
    for name, value in subs:
        if name == 'ONAM':
            base = struct.unpack_from('<I', value, 0)[0]
        elif name == 'DATA' and base is not None:
            parts.extend((base, struct.unpack_from('<7f', value, 28 * i)) for i in range(len(value) // 28))
    return parts


def land_min(vhgt):
    (offset,) = struct.unpack_from('<f', vhgt, 0)
    deltas = struct.unpack_from('<1089b', vhgt, 4)
    lowest = math.inf
    first = offset
    for row in range(33):
        first += deltas[row * 33]
        height = first
        lowest = min(lowest, height)
        for col in range(1, 33):
            height += deltas[row * 33 + col]
            lowest = min(lowest, height)
    return lowest * 8


def parse_xcri(xcri):
    count, words = struct.unpack_from('<II', xcri, 0)
    ids = struct.unpack_from('<%dI' % count, xcri, 8)
    flat = struct.unpack_from('<%dI' % words, xcri, 8 + 4 * count)
    return ids, dict(zip(flat[0::2], flat[1::2]))


def rotation(rx, ry, rz):
    cx, sx, cy, sy, cz, sz = math.cos(rx), math.sin(rx), math.cos(ry), math.sin(ry), math.cos(rz), math.sin(rz)
    return [[cy * cz, cy * sz, -sy],
            [sx * sy * cz - cx * sz, sx * sy * sz + cx * cz, sx * cy],
            [cx * sy * cz + sx * sz, cx * sy * sz - sx * cz, cx * cy]]


def world_box(ref, obnd, grid):
    px, py, pz, rx, ry, rz = ref['data']
    rot = rotation(rx, ry, rz)
    lo = [math.inf] * 3
    hi = [-math.inf] * 3
    origin = (grid[0] * CELL_SIZE, grid[1] * CELL_SIZE, 0.0)
    for i in (0, 3):
        for j in (1, 4):
            for k in (2, 5):
                v = (obnd[i] * ref['scale'], obnd[j] * ref['scale'], obnd[k] * ref['scale'])
                for a in range(3):
                    w = (px, py, pz)[a] - origin[a] + rot[a][0] * v[0] + rot[a][1] * v[1] + rot[a][2] * v[2]
                    lo[a] = min(lo[a], w)
                    hi[a] = max(hi[a], w)
    return lo, hi


def diagonal(ref, obnd):
    return math.sqrt(sum(((obnd[i + 3] - obnd[i]) * ref['scale']) ** 2 for i in range(3)))


def sector(lo, hi):
    return tuple(0 if hi[a] <= SECTOR_SPLIT else 2 if lo[a] >= SECTOR_SPLIT else 1 for a in (0, 1))


class Materials:
    def __init__(self, data_dir):
        self.archives = [fo4data.Ba2(os.path.join(data_dir, name)) for name in ('Fallout4 - Meshes.ba2', 'Fallout4 - MeshesExtra.ba2')]
        self.cache = {}
        self.sphere_cache = {}
        self.animated_cache = {}
        self.constrained_cache = {}
        self.controlled_cache = {}

    def of(self, model):
        if model not in self.cache:
            self.cache[model] = self.read(model)
        return self.cache[model]

    def spheres(self, model):
        if model not in self.sphere_cache:
            self.animated_cache.setdefault(model, False)
            self.constrained_cache.setdefault(model, False)
            self.controlled_cache.setdefault(model, False)
            self.sphere_cache[model] = self.read_spheres(model)
        return self.sphere_cache[model]

    def animated(self, model):
        if model not in self.animated_cache:
            self.spheres(model)
        return self.animated_cache[model]

    def controlled(self, model):
        if model not in self.controlled_cache:
            self.spheres(model)
        return self.controlled_cache[model]

    def constrained(self, model):
        if model not in self.constrained_cache:
            self.spheres(model)
        return self.constrained_cache[model]

    def read_spheres(self, model):
        key = fo4data.norm('meshes' + fo4data.BACKSLASH + model)
        for archive in self.archives:
            if key not in archive.entries:
                continue
            try:
                data = archive.read(key)
                shapes = fo4data.read_nif_shapes(data)
                names = fo4data.nif_blocks(data)[0]
                self.constrained_cache[model] = fo4data.havok_constraints(data) > 0
            except (ValueError, struct.error, IndexError):
                return []
            self.animated_cache[model] = any(n in ANIMATED_TYPES or any(p in n for p in ANIMATED_PARTS) for n in names)
            self.controlled_cache[model] = any(any(p in n for p in ANIMATED_PARTS) for n in names)
            out = []
            for shape in shapes:
                (x, y, z, radius) = shape['sphere']
                if radius <= 0:
                    continue
                translation, matrix, scale = shape['transform']
                centre = [sum(matrix[3 * a + b] * (x, y, z)[b] for b in range(3)) * scale + translation[a] for a in range(3)]
                out.append((centre, radius * scale))
            return out
        return []

    def read(self, model):
        key = fo4data.norm('meshes' + fo4data.BACKSLASH + model)
        for archive in self.archives:
            if key not in archive.entries:
                continue
            try:
                shapes = fo4data.read_nif_shapes(archive.read(key))
            except (ValueError, struct.error, IndexError):
                return ''
            material = ''
            for shape in shapes:
                if not material:
                    material = shape['material']
                if shape['vertices'] > 0:
                    break
            return material
        return ''


def scol_spheres(info, stat, materials):
    out = []
    for base, (px, py, pz, rx, ry, rz, scale) in info['parts']:
        part = stat.get(base)
        rot = rotation(rx, ry, rz)
        for centre, radius in materials.spheres(part['model']) if part and part['model'] else ():
            v = [c * scale for c in centre]
            out.append(([(px, py, pz)[a] + rot[a][0] * v[0] + rot[a][1] * v[1] + rot[a][2] * v[2] for a in range(3)], radius * scale))
    return out


def merge_spheres(a, b):
    (ca, ra), (cb, rb) = a, b
    d = math.dist(ca, cb)
    if d + rb <= ra:
        return a
    if d + ra <= rb:
        return b
    r = (d + ra + rb) / 2
    t = (r - ra) / d
    return [ca[k] + (cb[k] - ca[k]) * t for k in range(3)], r


def voxel_bitmap(centre, radius):
    bitmap = [0] * 5
    half_xy = CELL_SIZE / 2 / LEVELS_XY
    half_z = CELL_SIZE / 2 / LEVELS_Z
    for x in range(LEVELS_XY):
        for y in range(LEVELS_XY):
            for z in range(LEVELS_Z):
                if (abs(centre[0] - (x * 2 + 1) * half_xy) <= half_xy + radius
                        and abs(centre[1] - (y * 2 + 1) * half_xy) <= half_xy + radius
                        and abs(centre[2] - (z * 2 + 1) * half_z) <= half_z + radius):
                    bitmap[z] |= 1 << (x * (LEVELS_XY + 1) + y)
    return bitmap


def bitmap_class(bitmap):
    return (zlib.crc32(struct.pack('<5I', *bitmap), 0xFFFFFFFF) ^ 0xFFFFFFFF) >> 2


def ck_mesh_id(ref, info, spheres, grid, land_min_height):
    px, py, pz, rx, ry, rz = ref['data']
    rot = rotation(rx, ry, rz)
    origin = (grid[0] * CELL_SIZE, grid[1] * CELL_SIZE, land_min_height)
    merged = None
    for centre, radius in spheres:
        v = [c * ref['scale'] for c in centre]
        world = [(px, py, pz)[a] - origin[a] + rot[a][0] * v[0] + rot[a][1] * v[1] + rot[a][2] * v[2] for a in range(3)]
        sphere = (world, radius * ref['scale'])
        merged = sphere if merged is None else merge_spheres(merged, sphere)
    centre, radius = merged
    cat = (radius < SMALL_RADIUS) | (bool(info['flags'] & FLAG_NON_OCCLUDER) << 1)
    return cat << 30 | bitmap_class(voxel_bitmap(centre, radius))


def filter_reason(ref, info, ck, workshop):
    if ref['flags'] & FLAG_DISABLED:
        return 'disabled'
    if not info['model']:
        return 'no model'
    if (info['flags'] & FLAG_MARKER) if ck is not None else is_marker_model(info['model']):
        return 'marker model'
    if ref['scripted']:
        return 'scripted'
    if ref['parented']:
        return 'enable parented'
    if ck is None:
        return None
    if ref['dynamic']:
        return 'dynamic subrecord'
    if ref['linked']:
        return 'linked'
    if ck.animated(info['model']):
        return 'animated model'
    if ck.constrained(info['model']):
        return 'constrained havok'
    if any(ck.controlled(m) for m in info.get('part_models', ())):
        return 'animated part'
    if workshop is not None and workshop.covers(ref['base'], ref['data']):
        return 'workshop recipe'
    return None


def plan_refs(cell_refs, stat, base_sig, ck=None, workshop=None):
    planned = {}
    reasons = {}
    for form_id, ref in cell_refs.items():
        sig = base_sig.get(ref['base'])
        info = stat.get(ref['base'])
        if ref['group'] != GROUP_TEMPORARY and (ck is None or ref.get('link_target', True)):
            reasons[form_id] = 'persistent'
        elif ref['flags'] & FLAG_DELETED:
            reasons[form_id] = 'filtered'
        elif sig == 'SCOL' and ck is None:
            reasons[form_id] = 'scol'
        elif sig not in ('STAT', 'SCOL'):
            reasons[form_id] = 'other_base'
        elif why := filter_reason(ref, info, ck, workshop):
            reasons[form_id] = 'filtered: ' + why
        else:
            planned[form_id] = ref
    return planned, reasons


def drop_no_geometry(planned, reasons, stat, materials):
    kept = {}
    for form_id, ref in planned.items():
        info = stat[ref['base']]
        if info.get('part_models') or materials.spheres(info['model']):
            kept[form_id] = ref
        else:
            reasons[form_id] = 'filtered: no geometry'
    return kept, reasons


def cdx_cells(data_dir):
    blob = open(os.path.join(data_dir, 'Fallout4.cdx'), 'rb').read()
    (count,) = struct.unpack_from('<I', blob, 4)
    found = set()
    for i in range(count):
        key, form, value, extra = struct.unpack_from('<4I', blob, 8 + 16 * i)
        if form == COMMONWEALTH and key & 0xFF == 6:
            found.add(extra)
    return found


def drop_newer_refs(planned, reasons, stamps, cell, stale):
    kept = {}
    limit = STALE_CELL_LAST_STAMP if stale else stamps[cell]
    for form_id, ref in planned.items():
        if stamps[form_id] > min(limit, stamps[cell]):
            reasons[form_id] = 'filtered: edited after its cell'
        else:
            kept[form_id] = ref
    return kept, reasons


def rule_keys(rule, planned, stat, cell, materials, truth, size):
    grid, land_min_height, unbuilt = cell
    keys = {}
    for form_id, ref in planned.items():
        info = stat[ref['base']]
        if rule == 'ck' and unbuilt:
            keys[form_id] = 0
        elif rule == 'ck':
            spheres = (scol_spheres(info, stat, materials) if info.get('parts') else []) or materials.spheres(info['model'])
            keys[form_id] = ck_mesh_id(ref, info, spheres, grid, land_min_height) if spheres else ('nobounds',)
        elif rule == 'baseline':
            keys[form_id] = materials.of(info['model'])
        elif rule == 'model':
            keys[form_id] = info['model'].lower()
        else:
            if info['obnd'] is None:
                keys[form_id] = ('nobounds',)
                continue
            lo, hi = world_box(ref, info['obnd'], grid)
            parts = [sector(lo, hi)]
            if rule == 'sector_size':
                parts.append(diagonal(ref, info['obnd']) >= size)
            elif rule == 'sector_truecat':
                parts.append(truth.get(form_id, 0) >> 30)
            keys[form_id] = tuple(parts)
    return keys


def pairs(n):
    return n * (n - 1) // 2


class Tally:
    def __init__(self):
        self.refs = 0
        self.planned = 0
        self.extra = 0
        self.groups = 0
        self.strict = 0
        self.covered = 0
        self.tp = 0
        self.truth_pairs = 0
        self.our_pairs = 0
        self.categories = collections.Counter()

    def add(self, truth, planned_keys, reasons):
        mesh_of = {r: m for r, m in truth.items()}
        by_mesh = collections.defaultdict(set)
        for r, m in mesh_of.items():
            by_mesh[m].add(r)
        by_key = collections.defaultdict(set)
        for r, k in planned_keys.items():
            by_key[k].add(r)
        both = [r for r in mesh_of if r in planned_keys]
        self.refs += len(mesh_of)
        self.planned += len(both)
        self.extra += len(planned_keys) - len(both)
        joint = collections.Counter((mesh_of[r], planned_keys[r]) for r in both)
        self.tp += sum(pairs(n) for n in joint.values())
        self.truth_pairs += sum(pairs(n) for n in collections.Counter(mesh_of[r] for r in both).values())
        self.our_pairs += sum(pairs(n) for n in collections.Counter(planned_keys[r] for r in both).values())
        for mesh, members in by_mesh.items():
            self.groups += 1
            covered = {r for r in members if r in planned_keys}
            keys = {planned_keys[r] for r in covered}
            if covered == members and len(keys) == 1 and by_key[next(iter(keys))] == members:
                self.strict += 1
            if covered and len(keys) == 1 and by_key[next(iter(keys))] == covered:
                self.covered += 1
            for r in members:
                if r not in planned_keys:
                    self.categories['not planned: ' + reasons.get(r, 'missing_ref')] += 1
                    continue
                ours = by_key[planned_keys[r]]
                if ours == members:
                    self.categories['planned, group identical'] += 1
                elif ours == covered:
                    self.categories['planned, group identical once unplanned refs are removed'] += 1
                elif covered < ours:
                    self.categories['planned, ours merges other vanilla groups'] += 1
                elif ours < covered:
                    self.categories['planned, ours splits the vanilla group'] += 1
                else:
                    self.categories['planned, groups cross'] += 1

    def report(self, label):
        print('%-16s ref coverage %.1f%%  groups %d  exact %.1f%% (%d)  exact over planned refs %.1f%% (%d)  pair recall %.1f%%  pair precision %.1f%%' % (
            label,
            100 * self.planned / self.refs,
            self.groups,
            100 * self.strict / self.groups, self.strict,
            100 * self.covered / self.groups, self.covered,
            100 * self.tp / max(self.truth_pairs, 1),
            100 * self.tp / max(self.our_pairs, 1)))


def check_cdx(data_dir, selected, cells, ids_of):
    path = os.path.join(data_dir, 'Fallout4.cdx')
    blob = open(path, 'rb').read()
    (count,) = struct.unpack_from('<I', blob, 4)
    rows = collections.defaultdict(set)
    for i in range(count):
        key, form, value, extra = struct.unpack_from('<4I', blob, 8 + 16 * i)
        if form == COMMONWEALTH and key & 0xFF == 6:
            rows[extra].add((key >> 8, value))
    archive = fo4data.Ba2(os.path.join(data_dir, 'Fallout4 - MeshesExtra.ba2'))
    bad = 0
    for cell in selected:
        grid = cells[cell]['grid']
        packed = ((grid[0] & 0xFFF) << 12) | (grid[1] & 0xFFF)
        want = set(ids_of[cell])
        have = {value for g, value in rows.get(cell, ()) if g == packed}
        files = {i for i in want if fo4data.BACKSLASH.join(['meshes', 'precombined', '%08x_%08x_oc.nif' % (cell, i)]) in archive.entries}
        if want != have or want != files:
            bad += 1
    print('kind-6 CDX rows equal the XCRI mesh ids and the _oc files in %d of %d cells' % (len(selected) - bad, len(selected)))


def read_obnd(first):
    return struct.unpack('<6h', first['OBND'][:12]) if 'OBND' in first else None


def read_interior_ref(first, subs, origin, tables, form_id):
    flags, group = origin
    rooms, portals, refs = tables
    data = struct.unpack_from('<6f', first['DATA'], 0)
    if 'XMBO' in first:
        flags_word = struct.unpack_from('<HH', first['XRMR'], 0)[1] if 'XRMR' in first else 0
        rooms[form_id] = (data, struct.unpack_from('<3f', first['XMBO'], 0), flags_word, [struct.unpack_from('<I', v, 0)[0] for n, v in subs if n == 'XLRM'])
    if 'XPOD' in first and 'XPRM' in first and 'XMBO' not in first:
        bounds = struct.unpack_from('<3f', first['XPRM'], 0)
        portals[form_id] = (data, (bounds[0], bounds[2]), struct.unpack_from('<II', first['XPOD'], 0))
    refs[form_id] = dict(
        base=struct.unpack('<I', first['NAME'])[0], data=data,
        scale=struct.unpack('<f', first['XSCL'])[0] if 'XSCL' in first else 1.0,
        flags=flags, group=group, scripted='VMAD' in first, parented='XESP' in first,
        dynamic=bool(DYNAMIC_SUBRECORDS & first.keys()),
        linked=any(n == 'XLKR' and struct.unpack_from('<I', v, 0)[0] != LINK_KEYWORD_IGNORED for n, v in subs),
        room=struct.unpack_from('<I', first['XMBR'], 0)[0] if 'XMBR' in first else 0)


def load_interiors(data_dir):
    base_sig = {}
    stat = {}
    cells = {}
    refs = collections.defaultdict(dict)
    rooms = collections.defaultdict(dict)
    portals = collections.defaultdict(dict)
    for sig, flags, form_id, payload, world, cell, group in fo4data.walk_esm(os.path.join(data_dir, 'Fallout4.esm'), {'CELL', 'REFR', 'STAT', 'SCOL'}):
        base_sig[form_id] = sig
        if payload is None:
            continue
        subs = list(fo4data.subrecords(payload))
        first = {}
        for name, value in subs:
            first.setdefault(name, value)
        if sig in ('STAT', 'SCOL'):
            stat[form_id] = dict(model=first.get('MODL', b'').rstrip(b'\0').decode('latin1'), obnd=read_obnd(first), flags=flags)
        elif world is not None:
            continue
        elif sig == 'CELL' and 'XCRI' in first:
            cells[form_id] = parse_xcri(first['XCRI'])
        elif sig == 'REFR' and 'NAME' in first and 'DATA' in first and cell is not None:
            read_interior_ref(first, subs, (flags, group), (rooms[cell], portals[cell], refs[cell]), form_id)
    return base_sig, stat, cells, refs, rooms, portals


def in_room(point, room):
    (x, y, z, rx, ry, rz), extent = room[0], room[1]
    rot = rotation(rx, ry, rz)
    delta = (point[0] - x, point[1] - y, point[2] - z)
    return all(abs(sum(rot[a][b] * delta[a] for a in range(3))) <= extent[b] for b in range(3))


def object_inside(room, centre, radius, ref, obnd):
    (x, y, z, rx, ry, rz), extent = room[0], room[1]
    rot = rotation(rx, ry, rz)
    delta = (centre[0] - x, centre[1] - y, centre[2] - z)
    if radius and all(abs(sum(rot[a][b] * delta[a] for a in range(3))) + radius <= extent[b] for b in range(3)):
        return True
    if not radius or obnd is None or obnd[:3] == obnd[3:]:
        return False
    px, py, pz, rrx, rry, rrz = ref['data']
    ref_rot = rotation(rrx, rry, rrz)
    scale = ref['scale']
    for corner in range(8):
        v = [obnd[a + 3 * (corner >> a & 1)] * scale for a in range(3)]
        pt = [(px, py, pz)[a] + ref_rot[a][0] * v[0] + ref_rot[a][1] * v[1] + ref_rot[a][2] * v[2] for a in range(3)]
        if not in_room(pt, room):
            return False
    return True


def room_set(portal, room, cell_rooms, resolved):
    return bool(set(portal[2]) & set(room)) or resolved in [resolve_room(cell_rooms, [i]) for i in portal[2] if i in cell_rooms]


def portal_hit(point, radius, portal):
    (x, y, z, rx, ry, rz), (half_x, half_z), _ = portal
    rot = rotation(rx, ry, rz)
    delta = (point[0] - x, point[1] - y, point[2] - z)
    along, thick, up = (abs(sum(rot[a][b] * delta[a] for a in range(3))) for b in range(3))
    if along - radius > half_x or up - radius > half_z or thick - radius > 0:
        return False
    reach = radius * math.cos((radius - thick) / radius)
    return along - reach <= half_x and thick - reach <= half_z


def first_room(cell_rooms, contained):
    flagged = [i for i in contained if cell_rooms[i][2] & 1]
    return min(flagged) if flagged else min(contained)


def resolve_room(cell_rooms, contained):
    room = first_room(cell_rooms, contained)
    seen = {room}
    front = [room]
    while front and not cell_rooms[room][2] & 1:
        found = []
        for node in front:
            found += [link for link in cell_rooms[node][3] if link in cell_rooms and link not in seen and not seen.add(link)]
        flagged = [link for link in found if cell_rooms[link][2] & 1]
        if flagged:
            return flagged[0]
        front = found
    return room


def ref_sphere_key(ref, spheres, base_flags):
    px, py, pz, rx, ry, rz = ref['data']
    rot = rotation(rx, ry, rz)
    merged = None
    for centre, radius in spheres:
        v = [c * ref['scale'] for c in centre]
        world = [(px, py, pz)[a] + sum(rot[a][b] * v[b] for b in range(3)) for a in range(3)]
        sphere = (world, radius * ref['scale'])
        merged = sphere if merged is None else merge_spheres(merged, sphere)
    floored = [float((math.floor(c) & ~511) & 0xFFFFFFFF) for c in merged[0]]
    key = (zlib.crc32(struct.pack('<3f', *floored), 0xFFFFFFFF) ^ 0xFFFFFFFF) >> 2
    return merged, key | (base_flags & FLAG_NON_OCCLUDER) << 27


def locate_ref(tables, order, form_id, ref, merged, obnd):
    cell_rooms, cell_portals, cell_refs = tables
    direct = []
    if ref['room'] in cell_rooms:
        room = [ref['room']]
        if object_inside(cell_rooms[ref['room']], merged[0], merged[1], ref, obnd):
            direct = room
    else:
        direct = [i for i, r in cell_rooms.items() if object_inside(r, merged[0], merged[1], ref, obnd)]
        room = [i for i, r in cell_rooms.items() if i in direct or in_room(merged[0], r)]
    if room and first_room(cell_rooms, room) in direct:
        return room, []
    resolved = resolve_room(cell_rooms, room) if room else None
    outside = lambda p: any(r not in cell_refs for r in p[2])
    hit = [i for i, p in cell_portals.items() if order[form_id] < order[i] and portal_hit(merged[0], merged[1], p) and (room_set(p, room, cell_rooms, resolved) if room else outside(p))]
    return room, hit


def interior_report(data_dir):
    base_sig, stat, cells, refs, rooms, portals = load_interiors(data_dir)
    materials = Materials(data_dir)
    tally = collections.Counter()
    for cell, (ids, truth) in cells.items():
        planned, _ = plan_refs(refs.get(cell, {}), stat, base_sig, ck=materials)
        order = {form_id: i for i, form_id in enumerate(refs.get(cell, {}))}
        for form_id, ref in planned.items():
            if form_id not in truth:
                tally['planned, not in XCRI'] += 1
                continue
            spheres = materials.spheres(stat[ref['base']]['model'])
            if not spheres:
                tally['no bounds'] += 1
                continue
            merged, key = ref_sphere_key(ref, spheres, stat[ref['base']]['flags'])
            want = truth[form_id]
            room, hit = locate_ref((rooms[cell], portals[cell], refs[cell]), order, form_id, ref, merged, stat[ref['base']]['obnd'])
            resolved = resolve_room(rooms[cell], room) if room else None
            if len(hit) == 1:
                tally['portal id, cell portal hit' if want & 0x3FFFFFFF == hit[0] else 'portal id, cell portal hit differs'] += 1
            elif want in (key, key | 0x40000000):
                tally['spatial hash id exact'] += 1
            elif want & 0x3FFFFFFF in refs[cell]:
                tally['room id, room found by bound centre' if room and resolved == want & 0x3FFFFFFF else 'room id, room not found'] += 1
            else:
                tally['other'] += 1
    for name, n in tally.most_common():
        print('%8d  %s' % (n, name))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('data_dir', nargs='?', default=os.environ.get('FO4_DATA_DIR'))
    parser.add_argument('--cells', type=int, default=60)
    parser.add_argument('--all', action='store_true')
    parser.add_argument('--size', type=float, default=SIZE_DIAGONAL)
    parser.add_argument('--seed', type=int, default=7)
    parser.add_argument('--interior', action='store_true')
    args = parser.parse_args()
    if not args.data_dir:
        sys.exit('pass the Fallout 4 Data directory or set FO4_DATA_DIR')
    if args.interior:
        return interior_report(args.data_dir)
    base_sig, stat, cells, refs, land, workshop, stamps = load_world(args.data_dir)
    ordered = sorted(cells, key=lambda c: cells[c]['grid'])
    if args.all or args.cells >= len(ordered):
        selected = ordered
    else:
        step = len(ordered) / args.cells
        selected = [ordered[int(i * step + random.Random(args.seed + i).random() * step)] for i in range(args.cells)]
    cdx = cdx_cells(args.data_dir)
    materials = Materials(args.data_dir)
    rules = ['baseline', 'model', 'sector', 'sector_size', 'sector_truecat', 'ck']
    id_hits = collections.Counter()
    tallies = {rule: Tally() for rule in rules}
    ids_of = {}
    for cell in selected:
        ids, truth = parse_xcri(cells[cell]['xcri'])
        ids_of[cell] = ids
        planned, reasons = plan_refs(refs.get(cell, {}), stat, base_sig)
        ck_planned, ck_reasons = drop_newer_refs(*drop_no_geometry(*plan_refs(refs.get(cell, {}), stat, base_sig, ck=materials, workshop=workshop), stat, materials), stamps, cell, not cells[cell]['pcmb'] and cell not in cdx)
        for rule in rules:
            if rule == 'ck':
                planned, reasons = ck_planned, ck_reasons
            keys = rule_keys(rule, planned, stat, (cells[cell]['grid'], land.get(cell, 0.0), not cells[cell]['pcmb'] and not cells[cell]['xpri']), materials, truth, args.size)
            if rule == 'ck':
                for r in truth:
                    if r in keys:
                        id_hits[keys[r] == truth[r]] += 1
            tallies[rule].add(truth, keys, reasons)
    print('cells %d of %d Commonwealth exterior cells with XCRI, size threshold %g' % (len(selected), len(ordered), args.size))
    for rule in rules:
        tallies[rule].report(rule)
    print('extra planned refs not in vanilla XCRI: baseline filter %d, ck filter %d' % (tallies['baseline'].extra, tallies['ck'].extra))
    print('ck mesh id equals vanilla id on %d of %d planned vanilla refs' % (id_hits[True], id_hits[True] + id_hits[False]))
    for rule in ('baseline', 'sector_size', 'ck'):
        print('vanilla refs by outcome, %s' % rule)
        for name, n in tallies[rule].categories.most_common():
            print('  %7d  %5.1f%%  %s' % (n, 100 * n / tallies[rule].refs, name))
    check_cdx(args.data_dir, selected, cells, ids_of)


if __name__ == '__main__':
    main()
