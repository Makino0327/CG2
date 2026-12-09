"""ミニマップに敵の視界を描くための扇形の画像（vision_cone.png）を作る。

扇の頂点（敵の位置）は画像の下辺の中央、向きは画面の上。半角は敵の視野角と同じ45度で、
画像の高さが視界の距離にあたる。色は白で作り、ゲーム側でSpriteの色を掛けて塗り分ける。

使い方（リポジトリのルートで実行）:
  & 'C:/Program Files/Blender Foundation/Blender 4.4/blender.exe' --background --factory-startup `
    --python-exit-code 1 --python tools/blender/build_minimap_vision_cone.py
"""

import math
from pathlib import Path

import bpy

OUT = Path(__file__).resolve().parents[2] / "project/Resources/minimap/vision_cone.png"
HALF_ANGLE = math.radians(45.0)  # game/enemy/Enemy.h の sightHalfAngleRad_ と同じ
RADIUS = 256
WIDTH = round(2 * RADIUS * math.sin(HALF_ANGLE))
HEIGHT = RADIUS
EDGE = 1.5  # 縁をなめらかにする幅（ピクセル）


def smooth(value):
    value = max(0.0, min(1.0, value))
    return value * value * (3 - 2 * value)


pixels = []
# Blender の画像は下の行から並ぶため、行番号がそのまま扇の頂点からの高さになる。
for row in range(HEIGHT):
    for column in range(WIDTH):
        x = column + 0.5 - WIDTH / 2
        y = row + 0.5
        distance = math.hypot(x, y)
        angle = abs(math.atan2(x, y))
        # 弧と左右の直線の内側だけを塗り、縁は少しぼかす。
        inside = smooth((RADIUS - distance) / EDGE) * smooth((HALF_ANGLE - angle) * distance / EDGE)
        # 敵に近いほど濃く、遠くへ行くほど薄くする。弧の縁だけは輪郭として少し濃く残す。
        falloff = 0.75 - 0.45 * (distance / RADIUS)
        rim = 0.35 * smooth(1.0 - (RADIUS - distance) / 6.0)
        alpha = inside * min(1.0, falloff + rim)
        pixels.extend((1.0, 1.0, 1.0, alpha))

OUT.parent.mkdir(parents=True, exist_ok=True)
image = bpy.data.images.new("vision_cone", WIDTH, HEIGHT, alpha=True)
image.pixels = pixels
image.filepath_raw = str(OUT)
image.file_format = "PNG"
image.save()
print("Created", OUT, WIDTH, "x", HEIGHT)
