import mmap
import struct
import zlib

BACKSLASH = chr(92)
NODE_TYPES = ('NiNode', 'BSFadeNode', 'BSMultiBoundNode', 'BSLeafAnimNode', 'BSTreeNode', 'BSOrderedNode', 'BSValueNode', 'BSBlastNode', 'BSDamageStage', 'NiBillboardNode')


def norm(path):
    return path.lower().replace('/', BACKSLASH)


class Ba2:
    def __init__(self, path):
        self.file = open(path, 'rb')
        self.map = mmap.mmap(self.file.fileno(), 0, access=mmap.ACCESS_READ)
        b = self.map
        if b[0:4] != b'BTDX' or b[8:12] != b'GNRL':
            raise ValueError('not a general BA2: ' + str(path))
        count, name_table = struct.unpack_from('<IQ', b, 12)
        pos = 24
        rows = []
        for _ in range(count):
            chunks = b[pos + 13]
            pos += 16
            parts = []
            for _ in range(chunks):
                parts.append(struct.unpack_from('<QII', b, pos))
                pos += 20
            rows.append(parts)
        at = name_table
        self.entries = {}
        for parts in rows:
            (length,) = struct.unpack_from('<H', b, at)
            self.entries[norm(bytes(b[at + 2:at + 2 + length]).decode('latin1'))] = parts
            at += 2 + length

    def read(self, name):
        out = []
        for offset, packed, unpacked in self.entries[name]:
            if packed == 0 or packed == unpacked:
                out.append(bytes(self.map[offset:offset + unpacked]))
            else:
                out.append(zlib.decompress(bytes(self.map[offset:offset + packed])))
        return b''.join(out)


def subrecords(data):
    pos = 0
    big = None
    while pos + 6 <= len(data):
        sig = data[pos:pos + 4].decode('latin1')
        (size,) = struct.unpack_from('<H', data, pos + 4)
        pos += 6
        if sig == 'XXXX':
            (big,) = struct.unpack_from('<I', data, pos)
            pos += size
            continue
        if big is not None:
            size, big = big, None
        yield sig, data[pos:pos + size]
        pos += size


def walk_esm(path, want, stamps=None):
    with open(path, 'rb') as handle:
        buf = mmap.mmap(handle.fileno(), 0, access=mmap.ACCESS_READ)
        end = len(buf)
        stack = []
        pos = 0
        while pos < end:
            while stack and pos >= stack[-1][0]:
                stack.pop()
            sig = bytes(buf[pos:pos + 4])
            size, a, b = struct.unpack_from('<III', buf, pos + 4)
            if sig == b'GRUP':
                kind = b
                stack.append((pos + size, kind, a))
                pos += 24
                continue
            flags = a
            form_id = b
            name = sig.decode('latin1')
            payload = None
            if stamps is not None:
                stamps[form_id] = struct.unpack_from('<H', buf, pos + 16)[0]
            if name in want:
                payload = bytes(buf[pos + 24:pos + 24 + size])
                if flags & 0x00040000:
                    payload = zlib.decompress(payload[4:])
            world = next((label for _, kind, label in stack if kind == 1), None)
            cell = next((label for _, kind, label in reversed(stack) if kind in (6, 8, 9, 10)), None)
            group = stack[-1][1] if stack else None
            yield name, flags, form_id, payload, world, cell, group
            pos += 24 + size


def nif_blocks(data):
    nl = data.index(b'\n')
    pos = nl + 1
    version, endian, user, blocks, user2 = struct.unpack_from('<IBIII', data, pos)
    pos += 17
    for _ in range(3 if user2 < 103 else 4):
        pos += 1 + data[pos]
    (type_count,) = struct.unpack_from('<H', data, pos)
    pos += 2
    types = []
    for _ in range(type_count):
        (length,) = struct.unpack_from('<I', data, pos)
        types.append(data[pos + 4:pos + 4 + length].decode('latin1'))
        pos += 4 + length
    block_type = struct.unpack_from('<%dH' % blocks, data, pos)
    pos += 2 * blocks
    block_size = struct.unpack_from('<%dI' % blocks, data, pos)
    pos += 4 * blocks
    (string_count, _max) = struct.unpack_from('<II', data, pos)
    pos += 8
    strings = []
    for _ in range(string_count):
        (length,) = struct.unpack_from('<I', data, pos)
        strings.append(data[pos + 4:pos + 4 + length].decode('latin1'))
        pos += 4 + length
    (group_count,) = struct.unpack_from('<I', data, pos)
    pos += 4 + 4 * group_count
    starts = []
    for size in block_size:
        starts.append(pos)
        pos += size
    names = [types[t] for t in block_type]
    return names, starts, strings


def havok_constraints(data):
    names, starts, _ = nif_blocks(data)
    total = 0
    for i, name in enumerate(names):
        if name != 'bhkPhysicsSystem':
            continue
        (size,) = struct.unpack_from('<I', data, starts[i])
        blob = data[starts[i] + 4:starts[i] + 4 + size]
        at = blob.find(b'__data__')
        if at < 0:
            continue
        absolute, _fix, _end = struct.unpack_from('<3I', blob, at + 20)
        total += struct.unpack_from('<I', blob, absolute + 16 + 16 * 4 + 8)[0] & 0x3FFFFFFF
    return total


def read_nif_shapes(data):
    names, starts, strings = nif_blocks(data)

    def string_at(index):
        return strings[index] if 0 <= index < len(strings) else ''

    local = {}
    parent = {}
    for i, name in enumerate(names):
        if name in NODE_TYPES:
            p = starts[i]
            (extra_count,) = struct.unpack_from('<I', data, p + 4)
            p += 8 + 4 * extra_count + 4 + 4
            local[i] = (struct.unpack_from('<3f', data, p), struct.unpack_from('<9f', data, p + 12), struct.unpack_from('<f', data, p + 48)[0])
            p += 12 + 36 + 4 + 4
            (child_count,) = struct.unpack_from('<I', data, p)
            for child in struct.unpack_from('<%di' % child_count, data, p + 4):
                parent[child] = i

    def compose(outer, inner):
        (ot, orot, os_), (it, irot, is_) = outer, inner
        t = tuple(os_ * sum(orot[3 * a + b] * it[b] for b in range(3)) + ot[a] for a in range(3))
        rot = tuple(sum(orot[3 * a + k] * irot[3 * k + b] for k in range(3)) for a in range(3) for b in range(3))
        return t, rot, os_ * is_

    def chain(i, own):
        at = own
        for _ in range(len(names)):
            if i not in parent or parent[i] not in parent:
                break
            i = parent[i]
            at = compose(local[i], at)
        return at

    out = []
    for i, name in enumerate(names):
        if name not in ('BSTriShape', 'BSSubIndexTriShape', 'BSMeshLODTriShape', 'BSDynamicTriShape'):
            continue
        p = starts[i]
        (name_idx, extra_count) = struct.unpack_from('<iI', data, p)
        p += 8 + 4 * extra_count + 4
        transform = (struct.unpack_from('<3f', data, p + 4), struct.unpack_from('<9f', data, p + 16), struct.unpack_from('<f', data, p + 52)[0])
        p += 4 + 12 + 36 + 4 + 4
        sphere = struct.unpack_from('<4f', data, p)
        p += 16
        skin, shader, alpha = struct.unpack_from('<iii', data, p)
        p += 12
        (desc,) = struct.unpack_from('<Q', data, p)
        p += 8
        (tris, verts) = struct.unpack_from('<IH', data, p)
        shape = dict(block=i, kind=name, name=string_at(name_idx), vertices=verts, triangles=tris, skin=skin, sphere=sphere, transform=chain(i, transform), material='', flags1=0, flags2=0, shader_type=-1, alpha=None)
        if shader >= 0 and names[shader].startswith('BSLightingShaderProperty'):
            q = starts[shader]
            (stype,) = struct.unpack_from('<I', data, q)
            (nidx, ec) = struct.unpack_from('<iI', data, q + 4)
            q += 12 + 4 * ec + 4
            (f1, f2) = struct.unpack_from('<II', data, q)
            shape.update(material=string_at(nidx), flags1=f1, flags2=f2, shader_type=stype)
        elif shader >= 0 and names[shader].startswith('BSEffectShaderProperty'):
            q = starts[shader]
            (nidx, ec) = struct.unpack_from('<iI', data, q)
            q += 8 + 4 * ec + 4
            (f1, f2) = struct.unpack_from('<II', data, q)
            shape.update(material=string_at(nidx), flags1=f1, flags2=f2, shader_type=-2)
        if alpha >= 0:
            q = starts[alpha]
            (nidx, ec) = struct.unpack_from('<iI', data, q)
            q += 8 + 4 * ec + 4
            (flags, threshold) = struct.unpack_from('<HB', data, q)
            shape['alpha'] = (flags, threshold)
        out.append(shape)
    return out
