#pragma once
#include <cstdint>

namespace CG2Engine {

namespace Object3dBinding {
    // モデル描画のルートシグネチャと描画コマンドが共有するスロット。
    enum Slot : uint32_t {
        kMaterial, kDirectionalLight, kTransform, kCamera, kVertexPalette,
        kModelTexture, kEnvironment, kDissolve, kShadowParameters, kShadowMap, kMuzzleLight,
        kSlotCount
    };
}

namespace SkinningBinding {
    // スキニングの入力、出力、頂点数を渡すコンピュート用スロット。
    enum Slot : uint32_t {
        kMatrixPalette, kInputVertices, kInfluences, kOutputVertices, kInformation,
        kSlotCount
    };
}

} // CG2Engine 名前空間の終わり
