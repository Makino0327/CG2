#pragma once
#include <numbers>
#include <algorithm>
#include <array>
#include <cmath>
#include "../../engine/math/Math.h"

// 発電機のBOX外周へ余白を足し、敵が停止する候補位置を作る
// 発電機の周囲を均等に調べるための接近候補地点の数。
inline constexpr size_t kGeneratorApproachPointCount = 16;

inline std::array<CG2Engine::Vector3, kGeneratorApproachPointCount> GetGeneratorApproachPoints(
    const CG2Engine::Vector3& center, const CG2Engine::Vector3& size, float margin, float groundY)
{
    std::array<CG2Engine::Vector3, kGeneratorApproachPointCount> points{};
    const float halfX = std::fabs(size.x) * 0.5f + margin;
    const float halfZ = std::fabs(size.z) * 0.5f + margin;
    for (size_t index = 0; index < points.size(); ++index) {
        const float angle = static_cast<float>(index) * (2.0f * std::numbers::pi_v<float>) / static_cast<float>(points.size());
        const float x = std::cos(angle);
        const float z = std::sin(angle);
        // 楕円ではなく余白付きBOXの外周へ置き、角でも本体にめり込ませない
        const float distance = (std::min)(
            halfX / (std::max)(std::fabs(x), 0.0001f),
            halfZ / (std::max)(std::fabs(z), 0.0001f));
        points[index] = { center.x + x * distance, groundY, center.z + z * distance };
    }
    return points;
}
