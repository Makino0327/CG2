# ポンプアクション式ショットガンのOBJ/MTL/パレットPNGを生成する。
# 座標系はアサルトライフルと同じ。原点は右手で握るグリップの中央、OBJでは +Z が銃口方向、+Y が上。
# ゲーム側の読み込みでZが反転するため、ゲーム内ではローカル -Z が前方になる。
#
# 使い方（リポジトリのルートで実行）:
#   & 'C:/Program Files/Blender Foundation/Blender 4.4/blender.exe' --background --factory-startup `
#     --python-exit-code 1 --python tools/blender/build_shotgun_model.py -- [プレビュー出力先フォルダ]
# プレビュー出力先を渡すと、OBJを読み込み直して確認用の画像を描画する。

import math
import os
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT_DIR = os.path.join(ROOT, "project", "Resources", "shotgun")
NAME = "shotgun"
MATERIAL = "ShotgunPalette"

# パレットの色（sRGB）。インデックスがUVの列になる。
PALETTE = [
    (38, 40, 44),     # 0 機関部のガンメタル
    (22, 23, 26),     # 1 銃身の黒染め鋼
    (122, 72, 38),    # 2 ストックとグリップの木部
    (84, 48, 24),     # 3 フォアエンドの溝（濃い木部）
    (18, 18, 18),     # 4 リコイルパッドのゴム
    (196, 150, 64),   # 5 真鍮（照星・薬莢の底）
    (120, 122, 128),  # 6 明るい鋼（ボルト・アクションバー）
    (55, 55, 58),     # 7 トリガー
    (160, 30, 28),    # 8 シェルの赤い外装
    (6, 6, 6),        # 9 銃口内部
]
SWATCH = 24

# ---------------------------------------------------------------- 形状の組み立て

# 部品ごとの面 (頂点列, 法線列またはNone, 色)。ポンプは前後に動かすため別のOBJへ出力する。
parts = {"body": [], "pump": []}
current_part = "body"


def sub(a, b): return (a[0] - b[0], a[1] - b[1], a[2] - b[2])
def add(a, b): return (a[0] + b[0], a[1] + b[1], a[2] + b[2])
def mul(a, s): return (a[0] * s, a[1] * s, a[2] * s)
def dot(a, b): return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def norm(a):
    length = math.sqrt(dot(a, a))
    return (a[0] / length, a[1] / length, a[2] / length) if length > 1e-12 else (0.0, 0.0, 0.0)


def centroid(points):
    return mul(tuple(map(sum, zip(*points))), 1.0 / len(points))


def newell(points):
    # 凸多角形の面法線をNewell法で求める。
    nx = ny = nz = 0.0
    for i, p in enumerate(points):
        q = points[(i + 1) % len(points)]
        nx += (p[1] - q[1]) * (p[2] + q[2])
        ny += (p[2] - q[2]) * (p[0] + q[0])
        nz += (p[0] - q[0]) * (p[1] + q[1])
    return norm((nx, ny, nz))


def add_face(points, color, inside, normals=None):
    # inside は面の裏側にある点。法線がそこから離れる向きになるよう巻き順を揃える。
    if dot(newell(points), sub(centroid(points), inside)) < 0.0:
        points = points[::-1]
        normals = normals[::-1] if normals else None
    parts[current_part].append((points, normals, color))


def loft(rings, colors, cap_start=True, cap_end=True, smooth=False, cap_colors=None):
    # 同じ頂点数の断面を順につなぐ。colors は区間ごとの色（1つなら全区間共通）。
    if not isinstance(colors, (list, tuple)):
        colors = [colors] * (len(rings) - 1)
    centers = [centroid(r) for r in rings]
    count = len(rings[0])
    for k in range(len(rings) - 1):
        a, b = rings[k], rings[k + 1]
        mid = mul(add(centers[k], centers[k + 1]), 0.5)
        for i in range(count):
            j = (i + 1) % count
            quad = [a[i], a[j], b[j], b[i]]
            normals = None
            if smooth:
                normals = [norm(sub(a[i], centers[k])), norm(sub(a[j], centers[k])),
                           norm(sub(b[j], centers[k + 1])), norm(sub(b[i], centers[k + 1]))]
            add_face(quad, colors[k], mid, normals)
    cap_start_color, cap_end_color = cap_colors or (colors[0], colors[-1])
    if cap_start:
        add_face(list(rings[0]), cap_start_color, centers[1])
    if cap_end:
        add_face(list(rings[-1]), cap_end_color, centers[-2])


def circle(center, axis, radius, segments=16, phase=0.0):
    points = []
    for i in range(segments):
        t = phase + 2.0 * math.pi * i / segments
        c, s = math.cos(t) * radius, math.sin(t) * radius
        if axis == "z":
            points.append((center[0] + c, center[1] + s, center[2]))
        elif axis == "y":
            points.append((center[0] + c, center[1], center[2] + s))
        else:
            points.append((center[0], center[1] + c, center[2] + s))
    return points


def cylinder(center, axis, start, end, radius, color, segments=16, cap_colors=None, caps=(True, True)):
    def at(v):
        p = list(center)
        p["xyz".index(axis)] = v
        return tuple(p)
    loft([circle(at(start), axis, radius, segments), circle(at(end), axis, radius, segments)],
         color, caps[0], caps[1], smooth=True, cap_colors=cap_colors)


def section_z(z, x_half, y_bottom, y_top, chamfer, x_center=0.0):
    # Z軸に垂直な、角を面取りした八角形の断面。
    c = min(chamfer, x_half * 0.9, (y_top - y_bottom) * 0.45)
    xl, xr = x_center - x_half, x_center + x_half
    return [(xl + c, y_bottom, z), (xr - c, y_bottom, z), (xr, y_bottom + c, z), (xr, y_top - c, z),
            (xr - c, y_top, z), (xl + c, y_top, z), (xl, y_top - c, z), (xl, y_bottom + c, z)]


def section_y(y, z_center, x_half, z_half, chamfer):
    # Y軸に垂直な、面取りした八角形の断面（グリップやトリガー用）。
    c = min(chamfer, x_half * 0.9, z_half * 0.9)
    return [(-x_half + c, y, z_center - z_half), (x_half - c, y, z_center - z_half),
            (x_half, y, z_center - z_half + c), (x_half, y, z_center + z_half - c),
            (x_half - c, y, z_center + z_half), (-x_half + c, y, z_center + z_half),
            (-x_half, y, z_center + z_half - c), (-x_half, y, z_center - z_half + c)]


def box(x0, x1, y0, y1, z0, z1, color, chamfer=0.0):
    loft([section_z(z0, (x1 - x0) / 2, y0, y1, chamfer, (x0 + x1) / 2),
          section_z(z1, (x1 - x0) / 2, y0, y1, chamfer, (x0 + x1) / 2)], color)


def build():
    global current_part
    barrel_y = 0.195
    tube_y = 0.135

    # 機関部。銃身より少し太い箱型で、前後端を細く絞る。
    loft([section_z(-0.118, 0.028, 0.095, 0.226, 0.010),
          section_z(-0.105, 0.031, 0.090, 0.232, 0.011),
          section_z(0.195, 0.031, 0.090, 0.232, 0.011),
          section_z(0.207, 0.027, 0.098, 0.226, 0.010)], 0)
    # 射手から見て右側（OBJの -X）の排莢口から見えるボルト。
    box(-0.0335, -0.029, 0.166, 0.207, 0.035, 0.130, 6, 0.003)
    # 左右のピン。
    for z in (-0.060, 0.150):
        cylinder((0.0, 0.110, z), "x", -0.0335, 0.0335, 0.0045, 6, segments=10)

    # 銃身。先端は穴の開いたリングにする。
    muzzle_z, bore_depth, barrel_r, bore_r = 0.740, 0.045, 0.0175, 0.0110
    cylinder((0.0, barrel_y, 0.0), "z", 0.200, muzzle_z, barrel_r, 1, segments=20, caps=(True, False))
    outer = circle((0.0, barrel_y, muzzle_z), "z", barrel_r, 20)
    inner = circle((0.0, barrel_y, muzzle_z), "z", bore_r, 20)
    deep = circle((0.0, barrel_y, muzzle_z - bore_depth), "z", bore_r, 20)
    for i in range(20):
        j = (i + 1) % 20
        add_face([outer[i], outer[j], inner[j], inner[i]], 1, (0.0, barrel_y, muzzle_z - 1.0))
        # 穴の内壁は軸の方を向ける。
        wall = [inner[i], inner[j], deep[j], deep[i]]
        away = mul(add(sub(inner[i], (0.0, barrel_y, muzzle_z)), sub(inner[j], (0.0, barrel_y, muzzle_z))), 2.0)
        add_face(wall, 9, add(centroid(wall), away))
    add_face(deep, 9, (0.0, barrel_y, muzzle_z - 1.0))
    # 銃身上のリブと真鍮の照星。
    box(-0.005, 0.005, barrel_y + 0.012, barrel_y + 0.0225, 0.205, 0.732, 1, 0.002)
    cylinder((0.0, 0.0, 0.724), "y", barrel_y + 0.022, barrel_y + 0.031, 0.0042, 5, segments=10)

    # 銃身下のチューブマガジンと先端キャップ。
    cylinder((0.0, tube_y, 0.0), "z", 0.200, 0.662, 0.0155, 1, segments=16, caps=(True, False))
    cylinder((0.0, tube_y, 0.0), "z", 0.662, 0.688, 0.0168, 6, segments=16)
    # 銃身とマガジンを束ねるクランプ。
    box(-0.021, 0.021, tube_y - 0.022, barrel_y + 0.020, 0.618, 0.646, 0, 0.008)

    # ここからポンプと一緒に前後する部品。原点は本体と同じにする。
    current_part = "pump"
    # 機関部とフォアエンドをつなぐアクションバー。
    for side in (-1.0, 1.0):
        box(side * 0.0165 - 0.0025, side * 0.0165 + 0.0025, 0.140, 0.150, 0.200, 0.285, 6, 0.001)

    # 溝付きのポンプ（フォアエンド）。山と谷を交互に並べる。
    rings, colors = [], []
    z = 0.275
    rings.append(section_z(z, 0.026, 0.103, 0.168, 0.012))
    rings.append(section_z(z + 0.012, 0.030, 0.097, 0.173, 0.013))
    z += 0.012
    for rib in range(9):
        z_groove = z + 0.017
        rings.append(section_z(z_groove, 0.030, 0.097, 0.173, 0.013))
        colors.append(2)
        if rib == 8:
            break
        rings.append(section_z(z_groove + 0.002, 0.0275, 0.100, 0.173, 0.012))
        rings.append(section_z(z_groove + 0.006, 0.0275, 0.100, 0.173, 0.012))
        rings.append(section_z(z_groove + 0.008, 0.030, 0.097, 0.173, 0.013))
        colors.extend([3, 3, 3])
        z = z_groove + 0.008
    rings.append(section_z(z_groove + 0.012, 0.026, 0.103, 0.168, 0.012))
    colors = [2] + colors + [2]
    loft(rings, colors)
    current_part = "body"

    # ピストルグリップ。原点を通り、下ほど後ろへ傾ける。
    def grip_z(y): return 0.30 * y
    grip = [(0.098, 0.023, 0.028), (0.050, 0.024, 0.030), (0.000, 0.0245, 0.031),
            (-0.060, 0.025, 0.031), (-0.100, 0.026, 0.032), (-0.112, 0.029, 0.036), (-0.122, 0.028, 0.035)]
    loft([section_y(y, grip_z(y), w, d, 0.011) for y, w, d in grip], [2] * 5 + [4])

    # トリガーガード（前と下の枠）とトリガー。
    box(-0.0065, 0.0065, 0.036, 0.046, 0.028, 0.122, 0, 0.003)
    box(-0.0065, 0.0065, 0.036, 0.094, 0.110, 0.122, 0, 0.003)
    loft([section_y(0.092, 0.084, 0.0042, 0.0045, 0.0015), section_y(0.073, 0.083, 0.0042, 0.0045, 0.0015),
          section_y(0.058, 0.075, 0.0042, 0.0042, 0.0015)], 7)

    # 銃床。上辺はまっすぐ、下辺は肩当てに向けて下げる。末端はゴムのパッド。
    loft([section_z(-0.112, 0.027, 0.100, 0.226, 0.010),
          section_z(-0.170, 0.026, 0.080, 0.223, 0.011),
          section_z(-0.260, 0.029, 0.030, 0.219, 0.013),
          section_z(-0.350, 0.033, -0.020, 0.215, 0.014),
          section_z(-0.418, 0.036, -0.055, 0.213, 0.015)], 2)
    loft([section_z(-0.418, 0.037, -0.057, 0.215, 0.015),
          section_z(-0.448, 0.037, -0.057, 0.215, 0.015)], 4)

    # 機関部の左側（OBJの +X）に付けた予備シェル4発（真鍮側を下に向ける）。
    box(0.030, 0.036, 0.104, 0.222, 0.000, 0.126, 0, 0.003)
    for i in range(4):
        z = 0.0170 + i * 0.0305
        cylinder((0.0485, 0.0, z), "y", 0.100, 0.118, 0.0122, 5, segments=12)
        cylinder((0.0485, 0.0, z), "y", 0.118, 0.212, 0.0113, 8, segments=12)


# ---------------------------------------------------------------- 書き出し

PART_FILES = {
    "body": (NAME, "Shotgun", "ポンプ以外の本体。"),
    "pump": (NAME + "_pump", "ShotgunPump", "前後に動かすポンプとアクションバー。本体と同じ原点で、銃口側が初期位置。"),
}


def write_obj(part):
    filename, object_name, summary = PART_FILES[part]
    columns = len(PALETTE)
    positions, normal_list, normal_index = [], [], {}
    lines_f = []

    def normal_id(n):
        key = tuple(round(v, 6) for v in n)
        if key not in normal_index:
            normal_index[key] = len(normal_list) + 1
            normal_list.append(key)
        return normal_index[key]

    for points, normals, color in parts[part]:
        flat = newell(points)
        base = len(positions) + 1
        positions.extend(points)
        ids = [normal_id(normals[i] if normals else flat) for i in range(len(points))]
        for t in range(1, len(points) - 1):
            tri = (0, t, t + 1)
            lines_f.append("f " + " ".join(f"{base + k}/{color + 1}/{ids[k]}" for k in tri))

    xs, ys, zs = zip(*positions)
    with open(os.path.join(OUT_DIR, filename + ".obj"), "w", encoding="utf-8", newline="\n") as f:
        f.write(f"# ゲーム用のポンプアクション式ショットガンの{summary}\n")
        f.write("# 原点は右手で握るグリップの中央。OBJの +X は射手の左。\n")
        f.write("# OBJでの銃口中心は (0, 0.195, 0.740)。ゲーム内ではローカル -Z が前方。\n")
        f.write("# tools/blender/build_shotgun_model.py で生成。\n")
        f.write(f"mtllib {NAME}.mtl\no {object_name}\nusemtl {MATERIAL}\ns off\n")
        f.writelines(f"v {p[0]:.6f} {p[1]:.6f} {p[2]:.6f}\n" for p in positions)
        f.writelines(f"vt {(i + 0.5) / columns:.6f} 0.500000\n" for i in range(columns))
        f.writelines(f"vn {n[0]:.6f} {n[1]:.6f} {n[2]:.6f}\n" for n in normal_list)
        f.write("\n".join(lines_f) + "\n")
    print(f"{filename}: triangles={len(lines_f)} vertices={len(positions)} normals={len(normal_list)}")
    print(f"  bounds x[{min(xs):.3f},{max(xs):.3f}] y[{min(ys):.3f},{max(ys):.3f}] z[{min(zs):.3f},{max(zs):.3f}]")


def write_files():
    os.makedirs(OUT_DIR, exist_ok=True)
    for part in PART_FILES:
        write_obj(part)
    with open(os.path.join(OUT_DIR, NAME + ".mtl"), "w", encoding="utf-8", newline="\n") as f:
        f.write("# ショットガンの各部に共通のパレットを使う。\n")
        f.write(f"newmtl {MATERIAL}\nKd 1.0 1.0 1.0\nKs 0.18 0.18 0.18\nNs 64.0\nd 1.0\nillum 2\n")
        f.write(f"map_Kd {NAME}_palette.png\n")


def write_palette():
    import bpy
    width, height = SWATCH * len(PALETTE), SWATCH
    image = bpy.data.images.new("shotgun_palette", width, height, alpha=True)
    pixels = []
    for _y in range(height):
        for x in range(width):
            r, g, b = PALETTE[x // SWATCH]
            pixels.extend((r / 255.0, g / 255.0, b / 255.0, 1.0))
    image.pixels = pixels
    image.filepath_raw = os.path.join(OUT_DIR, NAME + "_palette.png")
    image.file_format = "PNG"
    image.save()


# ---------------------------------------------------------------- 確認用の描画

def import_shotgun():
    # 本体とポンプを読み込み、パレットの色が混ざらないよう最近傍で表示する。
    import bpy
    objects = []
    for filename, _object_name, _summary in PART_FILES.values():
        bpy.ops.wm.obj_import(filepath=os.path.join(OUT_DIR, filename + ".obj"))
        gun = bpy.context.selected_objects[0]
        # 読み込み時の軸変換をメッシュへ焼き込み、オブジェクトの変換を単位行列から始める。
        bpy.context.view_layer.objects.active = gun
        bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
        for material in gun.data.materials:
            for node in material.node_tree.nodes:
                if node.type == "TEX_IMAGE":
                    node.interpolation = "Closest"
                if node.type == "BSDF_PRINCIPLED":
                    node.inputs["Roughness"].default_value = 0.45
        objects.append(gun)
    return objects


def render_previews(preview_dir):
    import bpy
    from mathutils import Vector

    os.makedirs(preview_dir, exist_ok=True)
    bpy.ops.wm.read_factory_settings(use_empty=True)
    import_shotgun()

    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    scene.cycles.device = "CPU"
    scene.cycles.samples = 96
    scene.cycles.use_denoising = True
    scene.render.resolution_x, scene.render.resolution_y = 1600, 900
    scene.render.film_transparent = False
    world = bpy.data.worlds.new("World")
    scene.world = world
    world.use_nodes = True
    world.node_tree.nodes["Background"].inputs["Color"].default_value = (0.42, 0.45, 0.50, 1.0)
    world.node_tree.nodes["Background"].inputs["Strength"].default_value = 0.6

    # 床と照明。インポート後の銃は Blender 座標で銃口が -Y、上が +Z。
    bpy.ops.mesh.primitive_plane_add(size=20, location=(0, 0, -0.16))
    floor = bpy.context.object
    floor_mat = bpy.data.materials.new("Floor")
    floor_mat.use_nodes = True
    floor_mat.node_tree.nodes["Principled BSDF"].inputs["Base Color"].default_value = (0.30, 0.32, 0.35, 1)
    floor.data.materials.append(floor_mat)
    for loc, energy, size in (((1.5, 0.6, 2.0), 220, 1.5), ((-1.8, -0.8, 1.2), 90, 2.0), ((0.0, 2.5, 1.0), 80, 1.0)):
        bpy.ops.object.light_add(type="AREA", location=loc)
        light = bpy.context.object
        light.data.energy, light.data.size = energy, size
        light.rotation_euler = (Vector((0, -0.15, 0.1)) - Vector(loc)).to_track_quat("-Z", "Y").to_euler()

    bpy.ops.object.camera_add()
    camera = bpy.context.object
    scene.camera = camera
    target = Vector((0.0, -0.15, 0.08))
    shots = {
        "shotgun_left.png": (Vector((-2.2, -0.15, 0.10)), "ORTHO", 1.30),
        "shotgun_right.png": (Vector((2.2, -0.15, 0.10)), "ORTHO", 1.30),
        "shotgun_three_quarter.png": (Vector((1.05, -1.25, 0.55)), "PERSP", 0.0),
    }
    for filename, (location, kind, ortho) in shots.items():
        camera.location = location
        camera.rotation_euler = (target - location).to_track_quat("-Z", "Y").to_euler()
        camera.data.type = kind
        if kind == "ORTHO":
            camera.data.ortho_scale = ortho
        else:
            camera.data.lens = 50
        scene.render.filepath = os.path.join(preview_dir, filename)
        bpy.ops.render.render(write_still=True)
        print("rendered", scene.render.filepath)


if __name__ == "__main__":
    args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    build()
    write_files()
    write_palette()
    if args:
        render_previews(os.path.abspath(args[0]))
