"""SWATの前転（Roll）から、後転・左右への横転がりを作り、SwatRoll.gltf に書き出す。

元の Roll は Body（体全体の根元の骨）が左右の軸まわりに1回転する前転になっている。
手足の丸まり方はそのまま使い、Body の回転軸と位置のずれだけを鉛直軸まわりに回して向きを変える。
Body の外にある足先の骨（Foot / PT）は、体から見た位置を保つように付け直す。
ゲームでは移動方向（体の向きに対する前後左右）に合わせて4本から選ぶ。

使い方（リポジトリのルートで実行）:
  & 'C:/Program Files/Blender Foundation/Blender 4.4/blender.exe' --background --factory-startup `
    --python-exit-code 1 --python tools/blender/build_roll_animations.py -- [プレビュー出力先フォルダ]
"""

import copy
import json
import math
import sys
from pathlib import Path

from mathutils import Matrix, Quaternion, Vector

sys.path.insert(0, str(Path(__file__).resolve().parent))
import build_two_hand_animations as swat

# ゲーム側の移動モーションと同じ並び（前・後・左・右）。glTF ではキャラクターの左が +X。
DIRECTIONS = [("Roll_Forward", 0.0), ("Roll_Back", math.pi), ("Roll_Left", math.pi / 2), ("Roll_Right", -math.pi / 2)]


def source_roll():
    # 元の Roll の各チャンネルを、骨番号・種類・時刻・値のまま読み出す。
    animation = next(a for a in swat.model["animations"] if a["name"] == "Roll")
    channels = []
    for channel in animation["channels"]:
        sampler = animation["samplers"][channel["sampler"]]
        assert sampler.get("interpolation", "LINEAR") == "LINEAR"
        channels.append((channel["target"]["node"], channel["target"]["path"],
                         [t[0] for t in swat.read_accessor(sampler["input"])],
                         swat.read_accessor(sampler["output"])))
    return channels


def sample(channels, node, path, t):
    # キーの間を線形（回転は球面線形）に補間し、キーが無ければ骨の初期値を返す。
    for target, kind, times, values in channels:
        if target != node or kind != path:
            continue
        if t <= times[0]:
            index, u = 0, 0.0
        elif t >= times[-1]:
            index, u = len(times) - 2, 1.0
        else:
            index = max(i for i in range(len(times) - 1) if times[i] <= t)
            u = (t - times[index]) / (times[index + 1] - times[index])
        a, b = values[index], values[index + 1]
        if path == "rotation":
            return Quaternion((a[3], *a[:3])).slerp(Quaternion((b[3], *b[:3])), u)
        return Vector(a).lerp(Vector(b), u)
    rest = swat.nodes[node]
    if path == "rotation":
        r = rest.get("rotation", [0, 0, 0, 1])
        return Quaternion((r[3], *r[:3]))
    return Vector(rest.get(path, [0, 0, 0] if path == "translation" else [1, 1, 1]))


def local_matrix(channels, node, t):
    return Matrix.LocRotScale(sample(channels, node, "translation", t), sample(channels, node, "rotation", t),
                              sample(channels, node, "scale", t))


def turned_roll(channels, yaw):
    # Body の親（Root）の座標で、モデルの鉛直軸まわりに yaw だけ回した回転を作る。
    body = swat.indices["Body"]
    root = swat.parents[body]
    parent = swat.world(swat.base, root).to_quaternion()
    turn = parent.inverted() @ Quaternion((0, 1, 0), yaw) @ parent

    def turned_body(t):
        # 立った姿勢からの差分の回転だけを回し、転がる軸を前後から左右などへ向け替える。
        # 体の前後へのずれも同じく向け替え、高さはそのまま使う。
        rest_rotation = sample(channels, body, "rotation", 0.0)
        rest_translation = sample(channels, body, "translation", 0.0)
        delta = sample(channels, body, "rotation", t) @ rest_rotation.inverted()
        rotation = turn @ delta @ turn.inverted() @ rest_rotation
        translation = rest_translation + turn @ (sample(channels, body, "translation", t) - rest_translation)
        return translation, rotation

    # 足先とひざの向き（Foot / PT）は Body ではなく Root の子なので、
    # 元の動きでの「体から見た位置」を保ったまま、向け替えた体に付け直す。
    attached = {node for node in swat.indices.values() if swat.parents.get(node) == root and node != body}
    result = []
    for node, path, times, values in channels:
        if node == body and path in ("rotation", "translation"):
            index = 1 if path == "rotation" else 0
            converted = [turned_body(t)[index] for t in times]
            values = [(q.x, q.y, q.z, q.w) for q in converted] if path == "rotation" else [tuple(v) for v in converted]
        elif node in attached and path in ("rotation", "translation"):
            converted = []
            for t in times:
                translation, rotation = turned_body(t)
                original_body = local_matrix(channels, body, t)
                new_body = Matrix.LocRotScale(translation, rotation, sample(channels, body, "scale", t))
                moved = new_body @ original_body.inverted() @ local_matrix(channels, node, t)
                location, quaternion, _scale = moved.decompose()
                converted.append((quaternion.x, quaternion.y, quaternion.z, quaternion.w)
                                 if path == "rotation" else tuple(location))
            values = converted
        result.append((node, path, times, values))
    return result


def write_animation(name, channels):
    kinds = {"translation": "VEC3", "rotation": "VEC4", "scale": "VEC3"}
    result = {"name": name, "samplers": [], "channels": []}
    for node, path, times, values in channels:
        time_accessor = swat.append_accessor([(t,) for t in times], "SCALAR")
        output = swat.append_accessor([tuple(v) for v in values], kinds[path])
        result["channels"].append({"sampler": len(result["samplers"]), "target": {"node": node, "path": path}})
        result["samplers"].append({"input": time_accessor, "output": output, "interpolation": "LINEAR"})
    return result


def build_animations(turned):
    return [write_animation(name, channels) for name, channels in turned]


def write_full_gltf(path, full_model, full_binary, turned):
    # 確認・計測用に、メッシュ入りの元モデルへ転がりを入れて書き出す。
    swat.model, swat.binary = copy.deepcopy(full_model), bytearray(full_binary)
    swat.model["animations"] = build_animations(turned)
    swat.model["buffers"] = [{"uri": path.stem + ".bin", "byteLength": len(swat.binary)}]
    path.with_suffix(".bin").write_bytes(swat.binary)
    path.write_text(json.dumps(swat.model), encoding="utf-8")


def measure_lowest(path, turned):
    # Blender で皮膚の変形まで計算し、各キー時刻での体の一番低い点（glTF の高さ）を測る。
    import bpy

    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=str(path))
    scene = bpy.context.scene
    rig = next(o for o in scene.objects if o.type == "ARMATURE")
    # 手に持つハンドガン（Cube.204）はゲームの回避中に表示しないため除く。
    meshes = [o for o in scene.objects if o.type == "MESH" and not o.name.startswith("Cube.204")]
    actions = {a.name: a for a in bpy.data.actions}
    fps = scene.render.fps / scene.render.fps_base
    body = swat.indices["Body"]
    result = {}
    for name, channels in turned:
        rig.animation_data.action = actions[name]
        if actions[name].slots:
            rig.animation_data.action_slot = actions[name].slots[0]
        times = next(t for node, path_, t, _v in channels if node == body and path_ == "translation")
        lowest = []
        for t in times:
            frame = t * fps
            scene.frame_set(int(frame), subframe=frame - int(frame))
            depsgraph = bpy.context.evaluated_depsgraph_get()
            low = math.inf
            for obj in meshes:
                evaluated = obj.evaluated_get(depsgraph)
                mesh = evaluated.to_mesh()
                low = min(low, min((obj.matrix_world @ v.co).z for v in mesh.vertices))
                evaluated.to_mesh_clear()
            lowest.append(low)
        result[name] = (times, lowest)
    return result


def lifted_roll(channels, times, lift):
    # Root の子（Body と足先の骨）をまとめて持ち上げ、骨格全体を床の上へ戻す。
    body = swat.indices["Body"]
    root = swat.parents[body]
    up = swat.world(swat.base, root).to_3x3().inverted() @ Vector((0.0, 1.0, 0.0))
    moved = {node for node in swat.indices.values() if swat.parents.get(node) == root}

    def lift_at(t):
        if t <= times[0]:
            return lift[0]
        for i in range(len(times) - 1):
            if t <= times[i + 1]:
                u = (t - times[i]) / (times[i + 1] - times[i])
                return lift[i] + (lift[i + 1] - lift[i]) * u
        return lift[-1]

    result = []
    for node, path, key_times, values in channels:
        if node in moved and path == "translation":
            values = [tuple(Vector(v) + up * lift_at(t)) for t, v in zip(key_times, values)]
        result.append((node, path, key_times, values))
    return result


def grounded_rolls(channels, full_model, full_binary, work_dir):
    # 向け替えた転がりでは頭や肩が床へ沈むことがあるため、沈んだ分だけ持ち上げる。
    # 床の高さは、立った姿勢（前転の最初）の足の裏を基準にする。
    turned = [(name, turned_roll(channels, yaw)) for name, yaw in DIRECTIONS]
    work_dir.mkdir(parents=True, exist_ok=True)
    write_full_gltf(work_dir / "roll_measure.gltf", full_model, full_binary, turned)
    measured = measure_lowest(work_dir / "roll_measure.gltf", turned)
    floor = measured["Roll_Forward"][1][0]
    grounded = []
    for name, roll in turned:
        times, lowest = measured[name]
        lift = [max(0.0, floor - low) for low in lowest]
        print(f"{name}: sink before = {max(lift):.3f}")
        grounded.append((name, lifted_roll(roll, times, lift)))

    # 持ち上げた結果を測り直し、床へ沈んでいないことを確かめる。
    write_full_gltf(work_dir / "roll_measure.gltf", full_model, full_binary, grounded)
    for name, (_times, lowest) in measure_lowest(work_dir / "roll_measure.gltf", grounded).items():
        sink = max(0.0, floor - min(lowest))
        print(f"{name}: sink after = {sink:.3f}")
        assert sink < 0.01, name
    return grounded, floor


def write_game_files(turned):
    # 元の骨名と階層を使い、ゲーム用ファイルにはアニメーションだけを入れる。
    swat.model = {
        "asset": {"version": "2.0"},
        "nodes": [{key: value for key, value in node.items()
                   if key in {"name", "children", "translation", "rotation", "scale"}}
                  for node in swat.nodes],
        "scenes": [{"nodes": [i for i in range(len(swat.nodes)) if i not in swat.parents]}],
        "scene": 0,
        "accessors": [],
        "bufferViews": [],
    }
    swat.binary = bytearray()
    swat.model["animations"] = build_animations(turned)
    swat.model["buffers"] = [{"uri": "SwatRoll.bin", "byteLength": len(swat.binary)}]
    (swat.ASSET / "SwatRoll.bin").write_bytes(swat.binary)
    (swat.ASSET / "SwatRoll.gltf").write_text(json.dumps(swat.model, separators=(",", ":")), encoding="utf-8")
    print("Created", [name for name, _ in DIRECTIONS])


def render_preview(output, full_model, full_binary, turned, floor):
    # 4方向の転がりを、真横または正面から時間順に並べた確認用の画像を作る。床も置く。
    import bpy
    import numpy

    output.mkdir(parents=True, exist_ok=True)
    write_full_gltf(output / "roll_preview.gltf", full_model, full_binary, turned)

    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=str(output / "roll_preview.gltf"))
    rig = next(o for o in bpy.context.scene.objects if o.type == "ARMATURE")
    actions = {a.name: a for a in bpy.data.actions}
    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    scene.cycles.samples = 12
    scene.cycles.use_denoising = True
    scene.render.resolution_x = scene.render.resolution_y = 300
    scene.view_settings.view_transform = "Standard"
    world = bpy.data.worlds.new("World")
    scene.world = world
    world.color = (0.3, 0.32, 0.36)
    for location, energy in [((2, -4, 6), 650), ((-3, -1, 3), 450), ((1, 3, 4), 700)]:
        bpy.ops.object.light_add(type="AREA", location=location)
        lamp = bpy.context.object
        lamp.data.energy, lamp.data.size = energy, 3
        lamp.rotation_euler = (Vector((0, 0, 0.3)) - lamp.location).to_track_quat("-Z", "Y").to_euler()
    # 立った姿勢の足の裏の高さに床を置き、転がっている間に沈まないか見えるようにする。
    bpy.ops.mesh.primitive_plane_add(size=20, location=(0, 0, floor))
    bpy.ops.object.camera_add()
    camera = bpy.context.object
    scene.camera = camera
    camera.data.type = "ORTHO"
    camera.data.ortho_scale = 2.2
    # キャラクターは Blender の -Y を向く。前後の転がりは右側面（前が画面の右）から、
    # 左右の転がりは正面（キャラクターの左が画面の右）から撮る。
    # 床がフレームの下寄りに入るよう、床から少し上を中心に撮る。
    center = Vector((0.0, 0.0, floor + 0.8))
    views = {"Roll_Forward": Vector((-6.0, 0.0, 0.0)), "Roll_Back": Vector((-6.0, 0.0, 0.0)),
             "Roll_Left": Vector((0.0, -6.0, 0.0)), "Roll_Right": Vector((0.0, -6.0, 0.0))}

    fps = scene.render.fps / scene.render.fps_base
    rows = []
    for name, _yaw in DIRECTIONS:
        camera.location = center + views[name]
        camera.rotation_euler = (center - camera.location).to_track_quat("-Z", "Y").to_euler()
        rig.animation_data.action = actions[name]
        if actions[name].slots:
            rig.animation_data.action_slot = actions[name].slots[0]
        tiles = []
        for t in (0.35, 0.55, 0.7, 0.85, 1.0, 1.15):
            frame = t * fps
            scene.frame_set(int(frame), subframe=frame - int(frame))
            path = output / f"{name}_{int(t * 100):03d}.png"
            scene.render.filepath = str(path)
            bpy.ops.render.render(write_still=True)
            image = bpy.data.images.load(str(path))
            tiles.append(numpy.array(image.pixels[:]).reshape(image.size[1], image.size[0], 4))
            bpy.data.images.remove(image)
        rows.append(numpy.concatenate(tiles, axis=1))
    sheet = numpy.concatenate(rows[::-1], axis=0)
    image = bpy.data.images.new("sheet", sheet.shape[1], sheet.shape[0], alpha=True)
    image.pixels = sheet.ravel()
    image.filepath_raw = str(output / "roll_sheet.png")
    image.file_format = "PNG"
    image.save()
    print("sheet", output / "roll_sheet.png")


if __name__ == "__main__":
    import tempfile

    args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    channels = source_roll()
    full_model, full_binary = copy.deepcopy(swat.model), bytearray(swat.binary)
    work_dir = Path(args[0]).resolve() if args else Path(tempfile.mkdtemp())
    turned, floor = grounded_rolls(channels, full_model, full_binary, work_dir)
    write_game_files(turned)
    if args:
        render_preview(work_dir, full_model, full_binary, turned, floor)
