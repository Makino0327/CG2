"""BlenderでSWAT用のライフル構えと反動を生成する。"""

import copy
import json
import sys
from pathlib import Path

from mathutils import Matrix, Quaternion, Vector

sys.path.insert(0, str(Path(__file__).resolve().parent))
import build_two_hand_animations as swat


def make_pose(recoil=0.0, breath=0.0):
    pose = copy.deepcopy(swat.base)
    # 肩当て側に右手を引き、左腕が前方を支えられるように胸を少し前へ傾ける。
    swat.set_rotation(pose, "Abdomen", Quaternion((1, 0, 0), 0.10))
    swat.set_rotation(pose, "Torso", Quaternion((1, 0, 0), 0.14 - 0.03 * recoil))
    swat.set_rotation(pose, "Chest", Quaternion((1, 0, 0), 0.16 - 0.04 * recoil))
    swat.set_rotation(pose, "Head", Quaternion((1, 0, 0), 0.015))
    pitch = Quaternion((1, 0, 0), -0.075 * recoil)
    right = Vector((-0.129, 0.663 + breath + 0.008 * recoil, 0.295 - 0.022 * recoil))
    swat.solve_arm(pose, "R", right, pitch @ swat.right_rotation)

    # 左手首を右手より前に置き、手のひらを銃の前側へ向ける。
    mirror = Matrix.Diagonal(Vector((-1, 1, 1)))
    left_rotation = (mirror @ swat.right_rotation.to_matrix() @ mirror).to_quaternion()
    left = right + pitch @ Vector((0.111, 0.049, 0.197))
    support_rotation = Quaternion((0, 1, 0), -0.48) @ Quaternion((1, 0, 0), -0.23)
    swat.solve_arm(pose, "L", left, pitch @ support_rotation @ left_rotation)

    # 右手の指から握りを写し、左手首の向きに合わせて指もまとめて回す。
    fingers = ("Index", "Middle", "Ring", "Pinky", "Thumb")
    for name in swat.indices:
        if name.endswith(".L") and name.startswith(fingers):
            source = swat.world(pose, swat.indices[name[:-1] + "R"]).to_3x3()
            mirrored = (mirror @ source @ mirror).to_quaternion()
            swat.set_rotation(pose, name, pitch @ support_rotation @ pitch.inverted() @ mirrored)
    return pose


if __name__ == "__main__":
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
    swat.model["animations"] = [
        swat.animation("Rifle_Aim", 1.8, False, make_pose, sample_rate=10),
        swat.animation("Rifle_Shoot", 0.32, True, make_pose),
    ]
    swat.model["buffers"] = [{"uri": "SwatRifle.bin", "byteLength": len(swat.binary)}]
    (swat.ASSET / "SwatRifle.bin").write_bytes(swat.binary)
    (swat.ASSET / "SwatRifle.gltf").write_text(json.dumps(swat.model, separators=(",", ":")), encoding="utf-8")

    # Player.cppに使う右手基準の取り付け行列をエンジンの座標系で表示する。
    grip = Matrix.LocRotScale(Vector((0.014, 0.007, 0.092)), Quaternion(), Vector((0.70,) * 3))
    wrist_local = swat.right_rotation.inverted().to_matrix().to_4x4() @ grip
    engine = (Matrix.Diagonal((-1, 1, 1, 1)) @ wrist_local @ Matrix.Diagonal((1, 1, -1, 1))).transposed()
    for row in engine:
        print("{ " + ", ".join(f"{value:.7f}f" for value in row) + " },")
