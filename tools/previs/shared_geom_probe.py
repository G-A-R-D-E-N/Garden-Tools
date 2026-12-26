import collections
import math
import os
import struct
import sys

import fo4data

EXTRA = 'BSPackedCombinedSharedGeomDataExtra'
RECORD_BYTES = 72
CORE_BYTES = 32
HEADER_BYTES = 28
SHAPE_KINDS = ('BSTriShape', 'BSSubIndexTriShape', 'BSMeshLODTriShape', 'BSDynamicTriShape')


def rotation(rx, ry, rz):
    cx, sx, cy, sy, cz, sz = math.cos(rx), math.sin(rx), math.cos(ry), math.sin(ry), math.cos(rz), math.sin(rz)
    return [cy * cz, cy * sz, -sy,
            sx * sy * cz - cx * sz, sx * sy * sz + cx * cz, sx * cy,
            cx * sy * cz + sx * sz, cx * sy * sz - sx * cz, cx * cy]


def compose(outer, inner):
    (ot, orot, os_), (it, irot, is_) = outer, inner
    t = tuple(os_ * sum(orot[3 * a + b] * it[b] for b in range(3)) + ot[a] for a in range(3))
    rot = tuple(sum(orot[3 * a + k] * irot[3 * k + b] for k in range(3)) for a in range(3) for b in range(3))
    return t, rot, os_ * is_


def parse_body(body):
    if len(body) < HEADER_BYTES:
        return None
    count = struct.unpack_from('<I', body, 24)[0]
    if count == 0 or count > 100000:
        return None
    pos = HEADER_BYTES + 8 * count
    if pos > len(body):
        return None
    table = [struct.unpack_from('<II', body, HEADER_BYTES + 8 * i) for i in range(count)]
    objects = []
    for index in range(count):
        if pos + CORE_BYTES + 4 > len(body):
            return None
        vertex_count, lod_levels = struct.unpack_from('<II', body, pos)
        triangles = [struct.unpack_from('<II', body, pos + 8 + 8 * lod) for lod in range(3)]
        pos += CORE_BYTES
        combined = struct.unpack_from('<I', body, pos)[0]
        pos += 4
        if combined == 0 or pos + RECORD_BYTES * combined + 8 > len(body):
            return None
        records = []
        for _ in range(combined):
            floats = struct.unpack_from('<9f3ff3ff', body, pos + 4)
            records.append(dict(rot=floats[0:9], t=floats[9:12], s=floats[12], centre=floats[13:16], radius=floats[16]))
            pos += RECORD_BYTES
        (desc,) = struct.unpack_from('<Q', body, pos)
        pos += 8
        objects.append(dict(hash=table[index][0], offset=table[index][1], vertices=vertex_count, lods=lod_levels,
                            triangles=[t[0] for t in triangles], records=records, desc=desc))
    return objects if pos == len(body) else None


def read_shared_geom(data):
    names, starts, _ = fo4data.nif_blocks(data)
    out = []
    for i, name in enumerate(names):
        if name != EXTRA:
            continue
        end = starts[i + 1] if i + 1 < len(starts) else len(data)
        block = data[starts[i]:end]
        parsed = None
        for prefix in (4, 0):
            parsed = parse_body(block[prefix:])
            if parsed is None:
                parsed = parse_body(block[prefix:len(block) - 8]) if i + 1 == len(starts) else None
            if parsed is not None:
                break
        out.append(parsed)
    return out


def archives(data_dir):
    return [fo4data.Ba2(os.path.join(data_dir, name)) for name in ('Fallout4 - Meshes.ba2', 'Fallout4 - MeshesExtra.ba2')]


def read_model(arcs, model):
    key = fo4data.norm('meshes' + fo4data.BACKSLASH + model)
    for arc in arcs:
        if key in arc.entries:
            return arc.read(key)
    return None


def multi_shape_models(data_dir, arcs, only='SCOL'):
    models = {}
    for sig, flags, form_id, payload, world, cell, group in fo4data.walk_esm(os.path.join(data_dir, 'Fallout4.esm'), {'STAT', 'SCOL'}):
        if payload is None:
            continue
        path = ''
        for name, value in fo4data.subrecords(payload):
            if name == 'MODL':
                path = value.rstrip(b'\0').decode('latin1')
                break
        if path and (only is None or sig == only):
            models[form_id] = (sig, path)
    found = {}
    cache = {}
    for form_id, (sig, path) in models.items():
        if path not in cache:
            data = read_model(arcs, path)
            shapes = []
            if data is not None:
                try:
                    shapes = [s for s in fo4data.read_nif_shapes(data) if s['vertices'] > 0]
                except Exception:
                    shapes = []
            cache[path] = shapes
        shapes = cache[path]
        if len(shapes) >= 2:
            found[form_id] = (sig, path, shapes)
    return found


def cell_refs(data_dir, bases):
    refs = collections.defaultdict(list)
    for sig, flags, form_id, payload, world, cell, group in fo4data.walk_esm(os.path.join(data_dir, 'Fallout4.esm'), {'REFR'}):
        if payload is None or cell is None:
            continue
        first = {}
        for name, value in fo4data.subrecords(payload):
            first.setdefault(name, value)
        if 'NAME' not in first or 'DATA' not in first:
            continue
        base = struct.unpack('<I', first['NAME'])[0]
        if base not in bases:
            continue
        data = struct.unpack_from('<6f', first['DATA'], 0)
        scale = struct.unpack('<f', first['XSCL'])[0] if 'XSCL' in first else 1.0
        refs[(world, cell)].append((form_id, base, data, scale))
    return refs


def near(a, b, tolerance=0.05):
    return all(abs(x - y) <= tolerance for x, y in zip(a, b))


def oc_files(arcs, cell):
    prefix = fo4data.BACKSLASH.join(['meshes', 'precombined', '%08x_' % cell])
    for arc in arcs:
        for key in arc.entries:
            if key.startswith(prefix) and key.endswith('_oc.nif'):
                yield key, arc.read(key)


def apply(frame, point):
    t, rot, scale = frame
    return tuple(scale * sum(rot[3 * a + k] * point[k] for k in range(3)) + t[a] for a in range(3))


def check_cell(arcs, world, cell, entries, bases, verbose):
    files = list(oc_files(arcs, cell))
    if not files:
        return None
    objects = []
    for key, data in files:
        for extra in read_shared_geom(data):
            if extra:
                for index, obj in enumerate(extra):
                    objects.append((key, index, obj))
    result = collections.Counter()
    for form_id, base, data, scale in entries:
        sig, path, shapes = bases[base]
        px, py, pz, rx, ry, rz = data
        ref = ((px, py, pz), tuple(rotation(rx, ry, rz)), scale)
        for shape in shapes:
            chain = shape['transform']
            if sum(abs(v) for v in chain[0]) < 0.5:
                continue
            full = compose(ref, chain)
            local = shape['sphere'][0:3]
            for key, index, obj in objects:
                if obj['vertices'] != shape['vertices']:
                    continue
                for record in obj['records']:
                    if not (near(record['t'], ref[0]) and abs(record['s'] - ref[2]) < 1e-3):
                        continue
                    chained = near(record['centre'], apply(full, local), 0.5)
                    plain = near(record['centre'], apply(ref, local), 0.5)
                    kind = 'record=ref, centre=ref*chain*local' if chained and not plain else 'record=ref, centre=ref*local' if plain and not chained else 'record=ref, centre ambiguous' if plain else 'record=ref, centre other'
                    result[kind] += 1
                    if verbose:
                        print('  ref %08X base %08X shape %s verts %d chain t=%s -> %s (object %d of %s, offset %d)' % (
                            form_id, base, shape['name'], shape['vertices'], tuple(round(v, 2) for v in chain[0]), kind,
                            index, key.rsplit(fo4data.BACKSLASH, 1)[-1], obj['offset']))
                    break
    return result


def main():
    data_dir = sys.argv[1]
    limit = int(sys.argv[2]) if len(sys.argv) > 2 else 5
    arcs = archives(data_dir)
    bases = multi_shape_models(data_dir, arcs, sys.argv[3] if len(sys.argv) > 3 and sys.argv[3] != 'all' else ('SCOL' if len(sys.argv) <= 3 else None))
    print('scanned', flush=True)
    moved = {b for b, (sig, path, shapes) in bases.items() if any(any(abs(v) > 1e-3 for v in s['transform'][0]) for s in shapes)}
    print('multi-shape bases %d, of which with a translated shape chain %d, SCOL %d' % (
        len(bases), len(moved), sum(1 for v in bases.values() if v[0] == 'SCOL')))
    refs = cell_refs(data_dir, set(moved) if moved else set(bases))
    shown = 0
    totals = collections.Counter()
    for (world, cell), entries in sorted(refs.items(), key=lambda item: len(item[1])):
        verbose = shown < limit
        result = check_cell(arcs, world, cell, entries, bases, verbose)
        if result is None:
            continue
        if verbose:
            print('cell %08X world %s: %s' % (cell, world, dict(result)))
        shown += 1
        totals.update(result)
    print('summary (match kinds over every shape of every ref):', dict(totals))


if __name__ == '__main__':
    main()
