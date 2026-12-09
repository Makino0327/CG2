"""SWATの骨格と体を流用して、敵用のゾンビ（Zombie.gltf）を作る。

骨・スキン・メッシュの頂点は元のSWATのまま使い、次の点だけを変える。
- 色: 肌を緑がかった灰色、制服をくすんだ深緑にする。
- 手に持つハンドガン（Cube.204）を外す。
- ヘルメットの頭（Cube.037）を、素顔のローポリの頭と首に差し替える。
- 制服の一部の三角形を、血の染みの素材へ分ける。
骨が同じなので、SWAT用のアニメーション（Swat.gltf など）をそのまま再生できる。

使い方（リポジトリのルートで実行）:
  & 'C:/Program Files/Blender Foundation/Blender 4.4/blender.exe' --background --factory-startup `
    --python-exit-code 1 --python tools/blender/build_zombie_model.py
"""

import copy
import json
import random
import struct
import sys
from pathlib import Path

import bmesh
from mathutils import Matrix, Vector

sys.path.insert(0, str(Path(__file__).resolve().parent))
import build_two_hand_animations as swat

OUT = swat.ROOT / "project/Resources/zombie"

# glTF の色は線形値。
SKIN = [0.20, 0.25, 0.13, 1.0]
UNIFORM = [0.055, 0.068, 0.047, 1.0]
UNIFORM_DARK = [0.021, 0.023, 0.017, 1.0]
BLOOD = [0.22, 0.010, 0.008, 1.0]
EYE = [0.90, 0.78, 0.22, 1.0]
MOUTH = [0.030, 0.004, 0.004, 1.0]

model = copy.deepcopy(swat.model)
binary = bytearray(swat.binary)
model.pop("animations", None)  # 動きは別ファイルから読む。


# ---------------------------------------------------------------- バッファへの書き込み

def add_view(data, target=None):
    while len(binary) % 4:
        binary.append(0)
    offset = len(binary)
    binary.extend(data)
    view = {"buffer": 0, "byteOffset": offset, "byteLength": len(data)}
    if target:
        view["target"] = target
    model["bufferViews"].append(view)
    return len(model["bufferViews"]) - 1


def add_accessor(values, kind, component, target=None):
    widths = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}
    formats = {5126: "f", 5123: "H", 5121: "B"}
    flat = [x for row in values for x in (row if isinstance(row, (list, tuple)) else [row])]
    data = struct.pack("<" + formats[component] * len(flat), *flat)
    accessor = {"bufferView": add_view(data, target), "componentType": component,
                "count": len(values), "type": kind}
    if kind == "VEC3" and component == 5126:
        accessor["min"] = [min(v[i] for v in values) for i in range(3)]
        accessor["max"] = [max(v[i] for v in values) for i in range(3)]
    model["accessors"].append(accessor)
    return len(model["accessors"]) - 1


def read(index):
    accessor = model["accessors"][index]
    view = model["bufferViews"][accessor["bufferView"]]
    widths = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}[accessor["type"]]
    fmt, size = {5126: ("f", 4), 5123: ("H", 2), 5125: ("I", 4), 5121: ("B", 1)}[accessor["componentType"]]
    start = view.get("byteOffset", 0) + accessor.get("byteOffset", 0)
    stride = view.get("byteStride", widths * size)
    return [struct.unpack_from("<" + fmt * widths, binary, start + i * stride) for i in range(accessor["count"])]


# ---------------------------------------------------------------- 色の変更

materials = model["materials"]
names = {m["name"]: i for i, m in enumerate(materials)}


def recolor(name, new_name, color):
    material = materials[names[name]]
    material["name"] = new_name
    material.setdefault("pbrMetallicRoughness", {})["baseColorFactor"] = color


recolor("Skin", "ZombieSkin", SKIN)
recolor("Swat", "ZombieUniform", UNIFORM)
recolor("Swat_Black", "ZombieUniformDark", UNIFORM_DARK)


def add_material(name, color, roughness=0.8):
    materials.append({"name": name, "pbrMetallicRoughness": {
        "baseColorFactor": color, "metallicFactor": 0.0, "roughnessFactor": roughness}})
    return len(materials) - 1


blood_material = add_material("ZombieBlood", BLOOD, 0.45)
eye_material = add_material("ZombieEye", EYE, 0.3)
mouth_material = add_material("ZombieMouth", MOUTH)

# ---------------------------------------------------------------- ハンドガンを外す

mesh_index = {mesh["name"]: i for i, mesh in enumerate(model["meshes"])}
pistol = mesh_index["Cube.204"]
del model["meshes"][pistol]
for node in model["nodes"]:
    if "mesh" not in node:
        continue
    if node["mesh"] == pistol:
        del node["mesh"]
        node.pop("skin", None)
    elif node["mesh"] > pistol:
        node["mesh"] -= 1
mesh_index = {mesh["name"]: i for i, mesh in enumerate(model["meshes"])}

# ---------------------------------------------------------------- 血の染み

random.seed(7)
uniform_materials = {names["Swat"], names["Swat_Black"]}
for mesh_name, stain_count in (("Cube.018", 8), ("Cube.023", 5)):
    mesh = model["meshes"][mesh_index[mesh_name]]
    candidates = []
    for primitive in mesh["primitives"]:
        if primitive.get("material") not in uniform_materials:
            continue
        positions = read(primitive["attributes"]["POSITION"])
        indices = [i[0] for i in read(primitive["indices"])]
        triangles = [indices[i:i + 3] for i in range(0, len(indices), 3)]
        candidates.append((primitive, positions, triangles))
    # 染みの中心を、制服の三角形の中からいくつか選ぶ。
    pool = [(p, sum((Vector(pos[i]) for i in tri), Vector()) / 3)
            for p, pos, tris in candidates for tri in tris]
    centers = [(random.choice(pool)[1], random.uniform(0.035, 0.07)) for _ in range(stain_count)]
    for primitive, positions, triangles in candidates:
        keep, stained = [], []
        for tri in triangles:
            center = sum((Vector(positions[i]) for i in tri), Vector()) / 3
            (stained if any((center - c).length < r for c, r in centers) else keep).append(tri)
        if not stained:
            continue
        primitive["indices"] = add_accessor([i for t in keep for i in t], "SCALAR", 5123, 34963)
        # 頂点の属性は元の素材と共有し、三角形の並びだけを分ける。
        mesh["primitives"].append({"attributes": dict(primitive["attributes"]), "material": blood_material,
                                   "indices": add_accessor([i for t in stained for i in t], "SCALAR", 5123, 34963)})

# ---------------------------------------------------------------- 素顔の頭と首

skin = model["skins"][0]
head_joint = skin["joints"].index(swat.indices["Head"])
neck_joint = skin["joints"].index(swat.indices["Neck"])

# 元のヘルメットの範囲（バインド姿勢の座標。上が +Y、顔の正面が +Z）に収まるように作る。
helmet = model["meshes"][mesh_index["Cube.037"]]
helmet_positions = [v for p in helmet["primitives"] for v in read(p["attributes"]["POSITION"])]
top = max(v[1] for v in helmet_positions)
skull_center = Vector((0.0, top - 0.145, 0.045))


def solid(shape, transform, faceted=True):
    # bmesh の形を三角形に分け、面ごとに法線を持つ角ばった見た目で返す。
    bm = bmesh.new()
    shape(bm)
    bmesh.ops.transform(bm, matrix=transform, verts=bm.verts)
    bmesh.ops.triangulate(bm, faces=bm.faces)
    bm.normal_update()
    positions, normals = [], []
    for face in bm.faces:
        for loop in face.loops:
            positions.append(tuple(loop.vert.co))
            normals.append(tuple(face.normal) if faceted else tuple(loop.vert.normal))
    bm.free()
    return positions, normals


def icosphere(subdivisions):
    return lambda bm: bmesh.ops.create_icosphere(bm, subdivisions=subdivisions, radius=1.0)


def scaled(center, size):
    return Matrix.Translation(center) @ Matrix.Diagonal((*size, 1.0))


def skull(bm):
    # 横幅を細く、あごを下と前へ伸ばした卵形の頭。
    bmesh.ops.create_icosphere(bm, subdivisions=2, radius=1.0)
    for v in bm.verts:
        if v.co.y < -0.25:
            v.co.y -= 0.18 * (-v.co.y)
            v.co.z += 0.12 * (-v.co.y)
        if v.co.z > 0.55 and v.co.y > 0.05:
            v.co.z -= 0.06  # 目の上を少しくぼませる


parts = {
    "skin": [
        solid(skull, scaled(skull_center, (0.092, 0.112, 0.104))),
        solid(lambda bm: bmesh.ops.create_cone(bm, cap_ends=False, segments=8, radius1=1.0, radius2=1.0, depth=1.0),
              Matrix.Translation(skull_center + Vector((0, -0.13, -0.03))) @ Matrix.Rotation(1.5708, 4, "X")
              @ Matrix.Diagonal((0.046, 0.046, 0.12, 1.0))),
    ],
    "eye": [solid(icosphere(1), scaled(skull_center + Vector((side * 0.038, 0.012, 0.088)), (0.021, 0.015, 0.012)))
            for side in (-1, 1)],
    "mouth": [solid(icosphere(1), scaled(skull_center + Vector((0, -0.072, 0.086)), (0.038, 0.012, 0.014)))],
}


def head_primitive(pieces, material):
    positions, normals, joints, weights = [], [], [], []
    for piece_positions, piece_normals in pieces:
        positions += piece_positions
        normals += piece_normals
    for p in positions:
        # 首の下側だけ首の骨、それ以外は頭の骨で動かす。
        joint = neck_joint if p[1] < skull_center.y - 0.16 else head_joint
        joints.append((joint, 0, 0, 0))
        weights.append((1.0, 0.0, 0.0, 0.0))
    return {
        "attributes": {
            "POSITION": add_accessor(positions, "VEC3", 5126, 34962),
            "NORMAL": add_accessor(normals, "VEC3", 5126, 34962),
            "TEXCOORD_0": add_accessor([(0.0, 0.0)] * len(positions), "VEC2", 5126, 34962),
            "JOINTS_0": add_accessor(joints, "VEC4", 5121, 34962),
            "WEIGHTS_0": add_accessor(weights, "VEC4", 5126, 34962),
        },
        "indices": add_accessor(list(range(len(positions))), "SCALAR", 5123, 34963),
        "material": material,
    }


helmet["name"] = "ZombieHead"
helmet["primitives"] = [head_primitive(parts["skin"], names["Skin"]),
                        head_primitive(parts["eye"], eye_material),
                        head_primitive(parts["mouth"], mouth_material)]
for node in model["nodes"]:
    if node.get("name") == "Swat_Head":
        node["name"] = "Zombie_Head"

# ---------------------------------------------------------------- 書き出し

OUT.mkdir(parents=True, exist_ok=True)
model["asset"]["generator"] = "tools/blender/build_zombie_model.py (from Quaternius Swat.gltf, CC0)"
model["buffers"] = [{"uri": "Zombie.bin", "byteLength": len(binary)}]
(OUT / "Zombie.bin").write_bytes(binary)
(OUT / "Zombie.gltf").write_text(json.dumps(model, ensure_ascii=False, separators=(",", ":")), encoding="utf-8")
print("Created", OUT / "Zombie.gltf", "meshes", [m["name"] for m in model["meshes"]],
      "bytes", len(binary))
