"""BlenderでSWAT用のショットガン構えと、発砲後のポンプ操作を生成する。

使い方（リポジトリのルートで実行）:
  & 'C:/Program Files/Blender Foundation/Blender 4.4/blender.exe' --background --factory-startup `
    --python-exit-code 1 --python tools/blender/build_shotgun_animations.py -- [プレビュー出力先フォルダ]
プレビュー出力先を渡すと、キャラクターに銃を持たせた確認用の画像も描画する。
"""

import copy
import json
import math
import sys
from pathlib import Path

from mathutils import Matrix, Quaternion, Vector

sys.path.insert(0, str(Path(__file__).resolve().parent))
import build_two_hand_animations as swat

# ゲーム側の game/player/ShotgunPump.h と同じ値を使う。
GUN_SCALE = 0.66
# 右手首から見たグリップ原点の位置。ライフルと同じ握り方にする。
GRIP_OFFSET = Vector((0.014, 0.007, 0.092))
# ポンプを引いたときの移動量（OBJ座標）。
PUMP_TRAVEL = 0.065
SHOOT_SECONDS = 0.62
RECOIL_KEYS = [(0.0, 0.0), (0.05, 1.0), (0.14, 0.45), (0.26, 0.10), (0.36, 0.0)]
PUMP_KEYS = [(0.0, 0.0), (0.20, 0.0), (0.31, 1.0), (0.37, 1.0), (0.50, 0.0)]
# ポンプが前にあるときの左手首の位置（OBJ座標）。腕が届く範囲がライフルとほぼ同じため、
# ライフルの支え手と同じ位置に手首を置き、手のひらでポンプの後ろ側を下から包む。
LEFT_WRIST = Vector((0.139, 0.058, 0.152))


def curve(keys, t):
    # 区間ごとに滑らかにつなぐ。ゲーム側の ShotgunPump::Evaluate と同じ計算。
    for (a, x), (b, y) in zip(keys, keys[1:]):
        if t <= b:
            u = max(0.0, min(1.0, (t - a) / (b - a)))
            u = u * u * (3 - 2 * u)
            return x + (y - x) * u
    return keys[-1][1]


def make_pose(recoil=0.0, breath=0.0, pump=0.0):
    pose = copy.deepcopy(swat.base)
    # ライフルより重い反動を、胸と肩で受け止める。
    swat.set_rotation(pose, "Abdomen", Quaternion((1, 0, 0), 0.10 - 0.015 * recoil))
    swat.set_rotation(pose, "Torso", Quaternion((1, 0, 0), 0.14 - 0.045 * recoil))
    swat.set_rotation(pose, "Chest", Quaternion((1, 0, 0), 0.16 - 0.06 * recoil))
    swat.set_rotation(pose, "Head", Quaternion((1, 0, 0), 0.015 - 0.02 * recoil))
    pitch = Quaternion((1, 0, 0), -0.11 * recoil)
    right = Vector((-0.129, 0.663 + breath + 0.012 * recoil, 0.295 - 0.034 * recoil))
    swat.solve_arm(pose, "R", right, pitch @ swat.right_rotation)

    # 左手首はポンプと一緒に銃身の軸に沿って前後させる。
    mirror = Matrix.Diagonal(Vector((-1, 1, 1)))
    left_rotation = (mirror @ swat.right_rotation.to_matrix() @ mirror).to_quaternion()
    on_gun = LEFT_WRIST - Vector((0.0, 0.0, PUMP_TRAVEL * pump))
    left = right + pitch @ (GRIP_OFFSET + on_gun * GUN_SCALE)
    # ポンプを引くときは手首を少し起こし、引き切った力感を出す。
    support_rotation = (Quaternion((0, 1, 0), -0.48) @
                        Quaternion((1, 0, 0), -0.23 - 0.05 * pump))
    swat.solve_arm(pose, "L", left, pitch @ support_rotation @ left_rotation)

    # 右手の指から握りを写し、左手首の向きに合わせて指もまとめて回す。
    fingers = ("Index", "Middle", "Ring", "Pinky", "Thumb")
    for name in swat.indices:
        if name.endswith(".L") and name.startswith(fingers):
            source = swat.world(pose, swat.indices[name[:-1] + "R"]).to_3x3()
            mirrored = (mirror @ source @ mirror).to_quaternion()
            swat.set_rotation(pose, name, pitch @ support_rotation @ pitch.inverted() @ mirrored)
    return pose


def shoot_pose(t):
    return make_pose(curve(RECOIL_KEYS, t), 0.0, curve(PUMP_KEYS, t))


def build_animations():
    aim_seconds = 1.8
    aim_times = [i * aim_seconds / 18 for i in range(19)]
    aim = swat.animation_from_poses(
        "Shotgun_Aim", aim_times,
        [make_pose(0.0, 0.002 * math.sin(t / aim_seconds * math.tau)) for t in aim_times])
    frames = round(SHOOT_SECONDS * 60)
    shoot_times = [i * SHOOT_SECONDS / frames for i in range(frames + 1)]
    shoot = swat.animation_from_poses("Shotgun_Shoot", shoot_times, [shoot_pose(t) for t in shoot_times])
    return [aim, shoot]


def grip_matrix():
    # 右手首の骨から見た銃の変換。ゲームでは手首の行列に掛けて使う。
    grip = Matrix.LocRotScale(GRIP_OFFSET, Quaternion(), Vector((GUN_SCALE,) * 3))
    return swat.right_rotation.inverted().to_matrix().to_4x4() @ grip


def write_game_files():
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
    swat.model["animations"] = build_animations()
    swat.model["buffers"] = [{"uri": "SwatShotgun.bin", "byteLength": len(swat.binary)}]
    (swat.ASSET / "SwatShotgun.bin").write_bytes(swat.binary)
    (swat.ASSET / "SwatShotgun.gltf").write_text(json.dumps(swat.model, separators=(",", ":")), encoding="utf-8")

    # Player.cppに使う右手基準の取り付け行列をエンジンの座標系で表示する。
    engine = (Matrix.Diagonal((-1, 1, 1, 1)) @ grip_matrix() @ Matrix.Diagonal((1, 1, -1, 1))).transposed()
    print("gripLocal for Player.cpp:")
    for row in engine:
        print("{ " + ", ".join(f"{value:.7f}f" for value in row) + " },")


def render_preview(output, full_model, full_binary):
    import bpy
    import numpy
    import build_shotgun_model as shotgun

    output.mkdir(parents=True, exist_ok=True)
    # 確認用には、メッシュ入りの元モデルへ同じアニメーションを入れて書き出す。
    swat.model, swat.binary = full_model, full_binary
    swat.model["animations"] = build_animations()
    swat.model["buffers"] = [{"uri": "preview.bin", "byteLength": len(swat.binary)}]
    (output / "preview.bin").write_bytes(swat.binary)
    (output / "preview.gltf").write_text(json.dumps(swat.model), encoding="utf-8")

    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=str(output / "preview.gltf"))
    rig = next(o for o in bpy.context.scene.objects if o.type == "ARMATURE")
    # SWATに含まれるハンドガンはゲームと同様に隠す。
    for obj in bpy.context.scene.objects:
        if obj.type == "MESH" and obj.name.startswith("Cube.204"):
            obj.hide_render = True
    body, pump = shotgun.import_shotgun()
    actions = {a.name: a for a in bpy.data.actions}

    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    scene.cycles.samples = 32
    scene.cycles.use_denoising = True
    scene.render.resolution_x = scene.render.resolution_y = 640
    scene.view_settings.view_transform = "Standard"
    world = bpy.data.worlds.new("World")
    scene.world = world
    world.color = (0.25, 0.26, 0.28)
    for location, energy in [((2, -4, 6), 650), ((-3, -1, 3), 450), ((1, 3, 4), 700)]:
        bpy.ops.object.light_add(type="AREA", location=location)
        lamp = bpy.context.object
        lamp.data.energy, lamp.data.size = energy, 3
        lamp.rotation_euler = (Vector((0, 0, 0.3)) - lamp.location).to_track_quat("-Z", "Y").to_euler()
    bpy.ops.mesh.primitive_plane_add(size=50, location=(0, 0, -0.668))
    bpy.ops.object.camera_add()
    camera = bpy.context.object
    scene.camera = camera

    to_blender = Matrix.Rotation(math.pi / 2, 4, "X")  # glTF の Y上 → Blender の Z上
    wrist = swat.indices["Wrist.R"]
    fps = scene.render.fps / scene.render.fps_base
    shots = [("aim", "Shotgun_Aim", 0.0), ("recoil", "Shotgun_Shoot", 0.05),
             ("pump_back", "Shotgun_Shoot", 0.34), ("return", "Shotgun_Shoot", 0.44)]
    views = [("side", Vector((-2.4, 0.15, 0.05)), 1.25), ("front", Vector((-1.2, -2.0, 0.9)), 1.25),
             ("top", Vector((-0.05, 0.0, 2.6)), 1.25)]
    tiles = []
    for view_name, offset, ortho in views:
        row = []
        for shot_name, action_name, t in shots:
            pose = make_pose() if action_name == "Shotgun_Aim" else shoot_pose(t)
            rig.animation_data.action = actions[action_name]
            if actions[action_name].slots:
                rig.animation_data.action_slot = actions[action_name].slots[0]
            frame = t * fps
            scene.frame_set(int(frame), subframe=frame - int(frame))
            # Blenderの骨と、ゲームと同じ式で求めた手首の位置がずれていないか確認する。
            expected = (to_blender @ swat.world(pose, wrist)).translation
            actual = rig.matrix_world @ rig.pose.bones["Wrist.R"].head
            assert (expected - actual).length < 0.01, (shot_name, expected, actual)

            gun = swat.world(pose, wrist) @ grip_matrix()
            body.matrix_world = to_blender @ gun @ to_blender.inverted()
            slide = Matrix.Translation((0.0, 0.0, -PUMP_TRAVEL * curve(PUMP_KEYS, t)))
            pump.matrix_world = to_blender @ gun @ slide @ to_blender.inverted()

            target = (to_blender @ gun @ Vector((0.0, 0.15, 0.15)))
            camera.location = target + offset
            camera.rotation_euler = (target - camera.location).to_track_quat("-Z", "Y").to_euler()
            camera.data.type = "ORTHO"
            camera.data.ortho_scale = ortho
            path = output / f"{view_name}_{shot_name}.png"
            scene.render.filepath = str(path)
            bpy.ops.render.render(write_still=True)
            image = bpy.data.images.load(str(path))
            row.append(numpy.array(image.pixels[:]).reshape(image.size[1], image.size[0], 4))
            bpy.data.images.remove(image)
        tiles.append(numpy.concatenate(row, axis=1))
    # Blenderの画像は下の行から並ぶため、上の行から見えるよう縦の順を逆にする。
    sheet = numpy.concatenate(tiles[::-1], axis=0)
    image = bpy.data.images.new("sheet", sheet.shape[1], sheet.shape[0], alpha=True)
    image.pixels = sheet.ravel()
    image.filepath_raw = str(output / "shotgun_animation_sheet.png")
    image.file_format = "PNG"
    image.save()
    print("sheet", output / "shotgun_animation_sheet.png")


if __name__ == "__main__":
    args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    full_model, full_binary = copy.deepcopy(swat.model), bytearray(swat.binary)
    write_game_files()
    if args:
        render_preview(Path(args[0]).resolve(), full_model, full_binary)
