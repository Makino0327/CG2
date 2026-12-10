#pragma once
#include <cstdint>

namespace cg2Engine {

namespace object3dBinding {
    // モデル描画のルートシグネチャと描画コマンドが共有するスロット。
    enum Slot : uint32_t {
        kMaterial, kDirectionalLight, kTransform, kCamera, kVertexPalette,
        kModelTexture, kEnvironment, kDissolve, kShadowParameters, kShadowMap, kMuzzleLight,
        kSlotCount
    };
}

namespace skinningBinding {
    // スキニングの入力、出力、頂点数を渡すコンピュート用スロット。
    enum Slot : uint32_t {
        kMatrixPalette, kInputVertices, kInfluences, kOutputVertices, kInformation,
        kSlotCount
    };
}

} // cg2Engine 名前空間の終わり
