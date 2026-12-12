import collections
import os
import random
import struct
import sys

import exterior_groups
import fo4data
import shared_geom_probe


def pair_counts(sequence):
    down = sum(1 for a, b in zip(sequence, sequence[1:]) if a > b)
    up = sum(1 for a, b in zip(sequence, sequence[1:]) if a < b)
    return down, up


def main():
    data_dir = sys.argv[1]
    sample = int(sys.argv[2]) if len(sys.argv) > 2 else 60
    base_sig, stat, cells, refs, land, workshop, stamps = exterior_groups.load_world(data_dir)
    arcs = shared_geom_probe.archives(data_dir)
    chosen = random.Random(3).sample(sorted(cells), min(sample, len(cells)))
    tally = collections.Counter()
    for cell in chosen:
        ids, truth = exterior_groups.parse_xcri(cells[cell]['xcri'])
        order = {r: i for i, r in enumerate(refs.get(cell, {}))}
        by_id = collections.defaultdict(list)
        for ref, mesh in truth.items():
            if ref in order and mesh:
                by_id[mesh].append(ref)
        for mesh, members in by_id.items():
            if len(members) < 3:
                continue
            key = fo4data.BACKSLASH.join(['meshes', 'precombined', '%08x_%08x_oc.nif' % (cell, mesh)])
            data = next((a.read(key) for a in arcs if key in a.entries), None)
            if data is None:
                continue
            at = collections.defaultdict(list)
            for ref in members:
                at[tuple(round(v, 2) for v in refs[cell][ref]['data'][:3])].append(ref)
            shapes = []
            for extra in shared_geom_probe.read_shared_geom(data):
                objects = []
                for obj in extra or ():
                    found = [at.get(tuple(round(v, 2) for v in rec['t'])) for rec in obj['records']]
                    objects.append([order[f[0]] for f in found if f and len(f) == 1])
                objects = [o for o in objects if o]
                if objects:
                    shapes.append(objects)
            for objects in shapes:
                for o in objects:
                    down, up = pair_counts(o)
                    tally['records: later ref first'] += down
                    tally['records: earlier ref first'] += up
                down, up = pair_counts([o[0] for o in objects])
                tally['objects in a shape: later first-ref first'] += down
                tally['objects in a shape: earlier first-ref first'] += up
            down, up = pair_counts([max(max(o) for o in s) for s in shapes])
            tally['shapes: later newest-ref first'] += down
            tally['shapes: earlier newest-ref first'] += up
    for name, n in sorted(tally.items()):
        print('%8d  %s' % (n, name))


if __name__ == '__main__':
    main()
