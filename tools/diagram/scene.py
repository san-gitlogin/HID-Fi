"""The 3D part of the README's architecture picture, without words: blender -b -P tools/diagram/scene.py -- out.png [scale percent] [samples]
A schematic of our own, not the layout of a real board. label.py writes the words; it reads the points saved here."""
import bpy, json, math, sys
from mathutils import Vector
from bpy_extras.object_utils import world_to_camera_view
A = sys.argv[sys.argv.index("--") + 1:]
OUT, PCT, SAMPLES = A[0], int(A[1]) if len(A) > 1 else 100, int(A[2]) if len(A) > 2 else 96
bpy.ops.wm.read_factory_settings(use_empty=True)
S = bpy.context.scene


def lin(h):
    return tuple(((c / 255 + .055) / 1.055) ** 2.4 if c > 10 else c / 255 / 12.92 for c in bytes.fromhex(h)) + (1,)


def mat(h, rough=.5, metal=0, glow=0):
    m = bpy.data.materials.new(h)
    m.use_nodes = True
    b = m.node_tree.nodes["Principled BSDF"]
    b.inputs["Base Color"].default_value = lin(h)
    b.inputs["Roughness"].default_value = rough
    b.inputs["Metallic"].default_value = metal
    if glow:
        b.inputs["Emission Color"].default_value = lin(h)
        b.inputs["Emission Strength"].default_value = glow
    return m


BOARD, METAL, DARK, KEY, PAPER = mat("2B2A31", .6), mat("B9B7BD", .32, 1), mat("1C1B20", .4), mat("45434D", .45), mat("E9E6E0", .5)
BLUE, LIT, PLAIN = mat("1E8FE0", .4), mat("35C6FF", .4, 0, .6), mat("8C8994", .45)


def finish(o, m, r, limit):
    o.data.materials.append(m)
    b = o.modifiers.new("b", "BEVEL")
    b.width, b.segments, b.harden_normals = min(r, limit), 4, True
    bpy.ops.object.shade_smooth()
    return o


def box(x, y, z, w, d, h, m, r=.05, parent=None):
    bpy.ops.mesh.primitive_cube_add(size=1, location=(x, y, z + h / 2))
    o = bpy.context.object
    o.scale = (w, d, h)
    bpy.ops.object.transform_apply(location=False, scale=True)
    o.parent = parent
    return finish(o, m, r, min(w, d, h) * .45)


def disc(x, y, z, r, h, m, parent=None):
    bpy.ops.mesh.primitive_cylinder_add(radius=r, depth=h, location=(x, y, z + h / 2), vertices=64)
    o = bpy.context.object
    o.parent = parent
    return finish(o, m, .03, h * .4)


def group(x, y, turn=0, size=1):
    e = bpy.data.objects.new("g", None)
    S.collection.objects.link(e)
    e.location, e.rotation_euler, e.scale = (x, y, 0), (0, 0, math.radians(turn)), (size, size, size)
    return e


def mini(x, y):
    """A small board: chip, microphone, button, light."""
    g = group(x, y, 0, 1.5)
    box(0, 0, 0, 1.5, 2.1, .16, BOARD, .06, g)
    box(-.05, .1, .16, .7, .7, .12, KEY, .03, g)
    box(0, 1.0, .1, .62, .42, .22, METAL, .07, g)          # its USB port
    disc(-.38, -.66, .16, .25, .2, METAL, g)               # microphone
    disc(-.38, -.66, .36, .1, .02, DARK, g)
    box(.4, -.72, .16, .34, .34, .12, PLAIN, .05, g)       # button
    disc(.48, .62, .16, .11, .12, LIT, g)                  # light


def cable(points, r, m):
    c = bpy.data.curves.new("c", "CURVE")
    c.dimensions, c.bevel_depth, c.bevel_resolution, c.resolution_u = "3D", r, 8, 24
    s = c.splines.new("BEZIER")
    s.bezier_points.add(len(points) - 1)
    for p, q in zip(s.bezier_points, points):
        p.co = q
        p.handle_left_type = p.handle_right_type = "AUTO"
    o = bpy.data.objects.new("c", c)
    S.collection.objects.link(o)
    c.materials.append(m)


def radio(a, b, n, lift):
    """Dots in an arc: what goes through the air."""
    for i in range(n):
        t = (i + .5) / n
        p = Vector(a).lerp(Vector(b), t)
        bpy.ops.mesh.primitive_uv_sphere_add(radius=.085, location=(p.x, p.y, p.z + lift * 4 * t * (1 - t)), segments=24, ring_count=12)
        bpy.context.object.data.materials.append(LIT)
        bpy.ops.object.shade_smooth()


# HID-Fi, in the middle
box(0, 0, 0, 3.0, 5.0, .24, BOARD, .1)
box(0, .95, .24, 2.1, 2.2, .42, BLUE, .1)                  # its radio module: the part that does the work
box(0, 2.3, .24, 2.1, .3, .05, KEY, .02)                   # antenna
for i in range(15):
    for x in (-1.32, 1.32):
        box(x, -2.0 + i * .29, .24, .13, .13, .04, METAL, .01)
for x in (-.62, .62):
    box(x, -2.3, .16, .8, .62, .3, METAL, .1)              # two USB ports
box(-.55, -.85, .24, .5, .5, .1, KEY, .03)
disc(.6, -.85, .24, .15, .12, LIT)
# The Minis
mini(-6.7, 1.9)
mini(-7.9, -2.7)
radio((-5.4, 1.9, .35), (-1.4, 1.1, .5), 9, .8)
radio((-6.6, -2.4, .35), (-1.4, -.1, .4), 11, .8)
# The phone, standing
g = group(.6, 5.6)
box(0, 0, 0, 2.3, .2, 4.4, DARK, .1, g)
box(0, -.1, .14, 2.08, .03, 4.12, PAPER, .01, g)
box(0, -.125, 1.75, 1.8, .02, 2.15, BLUE, .01, g)          # the trackpad on its dashboard
for i in range(4):
    box(-.69 + i * .46, -.125, .4, .36, .02, .36, PLAIN, .01, g)
    box(-.69 + i * .46, -.125, 1.0, .36, .02, .36, PLAIN, .01, g)
radio((.4, 5.2, .9), (.1, 2.5, .5), 6, .3)
# The computer
g = group(7.2, .6)
box(0, -.4, 0, 6.2, 4.2, .2, METAL, .1, g)
for r in range(4):
    for k in range(12):
        box(-2.53 + k * .46, .95 - r * .46, .2, .38, .38, .05, DARK, .02, g)
box(0, -1.68, .2, 2.2, 1.05, .015, PLAIN, .005, g)
s = group(7.2, .6)
bpy.ops.mesh.primitive_cube_add(size=1, location=(0, 0, 0))
bpy.ops.object.delete()
lid = bpy.data.objects.new("lid", None)
S.collection.objects.link(lid)
lid.location, lid.rotation_euler = (7.2, 2.35, .16), (math.radians(-14), 0, 0)
box(0, 0, 0, 6.2, .16, 4.0, METAL, .08, lid)
box(0, -.085, .16, 5.9, .02, 3.68, DARK, .01, lid)
box(-1.35, -.1, .7, 2.5, .02, 2.6, KEY, .01, lid)          # a window
box(1.45, -.1, 1.9, 2.3, .02, 1.4, BLUE, .01, lid)         # what HID-Fi Companion shows
box(1.45, -.1, .7, 2.3, .02, 1.0, KEY, .01, lid)
# The cable between them
box(.62, -2.95, .2, .5, .8, .24, DARK, .1)
cable([(.62, -3.3, .3), (1.5, -4.3, .12), (3.2, -4.0, .1), (3.4, -2.0, .1), (4.1, -1.0, .12)], .085, DARK)

S.render.film_transparent = True
bpy.ops.mesh.primitive_plane_add(size=120)
bpy.context.object.is_shadow_catcher = True


def area(loc, size, power):
    l = bpy.data.lights.new("l", "AREA")
    l.shape, l.size, l.energy = "DISK", size, power
    o = bpy.data.objects.new("l", l)
    S.collection.objects.link(o)
    o.location, o.rotation_euler = loc, (-Vector(loc)).to_track_quat("-Z", "Y").to_euler()


area((-8, -11, 16), 9, 2400)
area((13, 2, 12), 8, 900)
area((0, 15, 8), 9, 500)
w = bpy.data.worlds.new("w")
S.world, w.use_nodes = w, True
w.node_tree.nodes["Background"].inputs[0].default_value = (.9, .9, .92, 1)
w.node_tree.nodes["Background"].inputs[1].default_value = .45
c = bpy.data.cameras.new("c")
cam = bpy.data.objects.new("c", c)
S.collection.objects.link(cam)
S.camera, c.type, c.ortho_scale = cam, "ORTHO", 26
at, d = Vector((1.0, .5, .8)), Vector((.22, -1, .85)).normalized()
cam.location, cam.rotation_euler = at + d * 50, (-d).to_track_quat("-Z", "Y").to_euler()
R = S.render
R.resolution_x, R.resolution_y, R.resolution_percentage, R.engine = 2000, 1120, PCT, "CYCLES"
S.cycles.device, S.cycles.samples, S.cycles.use_denoising, S.cycles.max_bounces = "CPU", SAMPLES, True, 5
S.view_settings.view_transform = "Standard"
R.image_settings.file_format, R.image_settings.color_mode, R.filepath = "PNG", "RGBA", OUT
R.threads_mode, R.threads = "FIXED", 4
bpy.context.view_layer.update()
P = {"mini": (-6.7, 2.05, .45), "radio": (-5.42, -1.88, .92), "hidfi": (-.78, 1.1, .67), "phone": (.6, 5.5, 3.2), "usb": (3.35, -2.6, .15), "computer": (8.65, 1.75, 2.9)}
json.dump({k: [(q := world_to_camera_view(S, cam, Vector(v))).x, 1 - q.y] for k, v in P.items()}, open(OUT + ".json", "w"))
bpy.ops.render.render(write_still=True)
