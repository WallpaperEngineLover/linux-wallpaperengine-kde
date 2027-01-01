#!/usr/bin/env python3
"""skel_fbx.py: writes rigged and animated FBX files (ASCII or binary 7.4) for the compile probes (compile_skel.py).

A scene is a dict:
  bones:   [{name, parent (index or None), t, r (degrees), s, pre (degrees), post, order (FBX rotation order, default 0), ...}]
  meshes:  [{name, parent (bone index or None), t, r, s, positions, polygons, normals (per corner, optional), tangents / binormals (per corner, optional), uvs (per corner,
             optional), materials (per polygon, optional), weights {bone index: [(vertex, weight)]}, clusters {bone index: (Transform,
             TransformLink)} (optional, identity otherwise)}]
  materials: [name]
  stacks:  {name: {bone or mesh node name: {'T': [(seconds, x, y, z)], 'R': [...], 'S': [...]}}}
  fps:     TimeMode enum value (default 11 = 24 fps)
  edit:    a function that changes the finished records [header, settings, objects, connections], for files no exporter should write
build (scene, binary=True) gives the file's bytes.
"""
import struct

KTIME = 46186158000

PROPERTY_KEYS = (('t', 'Lcl Translation', 'Lcl Translation', 'A'), ('r', 'Lcl Rotation', 'Lcl Rotation', 'A'), ('s', 'Lcl Scaling', 'Lcl Scaling', 'A'),
                 ('pre', 'PreRotation', 'Vector3D', ''), ('post', 'PostRotation', 'Vector3D', ''), ('rotoff', 'RotationOffset', 'Vector3D', ''),
                 ('rotpiv', 'RotationPivot', 'Vector3D', ''), ('scaoff', 'ScalingOffset', 'Vector3D', ''), ('scapiv', 'ScalingPivot', 'Vector3D', ''))


class N:
    """a record: name, properties (python values: int -> int64, float -> double, str -> string, ('S', text), ('i', [ints]), ('d', [floats])), children"""

    def __init__(self, name, props=(), children=()):
        self.name, self.props, self.children = name, list(props), list(children)


def L(value):
    return ('L', value)


def connect(kind, source, destination, prop=None):
    return N('C', [kind, L(source), L(destination)] + ([prop] if prop else []))


def obj(kind, ident, name, sub, children=(), props=()):
    """an Objects entry; binary files hold the name as 'name\\0\\1Kind'"""
    return N(kind, [L(ident), ('name', name, kind), sub], children)


def P(name, kind, label, flags, *values):
    return N('P', [name, kind, label, flags] + [float(v) for v in values])


def props70(item):
    out = []
    for key, name, kind, flags in PROPERTY_KEYS:
        if key in item:
            out.append(P(name, kind, '' if kind != 'Vector3D' else 'Vector', flags, *item[key]))
    if 'order' in item:
        out.append(N('P', ['RotationOrder', 'enum', '', '', int(item['order'])]))
    return N('Properties70', [], out)


def build_tree(scene):
    ids = [1000]

    def new():
        ids[0] += 1
        return ids[0]

    bones, meshes = scene.get('bones', []), scene.get('meshes', [])
    materials = scene.get('materials', ['mat'])
    objects, links = [], []
    bone_ids = [new() for _ in bones]
    mesh_ids = [new() for _ in meshes]
    geo_ids = [new() for _ in meshes]
    material_ids = [new() for _ in materials]
    node_ids = {}
    made_channels = set()

    for i, b in enumerate(bones):
        node_ids[b['name']] = bone_ids[i]
        objects.append(obj('Model', bone_ids[i], b['name'], 'LimbNode', [N('Version', [232]), props70(b), N('Shading', [('S', 'T')]), N('Culling', ['CullingOff'])]))
        links.append(connect('OO', bone_ids[i], bone_ids[b['parent']] if b.get('parent') is not None else 0))

    for i, m in enumerate(meshes):
        node_ids[m['name']] = mesh_ids[i]
        objects.append(obj('Model', mesh_ids[i], m['name'], 'Mesh', [N('Version', [232]), props70(m), N('Shading', [('S', 'T')]), N('Culling', ['CullingOff'])]))
        links.append(connect('OO', mesh_ids[i], bone_ids[m['parent']] if m.get('parent') is not None else 0))
        links.append(connect('OO', geo_ids[i], mesh_ids[i]))

        for material in sorted(set(m.get('materials', [0]))):
            links.append(connect('OO', material_ids[material], mesh_ids[i]))

        positions = [float(c) for p in m['positions'] for c in p]
        polygon_index = []
        for poly in m['polygons']:
            polygon_index.extend(poly[:-1])
            polygon_index.append(-poly[-1] - 1)
        corners = sum(len(p) for p in m['polygons'])
        children = [N('Vertices', [('d', positions)]), N('PolygonVertexIndex', [('i', polygon_index)]), N('GeometryVersion', [124])]
        layer = []
        if m.get('normals'):
            flat = [float(c) for n in m['normals'] for c in n]
            children.append(N('LayerElementNormal', [0], [N('Version', [101]), N('Name', ['']), N('MappingInformationType', ['ByPolygonVertex']),
                                                           N('ReferenceInformationType', ['Direct']), N('Normals', [('d', flat)])]))
            layer.append('LayerElementNormal')
        for key, element, values in (('tangents', 'LayerElementTangent', 'Tangents'), ('binormals', 'LayerElementBinormal', 'Binormals')):
            if m.get(key):
                flat = [float(c) for n in m[key] for c in n]
                children.append(N(element, [0], [N('Version', [101]), N('Name', ['']), N('MappingInformationType', ['ByPolygonVertex']),
                                                  N('ReferenceInformationType', ['Direct']), N(values, [('d', flat)])]))
                layer.append(element)
        if m.get('uvs'):
            flat = [float(c) for n in m['uvs'] for c in n]
            children.append(N('LayerElementUV', [0], [N('Version', [101]), N('Name', ['']), N('MappingInformationType', ['ByPolygonVertex']),
                                                       N('ReferenceInformationType', ['IndexToDirect']), N('UV', [('d', flat)]),
                                                       N('UVIndex', [('i', list(range(corners)))])]))
            layer.append('LayerElementUV')
        # colour sets: a list of dicts {'values': rgba tuples, 'index': one entry a corner (default 0, 1, 2 ...)}
        for s, colours in enumerate(m.get('colors', [])):
            flat = [float(c) for rgba in colours['values'] for c in rgba]
            children.append(N('LayerElementColor', [s], [N('Version', [101]), N('Name', ['set%d' % s]), N('MappingInformationType', ['ByPolygonVertex']),
                                                          N('ReferenceInformationType', ['IndexToDirect']), N('Colors', [('d', flat)]),
                                                          N('ColorIndex', [('i', colours.get('index', list(range(corners))))])]))
        used = m.get('materials')
        if used is not None and len(set(used)) > 1:
            children.append(N('LayerElementMaterial', [0], [N('Version', [101]), N('Name', ['']), N('MappingInformationType', ['ByPolygon']),
                                                              N('ReferenceInformationType', ['IndexToDirect']), N('Materials', [('i', list(used))])]))
        else:
            children.append(N('LayerElementMaterial', [0], [N('Version', [101]), N('Name', ['']), N('MappingInformationType', ['AllSame']),
                                                              N('ReferenceInformationType', ['IndexToDirect']), N('Materials', [('i', [0])])]))
        layer.append('LayerElementMaterial')
        children.append(N('Layer', [0], [N('Version', [100])] + [N('LayerElement', [], [N('Type', [k]), N('TypedIndex', [0])]) for k in layer + ['LayerElementColor'] * bool(m.get('colors'))]))
        for s in range(1, len(m.get('colors', []))):
            children.append(N('Layer', [s], [N('Version', [100]), N('LayerElement', [], [N('Type', ['LayerElementColor']), N('TypedIndex', [s])])]))
        objects.append(obj('Geometry', geo_ids[i], m.get('geometry', m['name']), 'Mesh', children))

        if m.get('shapes'):
            blend = new()
            objects.append(obj('Deformer', blend, m['name'] + 'BS', 'BlendShape', [N('Version', [100])]))
            links.append(connect('OO', blend, geo_ids[i]))
            for shape in m['shapes']:
                shape_geo = new()
                deltas = sorted(shape['deltas'].items())
                reuse = shape['channel'] in node_ids and node_ids[shape['channel']] in made_channels
                channel = node_ids[shape['channel']] if reuse else new()
                node_ids[shape['channel']] = channel
                if not reuse:
                    made_channels.add(channel)
                    objects.append(obj('Deformer', channel, shape['channel'], 'BlendShapeChannel',
                                       [N('Version', [100]), N('DeformPercent', [float(shape.get('percent', 0.0))]), N('FullWeights', [('d', [100.0])])]))
                    links.append(connect('OO', channel, blend))
                objects.append(obj('Geometry', shape_geo, shape['name'], 'Shape',
                                   [N('Version', [100]), N('Indexes', [('i', [v for v, _ in deltas])]), N('Vertices', [('d', [float(c) for _, d in deltas for c in d[:3]])]),
                                    N('Normals', [('d', [float(c) for _, d in deltas for c in (d[3:6] if len(d) == 6 else (0.0, 0.0, 0.0))])])]))
                links.append(connect('OO', shape_geo, channel))

        if m.get('weights'):
            skin = new()
            objects.append(obj('Deformer', skin, '', 'Skin', [N('Version', [101]), N('Link_DeformAcuracy', [50.0]), N('SkinningType', ['Linear'])]))
            links.append(connect('OO', skin, geo_ids[i]))
            for bone, entries in m['weights'].items():
                cluster = new()
                identity = [1.0, 0, 0, 0, 0, 1.0, 0, 0, 0, 0, 1.0, 0, 0, 0, 0, 1.0]
                transform, link = m.get('clusters', {}).get(bone, (identity, identity))
                objects.append(obj('Deformer', cluster, '', 'Cluster', [N('Version', [100]), N('UserData', ['', '']), N('Indexes', [('i', [v for v, _ in entries])]),
                                                                  N('Weights', [('d', [float(w) for _, w in entries])]), N('Transform', [('d', [float(v) for v in transform])]),
                                                                  N('TransformLink', [('d', [float(v) for v in link])])]))
                links.append(connect('OO', cluster, skin))
                links.append(connect('OO', bone_ids[bone], cluster))

    for i, entry in enumerate(materials):
        name = entry if isinstance(entry, str) else entry['name']
        color = (0.8, 0.2, 0.2) if isinstance(entry, str) else entry.get('color', (0.8, 0.2, 0.2))
        objects.append(obj('Material', material_ids[i], name, '', [N('Version', [102]), N('ShadingModel', ['lambert']), N('MultiLayer', [0]),
                                                                     N('Properties70', [], [P('DiffuseColor', 'Color', '', 'A', *color)])]))

        if not isinstance(entry, str) and entry.get('texture'):
            texture = new()
            objects.append(obj('Texture', texture, entry['texture'], '', [N('Type', ['TextureVideoClip']), N('Version', [202]), N('TextureName', ['Texture::' + entry['texture']]),
                                                                           N('RelativeFilename', [entry['texture']]), N('FileName', ['C:/art/' + entry['texture']])]))
            links.append(connect('OP', texture, material_ids[i], 'DiffuseColor'))

    for stack_name, channels in scene.get('stacks', {}).items():
        stack, layer = new(), new()
        stop = max([k[0] for c in channels.values() for ks in c.values() for k in (sum(ks.values(), []) if isinstance(ks, dict) else ks)] or [1])
        objects.append(obj('AnimationStack', stack, stack_name, '', [N('Properties70', [], [N('P', ['LocalStart', 'KTime', 'Time', '', L(0)]),
                                                                                            N('P', ['LocalStop', 'KTime', 'Time', '', L(0 if scene.get('norange') else round(stop * KTIME))])])]))
        objects.append(obj('AnimationLayer', layer, 'base', '', [N('Version', [100])]))
        links.append(connect('OO', layer, stack))
        for node, tracks in channels.items():
            if 'D' in tracks and node in node_ids:
                keys = tracks['D']
                curve_node, curve = new(), new()
                objects.append(obj('AnimationCurveNode', curve_node, 'DeformPercent', '', [N('Properties70', [], [P('d|DeformPercent', 'Number', '', 'A', keys[0][1])])]))
                links.append(connect('OO', curve_node, layer))
                links.append(connect('OP', curve_node, node_ids[node], 'DeformPercent'))
                times = [round(k[0] * KTIME) for k in keys]
                values = [float(k[1]) for k in keys]
                objects.append(obj('AnimationCurve', curve, '', '', [N('Default', [values[0]]), N('KeyVer', [4009]), N('KeyTime', [('l', times)]),
                                                                      N('KeyValueFloat', [('f', values)]), N('KeyAttrFlags', [('i', [24836])]),
                                                                      N('KeyAttrDataFloat', [('f', [0.0, 0.0, 0.0, 0.0])]), N('KeyAttrRefCount', [('i', [len(times)])])]))
                links.append(connect('OP', curve, curve_node, 'd|DeformPercent'))
            for kind, prop in (('T', 'Lcl Translation'), ('R', 'Lcl Rotation'), ('S', 'Lcl Scaling')):
                keys = tracks.get(kind)
                if not keys:
                    continue
                per_axis = keys if isinstance(keys, dict) else None
                first = [0.0, 0.0, 0.0] if kind != 'S' else [1.0, 1.0, 1.0]
                if per_axis is None:
                    first = [keys[0][1], keys[0][2], keys[0][3]]
                curve_node = new()
                objects.append(obj('AnimationCurveNode', curve_node, kind, '', [N('Properties70', [], [P('d|X', 'Number', '', 'A', first[0]), P('d|Y', 'Number', '', 'A', first[1]),
                                                                                                         P('d|Z', 'Number', '', 'A', first[2])])]))
                links.append(connect('OO', curve_node, layer))
                links.append(connect('OP', curve_node, node_ids[node], prop))
                for axis, name in enumerate('XYZ'):
                    if per_axis is not None:
                        if axis not in per_axis:
                            continue
                        axis_keys = per_axis[axis]
                    else:
                        axis_keys = [(k[0], k[1 + axis]) for k in keys]
                    curve = new()
                    times = [round(k[0] * KTIME) for k in axis_keys]
                    values = [float(k[1]) for k in axis_keys]
                    objects.append(obj('AnimationCurve', curve, '', '', [N('Default', [values[0]]), N('KeyVer', [4009]), N('KeyTime', [('l', times)]),
                                                                          N('KeyValueFloat', [('f', values)]), N('KeyAttrFlags', [('i', [24836])]),
                                                                          N('KeyAttrDataFloat', [('f', [0.0, 0.0, 0.0, 0.0])]), N('KeyAttrRefCount', [('i', [len(times)])])]))
                    links.append(connect('OP', curve, curve_node, 'd|' + name))

    settings = N('GlobalSettings', [], [N('Version', [1000]), N('Properties70', [], [
        N('P', ['UpAxis', 'int', 'Integer', '', 1]), N('P', ['UpAxisSign', 'int', 'Integer', '', 1]), N('P', ['FrontAxis', 'int', 'Integer', '', 2]),
        N('P', ['FrontAxisSign', 'int', 'Integer', '', 1]), N('P', ['CoordAxis', 'int', 'Integer', '', 0]), N('P', ['CoordAxisSign', 'int', 'Integer', '', 1]),
        P('UnitScaleFactor', 'double', 'Number', '', 1.0), N('P', ['TimeMode', 'enum', '', '', scene.get('fps', 11)]), N('P', ['TimeProtocol', 'enum', '', '', 2]),
        P('CustomFrameRate', 'double', 'Number', '', -1.0)])])
    header = N('FBXHeaderExtension', [], [N('FBXHeaderVersion', [1003]), N('FBXVersion', [7400])])

    tree = [header, settings, N('Objects', [], objects), N('Connections', [], links)]
    scene.get('edit', lambda records: None)(tree)

    return tree


def fmt(value):
    if isinstance(value, float):
        return repr(value) if not value.is_integer() else str(int(value))
    return str(value)


def ascii_value(p):
    if isinstance(p, tuple):
        if p[0] == 'L':
            return str(p[1])
        if p[0] == 'name':
            return '"%s::%s"' % (p[2], p[1])
        if p[0] == 'S':
            return p[1]
        return '*%d { a: %s }' % (len(p[1]), ','.join(fmt(v) for v in p[1]))
    if isinstance(p, str):
        return '"%s"' % p
    return fmt(p)


def ascii_node(node, depth=0):
    pad = '\t' * depth
    props = []
    for p in node.props:
        if isinstance(p, tuple) and p[0] in ('d', 'i', 'l', 'f'):
            props.append('*%d {\n%s\ta: %s\n%s}' % (len(p[1]), pad, ','.join(fmt(v) for v in p[1]), pad))
        else:
            props.append(ascii_value(p))
    line = '%s%s: %s' % (pad, node.name, ', '.join(props))
    if node.children:
        return line + ' {\n' + ''.join(ascii_node(c, depth + 1) for c in node.children) + pad + '}\n'
    return line + '\n'


def build_ascii(scene):
    return '; FBX 7.4.0 project file\n' + ''.join(ascii_node(n) for n in build_tree(scene))


def pack_property(p):
    if isinstance(p, tuple):
        kind = p[0]
        if kind == 'L':
            return b'L' + struct.pack('<q', p[1])
        if kind == 'name':
            text = (p[1] + '\x00\x01' + p[2]).encode('latin1')
            return b'S' + struct.pack('<I', len(text)) + text
        if kind == 'S':
            text = p[1].encode('latin1')
            return b'S' + struct.pack('<I', len(text)) + text
        code = {'d': 'd', 'f': 'f', 'i': 'i', 'l': 'q'}[kind]
        data = struct.pack('<%d%s' % (len(p[1]), code), *p[1])
        return code_letter(kind) + struct.pack('<III', len(p[1]), 0, len(data)) + data
    if isinstance(p, bool):
        return b'C' + struct.pack('<B', int(p))
    if isinstance(p, int):
        return b'I' + struct.pack('<i', p) if -2 ** 31 <= p < 2 ** 31 else b'L' + struct.pack('<q', p)
    if isinstance(p, float):
        return b'D' + struct.pack('<d', p)
    text = p.encode('latin1')
    return b'S' + struct.pack('<I', len(text)) + text


def code_letter(kind):
    return {'d': b'd', 'f': b'f', 'i': b'i', 'l': b'l'}[kind]


def binary_node(node, offset):
    props = b''.join(pack_property(p) for p in node.props)
    name = node.name.encode('latin1')
    start = offset
    header_size = 13 + len(name)
    body_offset = start + header_size + len(props)
    children = b''
    cursor = body_offset
    for child in node.children:
        data = binary_node(child, cursor)
        children += data
        cursor += len(data)
    if node.children:
        children += b'\0' * 13
        cursor += 13
    return struct.pack('<IIIB', cursor, len(node.props), len(props), len(name)) + name + props + children


def build_binary(scene):
    out = b'Kaydara FBX Binary  \x00\x1a\x00' + struct.pack('<I', 7400)
    for node in build_tree(scene):
        out += binary_node(node, len(out))
    out += b'\0' * 13
    return out


def build(scene, binary=True):
    return build_binary(scene) if binary else build_ascii(scene).encode('latin1')


def quad_strip(count=3, width=1.0, height=1.0, bones=2):
    """a vertical strip of quads, weights ramping from bone 0 at the bottom to the last bone at the top"""
    positions, polygons = [], []
    for row in range(count + 1):
        positions.append((-width / 2, row * height, 0.0))
        positions.append((width / 2, row * height, 0.0))
    for row in range(count):
        a = row * 2
        polygons.append([a, a + 1, a + 3, a + 2])
    corners = [positions[i] for poly in polygons for i in poly]
    normals = [(0.0, 0.0, 1.0)] * len(corners)
    uvs = [((positions[i][0] / width) + 0.5, positions[i][1] / (count * height)) for poly in polygons for i in poly]
    weights = {b: [] for b in range(bones)}
    for v, p in enumerate(positions):
        f = p[1] / (count * height) * (bones - 1)
        low = min(int(f), bones - 2) if bones > 1 else 0
        if bones == 1:
            weights[0].append((v, 1.0))
            continue
        t = f - low
        weights[low].append((v, 1.0 - t))
        weights[low + 1].append((v, t))
    return dict(positions=positions, polygons=polygons, normals=normals, uvs=uvs, weights=weights)


if __name__ == '__main__':
    import sys
    strip = quad_strip(3, 1.0, 1.0, 2)
    scene = dict(
        bones=[dict(name='root', parent=None), dict(name='child', parent=0, t=(0, 1.5, 0))],
        meshes=[dict(name='body', parent=None, **strip)],
        stacks={'wave': {'child': {'R': [(0, 0, 0, 0), (0.5, 0, 0, 40), (1, 0, 0, 0)]}}},
    )
    open(sys.argv[1] if len(sys.argv) > 1 else 'skel.fbx', 'wb').write(build(scene, len(sys.argv) < 3 or sys.argv[2] != 'ascii'))
