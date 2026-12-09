"""ゾンビ用の待機・よろめき歩き・つかみかかりを、SWATの元の動きから作る（ZombieAnim.gltf）。

前かがみで首をかしげ、両腕を前へ突き出した姿勢を、元の Idle / Walk の各コマに重ねる。
被弾（HitRecieve）と死亡（Death）は Swat.gltf の動きをそのまま使う。

使い方（リポジトリのルートで実行）:
  & 'C:/Program Files/Blender Foundation/Blender 4.4/blender.exe' --background --factory-startup `
    --python-exit-code 1 --python tools/blender/build_zombie_animations.py -- [プレビュー出力先フォルダ]
"""

import copy
import json
import math
import sys
from pathlib import Path

from mathutils import Quaternion, Vector

sys.path.insert(0, str(Path(__file__).resolve().parent))
import build_two_hand_animations as swat

OUT = swat.ROOT / "project/Resources/zombie"
# ゲーム側の game/enemy/ZombieMotion.h と同じ長さ・並び。
WALK_TIME_SCALE = 1.6  # 元の歩きをゆっくり再生して、引きずるような足取りにする。
IDLE_SECONDS = 2.4
ATTACK_SECONDS = 0.7


class Clip:
    # 元の動きの各チャンネルを読み、任意の時刻の姿勢を作る。
    def __init__(self, name):
        animation = next(a for a in swat.model["animations"] if a["name"] == name)
        self.channels = []
        for channel in animation["channels"]:
            sampler = animation["samplers"][channel["sampler"]]
            times = [t[0] for t in swat.read_accessor(sampler["input"])]
            values = swat.read_accessor(sampler["output"])
            self.channels.append((channel["target"]["node"], channel["target"]["path"], times, values))
        self.duration = max(c[2][-1] for c in self.channels)

    def pose(self, t):
        pose = []
        for node in swat.nodes:
            r = node.get("rotation", [0, 0, 0, 1])
            pose.append([Vector(node.get("translation", [0, 0, 0])), Quaternion((r[3], *r[:3])),
                         Vector(node.get("scale", [1, 1, 1]))])
        for node, path, times, values in self.channels:
            if t <= times[0]:
                i, u = 0, 0.0
            elif t >= times[-1]:
                i, u = len(times) - 2, 1.0
            else:
                i = max(k for k in range(len(times) - 1) if times[k] <= t)
                u = (t - times[i]) / (times[i + 1] - times[i])
            a, b = values[i], values[min(i + 1, len(values) - 1)]
            if path == "rotation":
                pose[node][1] = Quaternion((a[3], *a[:3])).slerp(Quaternion((b[3], *b[:3])), u)
            else:
                pose[node][{"translation": 0, "scale": 2}[path]] = Vector(a).lerp(Vector(b), u)
        return pose


def turn(pose, name, axis, angle):
    # 今の向きに、ワールドの軸まわりの回転を足す。
    index = swat.indices[name]
    current = swat.world(pose, index).to_quaternion()
    swat.set_rotation(pose, name, Quaternion(axis, angle) @ current)


def reach(pose, side, offset):
    # 肩から offset だけ先へ手首を伸ばす。手首は前腕に付いたまま垂らす。
    upper, lower, wrist = [n + "." + side for n in ("UpperArm", "LowerArm", "Wrist")]
    shoulder = swat.world(pose, swat.indices[upper]).translation
    elbow = swat.world(pose, swat.indices[lower]).translation
    hand = swat.world(pose, swat.indices[wrist]).translation
    a, b = (elbow - shoulder).length, (hand - elbow).length
    target = shoulder + offset
    delta = target - shoulder
    distance = min(delta.length, a + b - 0.002)
    direction = delta.normalized()
    along = (a * a - b * b + distance * distance) / (2 * distance)
    height = math.sqrt(max(0.0, a * a - along * along))
    pole = Vector((-0.6 if side == "R" else 0.6, -1.0, -0.1))
    perpendicular = (pole - direction * pole.dot(direction)).normalized()
    swat.aim_segment(pose, upper, lower, shoulder + direction * along + perpendicular * height)
    swat.aim_segment(pose, lower, wrist, shoulder + direction * distance)


def zombify(pose, phase, hunch=1.0, arm_lift=0.0, arm_reach=0.0, sway=1.0):
    # 前かがみ・首のかしげ・前へ突き出した両腕を重ねる。キャラクターの前は +Z、左は +X。
    s = math.sin(phase)
    turn(pose, "Abdomen", (1, 0, 0), 0.20 * hunch)
    turn(pose, "Chest", (1, 0, 0), 0.12 * hunch)
    turn(pose, "Chest", (0, 0, 1), 0.05 * sway * s)
    turn(pose, "Head", (0, 0, 1), -0.30 + 0.06 * sway * s)
    turn(pose, "Head", (1, 0, 0), 0.10 * hunch)
    for side, sign in (("L", 1.0), ("R", -1.0)):
        swing = 0.025 * sway * math.sin(phase + (0.0 if side == "L" else math.pi))
        offset = Vector((sign * (0.07 if side == "L" else 0.03), -0.10 + arm_lift + swing,
                         0.32 + arm_reach + swing))
        reach(pose, side, offset)
    return pose


def build_animations(walk, idle):
    clips = []
    # よろめき歩き：元の歩きをゆっくり再生し、1周期で体が1往復揺れる。
    walk_seconds = walk.duration * WALK_TIME_SCALE
    times = [i * walk_seconds / 36 for i in range(37)]
    clips.append(swat.animation_from_poses("Zombie_Walk", times, [
        zombify(walk.pose(t / WALK_TIME_SCALE), t / walk_seconds * math.tau) for t in times]))

    # 待機：前かがみのまま、腕を少し下げてゆっくり揺れる。
    times = [i * IDLE_SECONDS / 24 for i in range(25)]
    clips.append(swat.animation_from_poses("Zombie_Idle", times, [
        zombify(idle.pose(t % idle.duration), t / IDLE_SECONDS * math.tau, arm_lift=-0.05, sway=0.6)
        for t in times]))

    # つかみかかり：腕を振り上げてため、前へ突き出し、構えに戻る。
    def attack_pose(t):
        keys = [(0.0, 0.0, 0.0, 0.0), (0.18, -0.5, 0.14, -0.10), (0.32, 1.0, -0.10, 0.12),
                (0.45, 0.8, -0.08, 0.10), (ATTACK_SECONDS, 0.0, 0.0, 0.0)]
        for (a, h0, l0, r0), (b, h1, l1, r1) in zip(keys, keys[1:]):
            if t <= b:
                u = (t - a) / (b - a)
                u = u * u * (3 - 2 * u)
                hunch, lift, extra = h0 + (h1 - h0) * u, l0 + (l1 - l0) * u, r0 + (r1 - r0) * u
                break
        return zombify(idle.pose(0.0), 0.0, hunch=1.0 + 0.6 * hunch, arm_lift=lift, arm_reach=extra, sway=0.0)

    times = [i * ATTACK_SECONDS / 42 for i in range(43)]
    clips.append(swat.animation_from_poses("Zombie_Attack", times, [attack_pose(t) for t in times]))
    return clips


def write_game_file(walk, idle):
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
    swat.model["animations"] = build_animations(walk, idle)
    swat.model["buffers"] = [{"uri": "ZombieAnim.bin", "byteLength": len(swat.binary)}]
    (OUT / "ZombieAnim.bin").write_bytes(swat.binary)
    (OUT / "ZombieAnim.gltf").write_text(json.dumps(swat.model, separators=(",", ":")), encoding="utf-8")
    for a in swat.model["animations"]:
        print("Created", a["name"])


def render_preview(output, walk, idle, source_animations):
    # ゾンビのモデルに動きを入れて読み込み、各動きの数コマを並べた画像を作る。
    import bpy
    import numpy

    output.mkdir(parents=True, exist_ok=True)
    swat.model = json.loads((OUT / "Zombie.gltf").read_text(encoding="utf-8"))
    swat.binary = bytearray((OUT / "Zombie.bin").read_bytes())
    swat.model["animations"] = build_animations(walk, idle) + source_animations
    swat.model["buffers"] = [{"uri": "zombie_preview.bin", "byteLength": len(swat.binary)}]
    (output / "zombie_preview.bin").write_bytes(swat.binary)
    (output / "zombie_preview.gltf").write_text(json.dumps(swat.model), encoding="utf-8")

    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=str(output / "zombie_preview.gltf"))
    scene = bpy.context.scene
    rig = next(o for o in scene.objects if o.type == "ARMATURE")
    actions = {a.name: a for a in bpy.data.actions}
    scene.render.engine = "CYCLES"
    scene.cycles.samples = 24
    scene.cycles.use_denoising = True
    scene.render.resolution_x = scene.render.resolution_y = 360
    scene.view_settings.view_transform = "Standard"
    world = bpy.data.worlds.new("World")
    scene.world = world
    world.color = (0.20, 0.21, 0.23)
    for location, energy in [((2, -4, 6), 650), ((-3, -1, 3), 400), ((1, 3, 4), 600)]:
        bpy.ops.object.light_add(type="AREA", location=location)
        lamp = bpy.context.object
        lamp.data.energy, lamp.data.size = energy, 3
        lamp.rotation_euler = (Vector((0, 0, 0.3)) - lamp.location).to_track_quat("-Z", "Y").to_euler()
    bpy.ops.mesh.primitive_plane_add(size=30, location=(0, 0, -0.668))
    bpy.ops.object.camera_add()
    camera = bpy.context.object
    scene.camera = camera
    camera.data.type = "ORTHO"
    camera.data.ortho_scale = 2.3
    target = Vector((0, 0, 0.25))
    camera.location = target + Vector((-2.6, -3.2, 0.9))
    camera.rotation_euler = (target - camera.location).to_track_quat("-Z", "Y").to_euler()

    fps = scene.render.fps / scene.render.fps_base
    shots = [("Zombie_Idle", 0.6), ("Zombie_Walk", 0.0), ("Zombie_Walk", walk.duration * WALK_TIME_SCALE / 2),
             ("Zombie_Attack", 0.18), ("Zombie_Attack", 0.32), ("HitRecieve", 0.12), ("Death", 2.0)]
    tiles = []
    for name, t in shots:
        rig.animation_data.action = actions[name]
        if actions[name].slots:
            rig.animation_data.action_slot = actions[name].slots[0]
        frame = t * fps
        scene.frame_set(int(frame), subframe=frame - int(frame))
        path = output / f"{name}_{int(t * 100):03d}.png"
        scene.render.filepath = str(path)
        bpy.ops.render.render(write_still=True)
        image = bpy.data.images.load(str(path))
        tiles.append(numpy.array(image.pixels[:]).reshape(image.size[1], image.size[0], 4))
        bpy.data.images.remove(image)
    sheet = numpy.concatenate(tiles, axis=1)
    image = bpy.data.images.new("sheet", sheet.shape[1], sheet.shape[0], alpha=True)
    image.pixels = sheet.ravel()
    image.filepath_raw = str(output / "zombie_sheet.png")
    image.file_format = "PNG"
    image.save()
    print("sheet", output / "zombie_sheet.png")


if __name__ == "__main__":
    args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    walk, idle = Clip("Walk"), Clip("Idle")
    # Zombie.gltf は Swat.gltf のアクセサーを先頭にそのまま残しているため、
    # 元の被弾・死亡の動きの定義をそのまま確認用のモデルへ付け足せる。
    source = [copy.deepcopy(a) for a in swat.model["animations"] if a["name"] in ("HitRecieve", "Death")]
    write_game_file(walk, idle)
    if args:
        render_preview(Path(args[0]).resolve(), walk, idle, source)
