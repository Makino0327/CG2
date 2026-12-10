#pragma once
#include <cstdint>

namespace CG2Engine {

// 形状によらず、現在設定されているパイプラインで粒子を描画する。
class IParticleMesh {
public:
    virtual ~IParticleMesh() = default;
    virtual void DrawInstanced(uint32_t instanceCount) = 0;
};

} // CG2Engine 名前空間の終わり
