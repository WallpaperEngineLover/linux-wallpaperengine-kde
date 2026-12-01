"""make_fbx.py: rigged and animated test models exported to FBX by Blender's own exporter (the files a Wallpaper Engine user
makes with Blender). Run: blender -b -P make_fbx.py -- <out dir> [tag]. One file per case and exporter option set."""
import bpy
import math
import os
import sys

out = sys.argv[sys.argv.index('--') + 1]
tag = sys.argv[sys.argv.index('--') + 2] if len(sys.argv) > sys.argv.index('--') + 2 else 'b'
os.makedirs(out, exist_ok=True)


def reset():
    bpy.ops.wm.read_factory_settings(use_empty=True)


def armature(bones, name='Armature'):
    """bones: [(name, parent index or None, head, tail)]"""
    arm = bpy.data.armatures.new(name)
    obj = bpy.data.objects.new(name, arm)
    bpy.context.scene.collection.objects.link(obj)
    bpy.context.view_layer.objects.active = obj
    bpy.ops.object.mode_set(mode='EDIT')
    made = []
    for n, parent, head, tail in bones:
        b = arm.edit_bones.new(n)
        b.head, b.tail = head, tail
        if parent is not None:
            b.parent = made[parent]
            b.use_connect = False
        made.append(b)
    bpy.ops.object.mode_set(mode='OBJECT')
    return obj


def tube(name, height=3.0, segments=6, rings=6, radius=0.3):
    import bmesh
    mesh = bpy.data.meshes.new(name)
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.scene.collection.objects.link(obj)
    bm = bmesh.new()
    verts = []
    for r in range(rings + 1):
        ring = []
        for s in range(segments):
            a = 2 * math.pi * s / segments
            ring.append(bm.verts.new((radius * math.cos(a), radius * math.sin(a), height * r / rings)))
        verts.append(ring)
    for r in range(rings):
        for s in range(segments):
            bm.faces.new((verts[r][s], verts[r][(s + 1) % segments], verts[r + 1][(s + 1) % segments], verts[r + 1][s]))
    bm.to_mesh(mesh)
    bm.free()
    for p in mesh.polygons:
        p.use_smooth = True
    return obj


def skin(mesh_obj, arm_obj, bone_heights):
    """weights by height: each bone owns a band, neighbours blend"""
    mod = mesh_obj.modifiers.new('Armature', 'ARMATURE')
    mod.object = arm_obj
    mesh_obj.parent = arm_obj
    for name in bone_heights:
        mesh_obj.vertex_groups.new(name=name)
    names = list(bone_heights)
    for v in mesh_obj.data.vertices:
        z = v.co.z
        for i, n in enumerate(names):
            lo, hi = bone_heights[n]
            if lo <= z <= hi:
                mesh_obj.vertex_groups[n].add([v.index], 1.0 - 0.3 * (i > 0), 'REPLACE')
                if i + 1 < len(names):
                    mesh_obj.vertex_groups[names[i + 1]].add([v.index], 0.3 * (i > 0) + 0.0, 'REPLACE') if False else None


def pose_keys(arm_obj, action_name, keys):
    """keys: {bone: [(frame, (rx, ry, rz degrees), (lx, ly, lz) or None)]}"""
    act = bpy.data.actions.new(action_name)
    arm_obj.animation_data_create()
    arm_obj.animation_data.action = act
    for bone, frames in keys.items():
        pb = arm_obj.pose.bones[bone]
        pb.rotation_mode = 'XYZ'
        for frame, rot, loc in frames:
            pb.rotation_euler = [math.radians(a) for a in rot]
            pb.keyframe_insert('rotation_euler', frame=frame)
            if loc is not None:
                pb.location = loc
                pb.keyframe_insert('location', frame=frame)
    return act


def export(path, **extra):
    options = dict(filepath=path, use_selection=False, object_types={'ARMATURE', 'MESH'}, bake_anim=True,
                   bake_anim_use_all_actions=True, bake_anim_use_nla_strips=False, bake_anim_force_startend_keying=True,
                   bake_anim_step=1.0, bake_anim_simplify_factor=1.0, add_leaf_bones=True, use_armature_deform_only=False,
                   path_mode='AUTO', embed_textures=False, axis_forward='-Z', axis_up='Y', global_scale=1.0)
    options.update(extra)
    bpy.ops.export_scene.fbx(**options)


def case_arm(variant, **extra):
    reset()
    arm = armature([('Root', None, (0, 0, 0), (0, 0, 1)), ('Mid', 0, (0, 0, 1), (0, 0, 2)), ('Tip', 1, (0, 0, 2), (0, 0, 3))])
    mesh = tube('Tube')
    skin(mesh, arm, {'Root': (0.0, 1.2), 'Mid': (1.2, 2.2), 'Tip': (2.2, 3.1)})
    bpy.context.scene.frame_start, bpy.context.scene.frame_end = 1, 24
    bpy.context.view_layer.objects.active = arm
    bpy.ops.object.mode_set(mode='POSE')
    pose_keys(arm, 'swing', {'Mid': [(1, (0, 0, 0), None), (12, (40, 0, 20), None), (24, (0, 0, 0), None)],
                             'Tip': [(1, (0, 0, 0), None), (12, (0, 60, 0), None), (24, (0, 0, 0), None)]})
    bpy.ops.object.mode_set(mode='OBJECT')
    export(os.path.join(out, '%s_arm_%s.fbx' % (tag, variant)), **extra)


def case_two_actions(variant, **extra):
    reset()
    arm = armature([('Hips', None, (0, 0, 0), (0, 0, 1)), ('Spine', 0, (0, 0, 1), (0, 0, 2)), ('Head', 1, (0, 0, 2), (0, 0, 2.6)),
                    ('Arm.L', 1, (0, 0, 2), (0.8, 0, 2)), ('Arm.R', 1, (0, 0, 2), (-0.8, 0, 2))])
    mesh = tube('Body', height=2.6)
    skin(mesh, arm, {'Hips': (0.0, 1.0), 'Spine': (1.0, 2.0), 'Head': (2.0, 2.7)})
    bpy.context.scene.frame_start, bpy.context.scene.frame_end = 1, 30
    bpy.context.view_layer.objects.active = arm
    bpy.ops.object.mode_set(mode='POSE')
    a = pose_keys(arm, 'wave', {'Arm.L': [(1, (0, 0, 0), None), (15, (0, 0, 70), None), (30, (0, 0, 0), None)],
                                'Head': [(1, (0, 0, 0), None), (30, (0, 0, 25), None)]})
    a.use_fake_user = True
    b = pose_keys(arm, 'bob', {'Spine': [(1, (0, 0, 0), None), (10, (15, 0, 0), None), (20, (-15, 0, 0), None)],
                               'Hips': [(1, (0, 0, 0), (0, 0, 0)), (20, (0, 0, 0), (0.2, 0, 0.1))]})
    b.use_fake_user = True
    bpy.ops.object.mode_set(mode='OBJECT')
    export(os.path.join(out, '%s_two_%s.fbx' % (tag, variant)), **extra)


def case_shape(variant, **extra):
    reset()
    arm = armature([('Root', None, (0, 0, 0), (0, 0, 1)), ('Top', 0, (0, 0, 1), (0, 0, 2))])
    mesh = tube('Face', height=2.0)
    skin(mesh, arm, {'Root': (0.0, 1.0), 'Top': (1.0, 2.1)})
    mesh.shape_key_add(name='Basis')
    key = mesh.shape_key_add(name='Smile')
    for i, v in enumerate(mesh.data.vertices):
        key.data[i].co = v.co + __import__('mathutils').Vector((0.2 * (v.co.z / 2.0), 0, 0.0))
    bpy.context.scene.frame_start, bpy.context.scene.frame_end = 1, 20
    key.value = 0.0
    key.keyframe_insert('value', frame=1)
    key.value = 1.0
    key.keyframe_insert('value', frame=20)
    bpy.context.view_layer.objects.active = arm
    bpy.ops.object.mode_set(mode='POSE')
    pose_keys(arm, 'nod', {'Top': [(1, (0, 0, 0), None), (10, (30, 0, 0), None), (20, (0, 0, 0), None)]})
    bpy.ops.object.mode_set(mode='OBJECT')
    export(os.path.join(out, '%s_shape_%s.fbx' % (tag, variant)), **extra)


def case_transformed(variant, **extra):
    """the armature object itself rotated and scaled, the way a model that was imported and sized looks"""
    reset()
    arm = armature([('Root', None, (0, 0, 0), (0, 0, 1)), ('Mid', 0, (0, 0, 1), (0, 1, 1.5)), ('Tip', 1, (0, 1, 1.5), (0, 2, 1.5))])
    mesh = tube('Tube', height=2.0)
    skin(mesh, arm, {'Root': (0.0, 0.9), 'Mid': (0.9, 1.6), 'Tip': (1.6, 2.1)})
    arm.rotation_euler = (math.radians(90), 0, math.radians(30))
    arm.scale = (2.0, 2.0, 2.0)
    arm.location = (1.0, 2.0, 0.5)
    bpy.context.scene.frame_start, bpy.context.scene.frame_end = 1, 16
    bpy.context.view_layer.objects.active = arm
    bpy.ops.object.mode_set(mode='POSE')
    pose_keys(arm, 'bend', {'Mid': [(1, (0, 0, 0), None), (8, (0, 45, 0), None), (16, (0, 0, 0), None)],
                            'Root': [(1, (0, 0, 0), (0, 0, 0)), (16, (0, 0, 20), (0, 0.5, 0))]})
    bpy.ops.object.mode_set(mode='OBJECT')
    export(os.path.join(out, '%s_xf_%s.fbx' % (tag, variant)), **extra)


def material(name, color, image=None):
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    bsdf = mat.node_tree.nodes['Principled BSDF']
    bsdf.inputs['Base Color'].default_value = color
    if image is not None:
        tex = mat.node_tree.nodes.new('ShaderNodeTexImage')
        tex.image = image
        mat.node_tree.links.new(tex.outputs['Color'], bsdf.inputs['Base Color'])
    return mat


def picture(name):
    img = bpy.data.images.new(name, 16, 16)
    img.pixels = [0.2, 0.6, 0.3, 1.0] * 256
    img.filepath_raw = os.path.join(out, name + '.png')
    img.file_format = 'PNG'
    img.save()
    return img


def unwrap(obj):
    bpy.context.view_layer.objects.active = obj
    obj.select_set(True)
    bpy.ops.object.mode_set(mode='EDIT')
    bpy.ops.mesh.select_all(action='SELECT')
    bpy.ops.uv.cube_project(cube_size=1.0)
    bpy.ops.object.mode_set(mode='OBJECT')


def case_uv(variant, **extra):
    """textured, two materials, an unwrapped tube"""
    reset()
    arm = armature([('Root', None, (0, 0, 0), (0, 0, 1)), ('Mid', 0, (0, 0, 1), (0, 0, 2)), ('Tip', 1, (0, 0, 2), (0, 0, 3))])
    mesh = tube('Tube')
    skin(mesh, arm, {'Root': (0.0, 1.2), 'Mid': (1.2, 2.2), 'Tip': (2.2, 3.1)})
    unwrap(mesh)
    mesh.data.materials.append(material('Skin', (0.8, 0.5, 0.4, 1), picture('skin_' + tag)))
    mesh.data.materials.append(material('Cloth', (0.1, 0.2, 0.8, 1)))
    for i, p in enumerate(mesh.data.polygons):
        p.material_index = 0 if i < 18 else 1
    bpy.context.scene.frame_start, bpy.context.scene.frame_end = 1, 24
    bpy.context.view_layer.objects.active = arm
    bpy.ops.object.mode_set(mode='POSE')
    pose_keys(arm, 'swing', {'Mid': [(1, (0, 0, 0), None), (12, (40, 0, 20), None), (24, (0, 0, 0), None)]})
    bpy.ops.object.mode_set(mode='OBJECT')
    export(os.path.join(out, '%s_uv_%s.fbx' % (tag, variant)), **extra)


def case_branch(variant, **extra):
    """a branching skeleton with bone roll, location and scale keys, two meshes"""
    reset()
    arm = armature([('Pelvis', None, (0, 0, 1), (0, 0, 1.4)), ('Spine', 0, (0, 0, 1.4), (0, 0, 2.0)),
                    ('Neck', 1, (0, 0, 2.0), (0, 0, 2.3)), ('Head', 2, (0, 0, 2.3), (0, 0, 2.8)),
                    ('Shoulder.L', 1, (0, 0, 1.9), (0.5, 0, 1.9)), ('Hand.L', 4, (0.5, 0, 1.9), (1.0, 0, 1.9)),
                    ('Shoulder.R', 1, (0, 0, 1.9), (-0.5, 0, 1.9)), ('Hand.R', 6, (-0.5, 0, 1.9), (-1.0, 0, 1.9)),
                    ('Leg.L', 0, (0.2, 0, 1.0), (0.2, 0, 0.5)), ('Leg.R', 0, (-0.2, 0, 1.0), (-0.2, 0, 0.5))])
    bpy.context.view_layer.objects.active = arm
    bpy.ops.object.mode_set(mode='EDIT')
    for n, roll in (('Hand.L', 0.7), ('Hand.R', -0.7), ('Neck', 0.3)):
        arm.data.edit_bones[n].roll = roll
    bpy.ops.object.mode_set(mode='OBJECT')
    upper = tube('Upper', height=1.9, radius=0.35)
    upper.location = (0, 0, 1.0)
    skin(upper, arm, {'Pelvis': (1.0, 1.4), 'Spine': (1.4, 2.0), 'Neck': (2.0, 2.4), 'Head': (2.4, 3.0)})
    legs = tube('Legs', height=0.9, radius=0.2)
    skin(legs, arm, {'Leg.L': (0.0, 0.5), 'Leg.R': (0.5, 1.0)})
    bpy.context.scene.frame_start, bpy.context.scene.frame_end = 1, 40
    bpy.context.view_layer.objects.active = arm
    bpy.ops.object.mode_set(mode='POSE')
    act = pose_keys(arm, 'walk', {'Hand.L': [(1, (0, 0, 0), None), (20, (0, 50, 30), None), (40, (0, 0, 0), None)],
                                  'Hand.R': [(1, (0, 0, 0), None), (20, (0, -50, -30), None), (40, (0, 0, 0), None)],
                                  'Leg.L': [(1, (30, 0, 0), None), (20, (-30, 0, 0), None), (40, (30, 0, 0), None)],
                                  'Head': [(1, (0, 0, 0), None), (40, (10, 20, 0), None)]})
    pb = arm.pose.bones['Spine']
    for frame, sc in ((1, 1.0), (40, 1.2)):
        pb.scale = (sc, sc, sc)
        pb.keyframe_insert('scale', frame=frame)
    bpy.ops.object.mode_set(mode='OBJECT')
    export(os.path.join(out, '%s_branch_%s.fbx' % (tag, variant)), **extra)


def case_odd(variant, **extra):
    """non uniform and negative object scale on the mesh, a parented mesh, no animation on one bone"""
    reset()
    arm = armature([('A', None, (0, 0, 0), (0, 0, 1)), ('B', 0, (0, 0, 1), (0, 0, 2))])
    mesh = tube('Odd', height=2.0)
    skin(mesh, arm, {'A': (0.0, 1.0), 'B': (1.0, 2.1)})
    mesh.scale = (1.0, 2.0, -1.0)
    bpy.context.scene.frame_start, bpy.context.scene.frame_end = 1, 12
    bpy.context.view_layer.objects.active = arm
    bpy.ops.object.mode_set(mode='POSE')
    pose_keys(arm, 'twist', {'B': [(1, (0, 0, 0), None), (12, (0, 90, 0), None)]})
    bpy.ops.object.mode_set(mode='OBJECT')
    export(os.path.join(out, '%s_odd_%s.fbx' % (tag, variant)), **extra)


def case_static(variant, **extra):
    """no skeleton, no animation: the static path of the compiler"""
    reset()
    mesh = tube('Prop', height=1.5, radius=0.4)
    unwrap(mesh)
    mesh.data.materials.append(material('Wood', (0.5, 0.3, 0.1, 1), picture('wood_' + tag)))
    mesh.data.materials.append(material('Metal', (0.6, 0.6, 0.7, 1)))
    for i, p in enumerate(mesh.data.polygons):
        p.material_index = i % 2
    mesh.rotation_euler = (math.radians(20), math.radians(35), 0)
    mesh.scale = (1.0, 1.5, 2.0)
    mesh.location = (3, 1, -2)
    extra = dict(extra, bake_anim=False, object_types={'MESH'})
    export(os.path.join(out, '%s_static_%s.fbx' % (tag, variant)), **extra)


variants = {
    'leaf': {},
    'noleaf': {'add_leaf_bones': False},
    'deform': {'add_leaf_bones': False, 'use_armature_deform_only': True},
    'scaled': {'add_leaf_bones': False, 'apply_unit_scale': True, 'apply_scale_options': 'FBX_SCALE_ALL', 'global_scale': 100.0},
    'yup': {'add_leaf_bones': False, 'axis_forward': '-Z', 'axis_up': 'Y', 'bake_space_transform': True},
    'simplified': {'add_leaf_bones': False, 'bake_anim_simplify_factor': 0.0},
}
for name, extra in variants.items():
    case_arm(name, **extra)
    case_two_actions(name, **extra)
    case_shape(name, **extra)
    case_transformed(name, **extra)
    case_uv(name, **extra)
    case_branch(name, **extra)
    case_odd(name, **extra)
    case_static(name, **extra)
print('wrote', len(os.listdir(out)), 'files')
