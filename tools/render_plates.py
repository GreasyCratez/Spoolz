"""Spoolz's panel, rendered in Blender 5.x (Cycles).

    python tools/panel_paint.py
    blender -b -P tools/render_plates.py -- --all [--draft]
    blender -b -P tools/render_plates.py -- --page CONSOLE [--page TAPE ...] [--selector] [--draft]

Writes tools/chassis/plate_<page>.png, 
selector_<n>.png (the Station knob in its five places) and pointer.json. The normal build never runs Blender: the plates
are checked in. All geometry is original; positions come from panel_geom.py in screen pixels.
"""
import json
import math
import sys
from pathlib import Path

import bmesh
import bpy
from mathutils import Vector

TOOLS = Path(__file__).resolve().parent
sys.path.insert(0, str(TOOLS))
import panel_geom as G  # noqa: E402

ARGS = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
DRAFT = "--draft" in ARGS
RUN_ALL = "--all" in ARGS
PAGES_TO_RENDER = G.PAGES if RUN_ALL else [b for a, b in zip(ARGS, ARGS[1:]) if a == "--page"]
OUT = TOOLS / "chassis"
T = math.radians(G.TILT)
ST, CT = math.sin(T), math.cos(T)
Z = G.PANEL_Z
B = Z + G.PLATE_Z                 # the top of a silver plate: knobs, glasses and keys stand on it
EXPOSURE = 0.60


def wx(px):
    return (px - G.W / 2.0) / G.PPU


def wy(py, z):
    return ((G.H / 2.0 - py) / G.PPU - z * ST) / CT


def srgb(c):
    return tuple(((v / 255.0) / 12.92) if v / 255.0 <= 0.04045 else (((v / 255.0) + 0.055) / 1.055) ** 2.4 for v in c)


def setup_scene():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    scene.cycles.samples = 48 if DRAFT else 192
    scene.cycles.use_denoising = True
    prefs = bpy.context.preferences.addons["cycles"].preferences
    for backend in ("OPTIX", "CUDA", "HIP", "METAL"):
        try:
            prefs.compute_device_type = backend
            prefs.refresh_devices()
            if any(dev.type == backend for dev in prefs.devices):
                for dev in prefs.devices:
                    dev.use = dev.type == backend
                scene.cycles.device = "GPU"
                break
        except (TypeError, RuntimeError):
            continue
    scene.render.resolution_x, scene.render.resolution_y = G.W, G.H
    scene.render.resolution_percentage = 100
    scene.render.image_settings.color_mode = "RGB"
    scene.world = bpy.data.worlds.new("Studio")
    scene.world.use_nodes = True
    scene.world.node_tree.nodes["Background"].inputs[0].default_value = (0.60, 0.62, 0.66, 1)
    scene.world.node_tree.nodes["Background"].inputs[1].default_value = 0.55
    scene.view_settings.view_transform = "Standard"
    scene.view_settings.look = "None"
    scene.view_settings.exposure = EXPOSURE
    return scene


def material(name, color, metal=0.0, rough=0.4, coat=0.0, spec=None):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    p = m.node_tree.nodes["Principled BSDF"]
    p.inputs["Base Color"].default_value = (*color, 1)
    p.inputs["Metallic"].default_value = metal
    p.inputs["Roughness"].default_value = rough
    if coat:
        p.inputs["Coat Weight"].default_value = coat
        p.inputs["Coat Roughness"].default_value = 0.10
    if spec is not None:
        p.inputs["Specular IOR Level"].default_value = spec
    return m


def grain(m, scale, strength):
    nt = m.node_tree
    noise = nt.nodes.new("ShaderNodeTexNoise")
    noise.inputs["Scale"].default_value = scale
    bump = nt.nodes.new("ShaderNodeBump")
    bump.inputs["Strength"].default_value = strength
    bump.inputs["Distance"].default_value = 0.01
    nt.links.new(noise.outputs["Fac"], bump.inputs["Height"])
    nt.links.new(bump.outputs["Normal"], nt.nodes["Principled BSDF"].inputs["Normal"])
    return m


def projected(m, picture, x0, y0, w, h, z, top_only=None, emit=0.0):
    nt = m.node_tree
    bsdf = nt.nodes["Principled BSDF"]
    geo = nt.nodes.new("ShaderNodeNewGeometry")
    mp = nt.nodes.new("ShaderNodeMapping")
    mp.inputs["Scale"].default_value = (G.PPU / w, G.PPU * CT / h, 1)
    mp.inputs["Location"].default_value = ((G.W / 2.0 - x0) / w, 1.0 - (G.H / 2.0 - y0) / h + z * ST * G.PPU / h, 0)
    tex = nt.nodes.new("ShaderNodeTexImage")
    tex.image = bpy.data.images.load(str(OUT / picture))
    tex.extension = "EXTEND"
    tex.interpolation = "Cubic"
    nt.links.new(geo.outputs["Position"], mp.inputs["Vector"])
    nt.links.new(mp.outputs["Vector"], tex.inputs["Vector"])
    out = tex.outputs["Color"]
    if top_only is not None:
        sep = nt.nodes.new("ShaderNodeSeparateXYZ")
        top = nt.nodes.new("ShaderNodeMapRange")
        top.inputs["From Min"].default_value, top.inputs["From Max"].default_value = 0.55, 0.90
        mix = nt.nodes.new("ShaderNodeMix")
        mix.data_type = "RGBA"
        mix.inputs["A"].default_value = (*top_only, 1)
        nt.links.new(geo.outputs["Normal"], sep.inputs["Vector"])
        nt.links.new(sep.outputs["Z"], top.inputs["Value"])
        nt.links.new(top.outputs["Result"], mix.inputs["Factor"])
        nt.links.new(out, mix.inputs["B"])
        out = mix.outputs["Result"]
    nt.links.new(out, bsdf.inputs["Base Color"])
    if emit:
        nt.links.new(out, bsdf.inputs["Emission Color"])
        bsdf.inputs["Emission Strength"].default_value = emit
    return m


def finish(o, name, mat, bevel=0.0, segments=4):
    o.name = name
    o.data.materials.append(mat)
    if bevel:
        mod = o.modifiers.new("Rolled edge", "BEVEL")
        mod.width, mod.segments = bevel, segments
        normal = o.modifiers.new("Machined normals", "WEIGHTED_NORMAL")
        normal.keep_sharp = True
    return o


def box(name, loc, dims, mat, bevel=0.03, segments=4):
    bpy.ops.mesh.primitive_cube_add(size=1, location=loc)
    o = bpy.context.object
    o.dimensions = dims
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
    return finish(o, name, mat, bevel, segments)


def slab(name, x0, y0, x1, y1, z1, h, mat, bevel=0.03, segments=4):
    ya, yb = wy(y0, z1), wy(y1, z1)
    return box(name, (wx((x0 + x1) / 2.0), (ya + yb) / 2.0, z1 - h / 2.0),
               ((x1 - x0) / G.PPU, ya - yb, h), mat, bevel, segments)


def lathe(scene, name, x, y, z0, profile, mat, flutes=0, depth=0.0, seg=200):
    bm = bmesh.new()
    loops = []
    for zf, rf, kw in profile:
        loop = []
        for i in range(seg):
            a = i * math.tau / seg
            g = (0.5 - 0.5 * math.cos(flutes * a)) ** 1.6 if flutes else 0.0
            r = rf * (1.0 - depth * kw * g)
            loop.append(bm.verts.new((r * math.cos(a), r * math.sin(a), zf)))
        loops.append(loop)
    for la, lb in zip(loops, loops[1:]):
        for i in range(seg):
            j = (i + 1) % seg
            bm.faces.new((la[i], la[j], lb[j], lb[i]))
    bm.faces.new(loops[-1])
    bm.faces.new(list(reversed(loops[0])))
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    for f in me.polygons:
        f.use_smooth = len(f.vertices) == 4
    o = bpy.data.objects.new(name, me)
    o.location = (x, y, z0)
    scene.collection.objects.link(o)
    me.materials.append(mat)
    return o


def wood_mat(name, dark, light, sx, sy):
    m = material(name, srgb(light), 0.0, 0.62, 0.0, 0.2)
    nt = m.node_tree
    geo, mp = nt.nodes.new("ShaderNodeNewGeometry"), nt.nodes.new("ShaderNodeMapping")
    mp.inputs["Scale"].default_value = (sx, sy, 5.0)
    tex = nt.nodes.new("ShaderNodeTexNoise")
    tex.inputs["Scale"].default_value, tex.inputs["Detail"].default_value = 2.0, 5.0
    ramp = nt.nodes.new("ShaderNodeValToRGB")
    e = ramp.color_ramp.elements
    e[0].position, e[0].color = 0.30, (*srgb(dark), 1)
    e[1].position, e[1].color = 0.72, (*srgb(light), 1)
    nt.links.new(geo.outputs["Position"], mp.inputs["Vector"])
    nt.links.new(mp.outputs["Vector"], tex.inputs["Vector"])
    nt.links.new(tex.outputs["Fac"], ramp.inputs["Fac"])
    nt.links.new(ramp.outputs["Color"], nt.nodes["Principled BSDF"].inputs["Base Color"])
    return m


def lights():
    def area(name, loc, power, color, size, height, aim=(0, 0, 0.3)):
        bpy.ops.object.light_add(type="AREA", location=loc)
        o = bpy.context.object
        o.name = name
        o.rotation_euler = (Vector(aim) - o.location).to_track_quat("-Z", "Y").to_euler()
        o.data.energy, o.data.color = power, color
        o.data.shape = "RECTANGLE"
        o.data.size, o.data.size_y = size, height
    area("Key softbox", (-8, 6, 15), 760, (1.0, 0.985, 0.96), 14, 8)
    area("Front fill", (2, -12, 9), 260, (1.0, 0.99, 0.98), 14, 4)
    area("Right edge", (12, 2, 7), 200, (0.92, 0.96, 1.0), 4, 8)
    area("Back strip", (0, 10, 7), 220, (1.0, 0.98, 0.95), 13, 1.2)


def camera(scene, x, y, z, units):
    bpy.ops.object.camera_add(location=(x, y - ST * 40, z + CT * 40), rotation=(T, 0, 0))
    cam = bpy.context.object
    cam.data.type = "ORTHO"
    cam.data.ortho_scale = units
    cam.data.clip_end = 500
    scene.camera = cam


def render_selector():
    """the black pointer knob of the station switch, alone, with its shadow"""
    for n in range(5):
        scene = setup_scene()
        scene.render.film_transparent = True
        scene.render.image_settings.color_mode = "RGBA"
        scene.render.resolution_x = scene.render.resolution_y = 96
        scene.cycles.samples = 48 if DRAFT else 256
        plate = box("Ground", (0, 0, -0.05), (4, 4, 0.1), material("Ground", srgb(G.SILVER), 0, 0.5), 0)
        plate.is_shadow_catcher = True
        black = material("Bakelite", (0.012, 0.012, 0.013), 0.0, 0.30, 0.3)
        white = material("Line", srgb((244, 244, 240)), 0.0, 0.5)
        R = G.KNOB[0]
        lathe(scene, "Skirt", 0, 0, 0, [(0, .66 * R, 0), (.02, .68 * R, 0), (.05, .66 * R, 0), (.09, .50 * R, 0)], black)
        a = -math.radians(-G.SWEEP / 2 + G.SWEEP * n / 4)
        # a tapering body with a blunt tail and a pointed nose
        side = [(-.98, .18), (-.88, .30), (-.55, .36), (.05, .34), (.62, .20), (1.12, .035)]
        outline = [(w * R, v * R) for v, w in side] + [(-w * R, v * R) for v, w in reversed(side)]
        bm = bmesh.new()
        rings = []
        for z, k in ((.05, 1.0), (.26, .90), (.30, .78)):
            rings.append([bm.verts.new((x * k, y * (k if y < 0 else (1 + k) / 2), z)) for x, y in outline])
        for la, lb in zip(rings, rings[1:]):
            for i in range(len(la)):
                j = (i + 1) % len(la)
                bm.faces.new((la[j], la[i], lb[i], lb[j]))
        bm.faces.new(list(reversed(rings[-1])))
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
        me = bpy.data.meshes.new("Pointer")
        bm.to_mesh(me)
        bm.free()
        o = bpy.data.objects.new("Pointer", me)
        scene.collection.objects.link(o)
        finish(o, "Pointer", black, 0.012, 3)
        line = box("Line", (0, .50 * R, .302), (.044, .84 * R, .008), white, 0)
        for q in (o, line):
            q.location = Vector((q.location.x * math.cos(a) - q.location.y * math.sin(a), q.location.x * math.sin(a) + q.location.y * math.cos(a), q.location.z))
            q.rotation_euler = (0, 0, a)
        lights()
        camera(scene, 0, 0, 0, 0.96)
        scene.render.filepath = str(OUT / ("selector_%d.png" % n))
        bpy.ops.render.render(write_still=True)


def render_page(page_name):
    scene = setup_scene()
    PANEL, PLATE = srgb(G.WHITE), srgb(G.SILVER)
    black = material("Knob black", (0.014, 0.014, 0.015), 0.0, 0.36, 0.15)
    spun = material("Spun silver", (0.80, 0.81, 0.82), 1.0, 0.30)
    chrome = material("Chrome", (0.80, 0.81, 0.83), 1.0, 0.16)
    bezel = material("Bezel", (0.52, 0.53, 0.55), 1.0, 0.32)
    rim = material("Window rim", (0.020, 0.020, 0.022), 0.0, 0.30, 0.3)
    slot = material("Slot", (0.002, 0.002, 0.003), 0.0, 0.8)
    glass = material("Readout glass", (0.006, 0.006, 0.006), 0.0, 0.45, 0.0, 0.10)
    lens = material("Big glass", (0.004, 0.004, 0.004), 0.0, 0.45, 0.0, 0.05)
    steel = material("Screw", (0.66, 0.67, 0.68), 1.0, 0.30)
    base = material("Chassis", (0.010, 0.010, 0.011), 0.0, 0.6)

    R, KH = G.KNOB

    def knob(px, py):
        x, y, h = wx(px), wy(py, B), KH
        lathe(scene, "Knob skirt", x, y, B, [
            (0, 0.965 * R, 0), (0.04 * h, R, 0), (0.12 * h, R, 0), (0.18 * h, 0.94 * R, 0), (0.24 * h, 0.80 * R, 0)], black)
        lathe(scene, "Knob grip", x, y, B, [
            (0.20 * h, 0.80 * R, 0), (0.25 * h, 0.80 * R, 1), (0.90 * h, 0.76 * R, 1), (0.97 * h, 0.735 * R, 0), (0.985 * h, 0.70 * R, 0)],
            black, flutes=36, depth=0.05, seg=360)
        lathe(scene, "Knob top", x, y, B, [(0.96 * h, 0.67 * R, 0), (1.0 * h, 0.665 * R, 0), (1.012 * h, 0.64 * R, 0), (1.004 * h, 0.02 * R, 0)], spun)
        for q in (0.56, 0.47, 0.38, 0.29, 0.20):                   # the turning marks
            lathe(scene, "Turning", x, y, B, [(1.004 * h, (q + .014) * R, 0), (1.017 * h, q * R, 0), (1.004 * h, (q - .014) * R, 0)], spun)

    def window(q):
        x0, y0, x1, y1 = q
        slab("Well", x0 - 2, y0 - 2, x1 + 2, y1 + 2, B + 0.004, 0.02, slot, 0)
        slab("Glass", x0, y0, x1, y1, B + 0.012, 0.02, glass, 0)
        w = 4
        for a in ((x0 - w, y0 - w, x1 + w, y0), (x0 - w, y1, x1 + w, y1 + w),
                  (x0 - w, y0 - w, x0, y1 + w), (x1, y0 - w, x1 + w, y1 + w)):
            slab("Rim", *a, B + 0.040, 0.06, rim, 0.014, 3)

    def big_glass(q):
        x0, y0, x1, y1 = q
        slab("Big well", x0 - 3, y0 - 3, x1 + 3, y1 + 3, B + 0.005, 0.02, slot, 0)
        slab("Big glass", x0, y0, x1, y1, B + 0.014, 0.02, lens, 0)
        b = 5
        for a in ((x0 - b, y0 - b, x1 + b, y0), (x0 - b, y1, x1 + b, y1 + b),
                  (x0 - b, y0 - b, x0, y1 + b), (x1, y0 - b, x1 + b, y1 + b)):
            slab("Big bezel", *a, B + 0.060, 0.09, bezel, 0.018, 4)

    def key(name, q):
        x0, y0, x1, y1 = q
        slab("Key well", x0 - 3, y0 - 3, x1 + 3, y1 + 3, B + 0.006, 0.02, slot, 0)
        cap = srgb((236, 233, 224) if name.startswith("pick") or name in ("bropen", "brfolder") else (36, 36, 38))
        m = projected(material("Key " + name, cap, 0.0, 0.42, 0.12), "key_%s.png" % name, x0, y0, x1 - x0, y1 - y0, B + 0.12, top_only=cap)
        slab("Key cap", x0, y0, x1, y1, B + 0.12, 0.14, m, 0.036, 6)

    def screw(px, py, z, r=0.075, turn=0.0):
        x, y = wx(px), wy(py, z)
        lathe(scene, "Screw", x, y, z, [(0, r, 0), (0.015, r, 0), (0.03, 0.8 * r, 0), (0.035, 0.5 * r, 0), (0.035, 0.01, 0)], steel, seg=40)
        o = box("Screw slot", (x, y, z + 0.034), (1.5 * r, 0.22 * r, 0.02), slot, 0)
        o.rotation_euler = (0, 0, turn)

    def machine():
        """the lid is off: tapes, capstan, rail, key tails, keys"""
        x0, y0, x1, y1 = G.BAY
        slab("Bay", x0, y0, x1, y1, Z + 0.006, 0.02, slot, 0)
        white = material("Lip", PANEL, 0.0, 0.40, 0.25)
        b = 9
        for a in ((x0 - b, y0 - b, x1 + b, y0), (x0 - b, y1, x1 + b, y1 + b), (x0 - b, y0 - 3, x0, y1 + 3), (x1, y0 - 3, x1 + b, y1 + 3)):
            slab("Lip", *a, Z + 0.11, 0.14, white, 0.030, 5)
        tape = material("Tape", srgb((86, 56, 38)), 0.0, 0.24, 0.35)
        for k in range(35):
            a, c = G.tape_x(k)
            slab("Tape", a + 1.1, G.TAPE_TOP - 4, c - 1.1, G.TAPE_BOT + 10, Z + 0.03, 0.02, tape, 0.004, 2)
        for py, r in ((G.TAPE_TOP + 8, .045), (G.TAPE_BOT - 6, .055)):   # a guide rod and the capstan
            bpy.ops.mesh.primitive_cylinder_add(radius=r, depth=(x1 - x0) / G.PPU, vertices=64, location=(wx((x0 + x1) / 2), wy(py, Z + .03 + r), Z + .03 + r), rotation=(0, math.pi / 2, 0))
            o = bpy.context.object
            o.data.materials.append(chrome)
            for f in o.data.polygons:
                f.use_smooth = True
        wood = wood_mat("Key tails", (150, 104, 60), (212, 168, 112), 9.0, 0.7)
        felt = material("Felt", srgb((150, 30, 28)), 0.0, 0.95)
        for k in range(35):
            a, c = G.tape_x(k)
            slab("Tail", a + .7, G.RAIL_Y[1] - 10, c - .7, G.KEYS_Y[0] + 14, Z + 0.09, 0.08, wood, 0.010, 2)
            px = (a + c) / 2
            lathe(scene, "Adjuster", wx(px), wy(268 + 7 * (k % 2), Z + .09), Z + .09, [(0, .030, 0), (.025, .030, 0), (.03, .012, 0)], steel, seg=20)
        slab("Felt", x0, G.KEYS_Y[0] - 5, x1, G.KEYS_Y[0] + 2, Z + 0.115, 0.03, felt, 0.008, 2)
        rail = material("Rail", (0.72, 0.73, 0.74), 1.0, 0.36)
        slab("Rail", x0 + 1, *(G.RAIL_Y[0], x1 - 1, G.RAIL_Y[1]), Z + 0.24, 0.10, rail, 0.014, 3)
        slab("Rail lip", x0 + 1, G.RAIL_Y[0] - 1, x1 - 1, G.RAIL_Y[0] + 5, Z + 0.29, 0.10, rail, 0.010, 3)
        for px in (x0 + 16, (x0 + x1) / 2, x1 - 16):
            screw(px, G.RAIL_Y[1] - 8, Z + 0.24, 0.05, px)
        ivory = material("White key", srgb((246, 245, 240)), 0.0, 0.26, 0.35)
        ebony = material("Black key", (0.006, 0.006, 0.007), 0.0, 0.34, 0.12, 0.25)
        wz, bz = Z + 0.15, Z + 0.27
        for k in range(35):
            a, c = G.key_x(k)
            if G.is_black(G.LOW + k):
                slab("Black key", a, G.KEYS_Y[0], c, G.BLACK_Y, bz, 0.22, ebony, 0.022, 4)
            else:
                slab("White key", a + .55, G.KEYS_Y[0], c - .55, G.KEYS_Y[1], wz, 0.14, ivory, 0.016, 3)

    slab("Chassis", -120, -120, G.W + 120, G.H + 160, 0.10, 0.4, base, 0)
    panel_m = projected(material("White paint", PANEL, 0.0, 0.46, 0.10, 0.25), "print_%s.png" % page_name.lower(), 0, 0, G.W, G.H, Z, top_only=PANEL)
    slab("Panel", G.CHEEK - 2, -60, G.W - G.CHEEK + 2, G.H + 90, Z, 0.30, panel_m, 0.02, 3)
    cheek = grain(material("Painted wood", srgb((240, 238, 231)), 0.0, 0.36, 0.30), 26.0, 0.10)
    slab("Cheek L", -80, -90, G.CHEEK - 3, G.H + 140, Z + 0.34, 0.9, cheek, 0.10, 10)
    slab("Cheek R", G.W - G.CHEEK + 3, -90, G.W + 80, G.H + 140, Z + 0.34, 0.9, cheek, 0.10, 10)
    silver = projected(material("Brushed silver", PLATE, 0.55, 0.40), "print_%s.png" % page_name.lower(), 0, 0, G.W, G.H, B, top_only=PLATE)
    for n, (x0, y0, x1, y1) in enumerate(G.plates(page_name)):
        slab("Plate", x0, y0, x1, y1, B, 0.05, silver, 0.010, 3)
        for q, (px, py) in enumerate(((x0 + 12, y0 + 14), (x1 - 12, y0 + 14), (x0 + 12, y1 - 11), (x1 - 12, y1 - 11))):
            if q > 1 and (x0, y0, x1, y1) in (G.TRACK_FRAME, G.LIST_FRAME):       # keys sit there
                continue
            screw(px, py, B, 0.05, 1.3 * n + 0.9 * q)

    for i, cell in G.cells(page_name):
        p = G.parts(cell)
        if G.panel.params[i][0] != "station":                      # that one is drawn by the skin, it turns as a whole
            knob(*p["knob"])
        window(p["window"])
    for q in G.glasses(page_name):
        big_glass(q)
    for name, q in G.keys(page_name).items():
        key(name, q)
    if page_name == "CONSOLE":
        machine()
        for y in G.TRACK_ROW:
            window((G.NAME_X[0], y + 3, G.NAME_X[1], y + G.TRACK_H - 3))
    screw(50, G.HEADER_Y, Z, 0.065, 0.5)
    jx, jy = wx(G.JEWEL[0]), wy(G.JEWEL[1], Z)
    lathe(scene, "Jewel ring", jx, jy, Z, [(0, .135, 0), (.035, .135, 0), (.05, .118, 0), (.035, .098, 0)], chrome, seg=64)
    red = material("Jewel", srgb((168, 8, 6)), 0.0, 0.16, 0.5)
    red.node_tree.nodes["Principled BSDF"].inputs["Emission Color"].default_value = (*srgb((235, 34, 20)), 1)
    red.node_tree.nodes["Principled BSDF"].inputs["Emission Strength"].default_value = 0.10
    gem = lathe(scene, "Jewel", jx, jy, Z, [(0, .10, 0), (.04, .098, 0), (.085, .074, 0), (.11, .036, 0), (.115, .004, 0)], red, seg=12)
    for f in gem.data.polygons:
        f.use_smooth = False                                      # cut facets
    lights()
    camera(scene, 0, 0, 0, G.W / G.PPU)
    (OUT / "pointer.json").write_text(json.dumps(dict(
        dy=round(-KH * 1.012 * ST * G.PPU, 2), rx=round(R * G.CAP * G.PPU, 2), ry=round(R * G.CAP * CT * G.PPU, 2)), indent=1) + "\n")
    name = ("draft_%s.png" if DRAFT else "plate_%s.png") % page_name.lower()
    scene.render.filepath = str(OUT / name)
    bpy.ops.render.render(write_still=True)


for pname in PAGES_TO_RENDER:
    print("Rendering", pname, flush=True)
    render_page(pname)
if RUN_ALL or "--selector" in ARGS:
    render_selector()
