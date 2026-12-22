"""3D model of the display and its film. Units: 1 = 10 mm. The front looks to -Y.

python media/render.py film [first last]   frames to media/build/film (existing ones are kept)
python media/render.py still FRAME OUT.png one frame of the film
python media/render.py colours OUT.png     four colour variants
python media/render.py stl OUT.stl         the shell in millimetres
"""
import math
import sys
from pathlib import Path

import bpy
from mathutils import Matrix, Vector

HERE = Path(__file__).resolve().parent
SCREEN = HERE / "build/screen"
FRAMES = 432

WIDTH = 3.8
# Side view (depth, height): the front leans back, the bottom rises to it.
PROFILE = [(-2.10, 0.30), (-1.38, 4.10), (2.0, 4.10), (2.0, 0.0), (-1.0, 0.0)]
LEAN = math.atan2(PROFILE[1][0] - PROFILE[0][0], PROFILE[1][1] - PROFILE[0][1])
FRONT = Vector((0, PROFILE[0][0], PROFILE[0][1]))
FRONT_LENGTH = math.hypot(PROFILE[1][0] - PROFILE[0][0], PROFILE[1][1] - PROFILE[0][1])
WINDOW = 2.96  # the opening
ACTIVE = 2.80  # the lit part of the 1.54" panel
WINDOW_MIDDLE = FRONT_LENGTH - 0.40 - WINDOW / 2
# x to the right, y up along the front, z out of it
ON_FRONT = Matrix.Translation(FRONT) @ Matrix.Rotation(math.pi / 2 - LEAN, 4, "X")

COLOURS = {  # base colour, metallic, roughness
    "orange": ((0.95, 0.40, 0.008), 0, 0.36),
    "white": ((0.80, 0.79, 0.74), 0, 0.40),
    "silver": ((0.86, 0.87, 0.89), 1, 0.30),
    "black": ((0.018, 0.018, 0.020), 0, 0.42),
}


def mesh(name, verts, faces):
    data = bpy.data.meshes.new(name)
    data.from_pydata(verts, [], faces)
    data.validate()
    obj = bpy.data.objects.new(name, data)
    bpy.context.collection.objects.link(obj)
    return obj


def prism(name, outline, near, far, matrix=Matrix()):
    """An outline in the plane x, y pulled along z."""
    n = len(outline)
    verts = [matrix @ Vector((x, y, z)) for z in (near, far) for x, y in outline]
    sides = [(i, (i + 1) % n, n + (i + 1) % n, n + i) for i in range(n)]
    obj = mesh(name, verts, [tuple(reversed(range(n))), tuple(range(n, 2 * n)), *sides])
    recalc(obj)
    return obj


def recalc(obj):
    import bmesh
    bm = bmesh.new()
    bm.from_mesh(obj.data)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.to_mesh(obj.data)
    bm.free()


def rounded(cx, cy, w, h, r, steps=6):
    out = []
    for sx, sy, start in ((1, 1, 0), (-1, 1, 90), (-1, -1, 180), (1, -1, 270)):
        for i in range(steps + 1):
            a = math.radians(start + 90 * i / steps)
            out.append((cx + sx * (w / 2 - r) + r * math.cos(a), cy + sy * (h / 2 - r) + r * math.sin(a)))
    return out


def apply(obj, kind, **settings):
    mod = obj.modifiers.new(kind, kind)
    for key, value in settings.items():
        setattr(mod, key, value)
    bpy.context.view_layer.objects.active = obj
    bpy.ops.object.modifier_apply(modifier=mod.name)


def cut(obj, tool):
    apply(obj, "BOOLEAN", object=tool, operation="DIFFERENCE", solver="EXACT")
    bpy.data.objects.remove(tool)


def shell():
    side = Matrix(((0, 0, 1, 0), (1, 0, 0, 0), (0, 1, 0, 0), (0, 0, 0, 1)))  # x, y of the outline to y, z
    body = prism("shell", PROFILE, -WIDTH / 2, WIDTH / 2, side)
    apply(body, "BEVEL", width=0.24, segments=7, limit_method="ANGLE", angle_limit=math.radians(10))
    # The step on the top, behind the front frame.
    cut(body, prism("groove", rounded(0, -0.93, WIDTH - 0.56, 0.13, 0.06), 4.055, 5))
    cut(body, prism("window", rounded(0, WINDOW_MIDDLE, WINDOW, WINDOW, 0.09), -0.14, 1, ON_FRONT))
    cut(body, prism("inside", rounded(0, 1.95, WIDTH - 0.44, 3.4, 0.1), -0.9, -0.13, ON_FRONT))
    # The back: gap around the lid, USB-C opening at the bottom and three columns of vents above it.
    back = Matrix.Translation((0, 2.0, 0)) @ Matrix.Rotation(math.pi / 2, 4, "X")
    lid = prism("lid", rounded(0, 2.05, WIDTH - 0.36, 3.74, 0.16), -0.05, 1, back)
    cut(lid, prism("keep", rounded(0, 2.05, WIDTH - 0.42, 3.68, 0.14), -1, 2, back))
    lid.data.transform(Matrix.Translation((0, 0.96, 0)))
    recalc(lid)
    cut(body, lid)
    cut(body, prism("usb", rounded(0, 0.72, 1.2, 0.62, 0.05), -1, 1.0, back))
    for column in range(3):
        for i in range(5):
            cut(body, prism("vent", rounded((column - 1) * 0.72, 2.40 + i * 0.17, 0.42, 0.075, 0.037), -1, 0.6, back))
    for p in body.data.polygons:
        p.use_smooth = True
    body.data.set_sharp_from_angle(angle=math.radians(32))
    return body


def material(name, colour, metallic=0.0, roughness=0.4, grain=0.0):
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    nodes, links = mat.node_tree.nodes, mat.node_tree.links
    shader = nodes["Principled BSDF"]
    shader.inputs["Base Color"].default_value = (*colour, 1)
    shader.inputs["Metallic"].default_value = metallic
    shader.inputs["Roughness"].default_value = roughness
    if grain:  # fine texture of the moulded plastic
        noise, bump, where = (nodes.new(f"ShaderNode{n}") for n in ("TexNoise", "Bump", "TexCoord"))
        noise.inputs["Scale"].default_value = 45
        bump.inputs["Strength"].default_value = grain
        bump.inputs["Distance"].default_value = 0.01
        links.new(where.outputs["Object"], noise.inputs["Vector"])
        links.new(noise.outputs["Fac"], bump.inputs["Height"])
        links.new(bump.outputs["Normal"], shader.inputs["Normal"])
    return mat


def screen_material(name):
    mat = material(name, (0, 0, 0), roughness=0.08)
    nodes, links = mat.node_tree.nodes, mat.node_tree.links
    picture = nodes.new("ShaderNodeTexImage")
    picture.interpolation = "Closest"
    picture.extension = "CLIP"
    shader = nodes["Principled BSDF"]
    links.new(picture.outputs["Color"], shader.inputs["Emission Color"])
    shader.inputs["Emission Strength"].default_value = 1.0
    return mat, picture


def show(picture, frame):
    old = picture.image
    picture.image = bpy.data.images.load(str(SCREEN / f"{frame:04d}.ppm"))
    picture.image.colorspace_settings.name = "sRGB"  # not known for a PPM
    if old:
        bpy.data.images.remove(old)


def device(name, colour, body=None):
    """Returns the parent of all parts and the texture node of the screen."""
    root = bpy.data.objects.new(name, None)
    bpy.context.collection.objects.link(root)
    if body is None:
        body = shell()
    else:
        body = body.copy()
        body.data = body.data.copy()
        bpy.context.collection.objects.link(body)
    base, metallic, roughness = COLOURS[colour]
    body.data.materials.clear()
    body.data.materials.append(material(colour, base, metallic, roughness, 0.0 if metallic else 0.10))
    body.data.materials.append(material("dark", (0.004, 0.004, 0.004), roughness=0.8))
    for p in body.data.polygons:  # inside the USB opening and the vents
        if 0.9 < p.center.y < 1.93 and abs(p.center.x) < 1.68 and 0.35 < p.center.z < 3.7:
            p.material_index = 1
    half = WINDOW / 2 + 0.05
    corners = [(-half, -half), (half, -half), (half, half), (-half, half)]
    glass = mesh("screen", [ON_FRONT @ Vector((x, WINDOW_MIDDLE + y, -0.125)) for x, y in corners], [(0, 1, 2, 3)])
    mat, picture = screen_material(name + " screen")
    glass.data.materials.append(mat)
    uv = glass.data.uv_layers.new()
    for i, (x, y) in enumerate(corners):
        uv.data[i].uv = (x / ACTIVE + 0.5, y / ACTIVE + 0.5)
    for part in (body, glass):
        part.parent = root
    return root, picture, body


def softbox(place, target, size, power, colour=(1, 1, 1)):
    light = bpy.data.lights.new("softbox", "AREA")
    light.shape = "RECTANGLE"
    light.size, light.size_y = size
    light.energy = power
    light.color = colour
    obj = bpy.data.objects.new("softbox", light)
    bpy.context.collection.objects.link(obj)
    obj.location = place
    obj.rotation_euler = (Vector(target) - Vector(place)).to_track_quat("-Z", "Y").to_euler()


def studio(width, height, samples, side=9):
    scene = bpy.context.scene
    world = bpy.data.worlds.new("world")
    scene.world = world
    world.use_nodes = True
    world.node_tree.nodes["Background"].inputs["Color"].default_value = (0.012, 0.011, 0.016, 1)
    bpy.ops.mesh.primitive_plane_add(size=4000)
    bpy.context.object.data.materials.append(material("table", (0.010, 0.009, 0.012), roughness=0.16))
    softbox((-7, -6, 9), (0, 0, 2), (5, 5), 1500, (1, 0.96, 0.90))
    softbox((side, -1, 5), (0, 0, 2), (3, 7), 700, (0.86, 0.92, 1))
    softbox((1, 9, 8), (0, 0, 2), (8, 3), 240)
    camera = bpy.data.objects.new("camera", bpy.data.cameras.new("camera"))
    bpy.context.collection.objects.link(camera)
    camera.data.lens = 85
    scene.camera = camera
    scene.render.engine = "CYCLES"
    scene.cycles.samples = samples
    scene.cycles.use_denoising = True
    scene.cycles.denoising_use_gpu = True
    scene.cycles.max_bounces = 5
    scene.render.use_persistent_data = True
    prefs = bpy.context.preferences.addons["cycles"].preferences
    try:
        prefs.compute_device_type = "METAL" if sys.platform == "darwin" else "OPTIX"
        prefs.get_devices()
        for d in prefs.devices:
            d.use = d.type != "CPU"
        scene.cycles.device = "GPU"
    except TypeError:
        pass  # no such GPU, the CPU works as well
    scene.render.resolution_x, scene.render.resolution_y = width, height
    scene.view_settings.view_transform = "Standard"
    return scene, camera


def aim(camera, place, target):
    camera.location = place
    camera.rotation_euler = (Vector(target) - Vector(place)).to_track_quat("-Z", "Y").to_euler()


def ease(x):
    x = min(max(x, 0), 1)
    return x * x * x * (x * (6 * x - 15) + 10)


def pose(root, camera, frame):
    """The film: a wide shot, slowly closer to the screen, back and once around."""
    near = ease((frame - 60) / 60) - ease((frame - 318) / 54)
    turn = 24 * (1 - 0.72 * near) + 360 * ease((frame - 336) / 94)
    root.rotation_euler = (0, 0, math.radians(turn))
    wide, close = Vector((0, -17.5, 5.2)), Vector((0, -14.8, 4.9))
    aim(camera, wide.lerp(close, near), Vector((0, 0, 1.85)).lerp(Vector((0.22, -1.0, 2.05)), near))


def render(scene, path):
    scene.render.filepath = str(path)
    bpy.ops.render.render(write_still=True)


def main(args):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    what = args[0]
    if what == "stl":
        body = shell()
        body.data.transform(Matrix.Scale(10, 4))
        bpy.ops.wm.stl_export(filepath=str(Path(args[1]).resolve()))
        return
    if what == "colours":
        scene, camera = studio(1600, 600, 64, side=18)
        softbox((-5, -34, 3), (0, 0, 2), (26, 16), 3500)  # something for the metal to reflect
        body = None
        # colour, frame of the film on its screen
        for i, (colour, frame) in enumerate((("white", 150), ("orange", 300), ("silver", 100), ("black", 250))):
            root, picture, body = device(colour, colour, body)
            show(picture, frame)
            x = (i - 1.5) * 4.9
            root.location = (x, abs(i - 1.5) * -0.5, 0)
            root.rotation_euler = (0, 0, math.radians(16 - i * 2))
        aim(camera, (0, -49, 13), (0, 0, 1.75))
        render(scene, Path(args[1]).resolve())
        return
    scene, camera = studio(800, 600, 20)
    root, picture, _ = device("sillcat", "orange")
    if what == "still":
        frame = int(args[1])
        show(picture, frame)
        pose(root, camera, frame)
        render(scene, Path(args[2]).resolve())
        return
    first, last = (int(a) for a in args[1:3]) if len(args) > 2 else (0, FRAMES - 1)
    out = HERE / "build/film"
    out.mkdir(parents=True, exist_ok=True)
    for frame in range(first, last + 1):
        path = out / f"{frame:04d}.png"
        if path.exists():
            continue
        show(picture, frame)
        pose(root, camera, frame)
        render(scene, path)


if __name__ == "__main__":
    main(sys.argv[1:])
