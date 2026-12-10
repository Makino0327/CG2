#include "ShootingBloom.h"
#include "../../Engine/Particle/Particle.h"
#include <span>

namespace {
    // 発射炎を、外側の炎から明るい中心へ順に重ねる。
    struct FlashLayer {
        cg2Engine::Vector3 scale;
        cg2Engine::Vector4 color;
        float lifetime;
    };

    constexpr FlashLayer kHandgunFlash[] = {
        {{ 0.70f, 0.70f, 0.70f }, { 1.0f, 0.34f, 0.05f, 0.38f }, 0.05f},
        {{ 0.40f, 0.40f, 0.40f }, { 1.0f, 0.72f, 0.22f, 0.90f }, 0.035f},
        {{ 0.20f, 0.20f, 0.20f }, { 1.0f, 0.95f, 0.72f, 1.0f }, 0.025f},
    };
    constexpr FlashLayer kShotgunFlash[] = {
        {{ 1.0f, 1.0f, 1.0f }, { 1.0f, 0.38f, 0.06f, 0.48f }, 0.05f},
        {{ 0.50f, 0.50f, 0.50f }, { 1.0f, 0.92f, 0.58f, 0.90f }, 0.035f},
    };

    // 通常弾では発射方向と直交する左右にも小さな火花を飛ばす。
    constexpr FlashLayer kSideFlash{{ 0.18f, 0.18f, 0.18f }, { 1.0f, 0.46f, 0.08f, 0.40f }, 0.04f};
    const float kSideOffset = 0.30f;
    const float kSideSpeed = 0.60f;
}

void ShootingBloom::EmitMuzzleFlash(cg2Engine::ParticleSystem& particles, const cg2Engine::Vector3& position,
    const cg2Engine::Vector3& direction, bool isShotgun) {
    const float strength = GetMuzzleFlashStrength();
    const std::span<const FlashLayer> layers = isShotgun
        ? std::span<const FlashLayer>{ kShotgunFlash }
        : std::span<const FlashLayer>{ kHandgunFlash };
    for (const FlashLayer& layer : layers) {
        particles.Emit(position, layer.scale, {}, layer.color,
            layer.lifetime * kMuzzleFlashDurationScale, strength);
    }

    if (!isShotgun) {
        const cg2Engine::Vector3 side{ -direction.z, 0.0f, direction.x };
        // 左と右で同じ見た目を使い、位置と速度の向きだけを反転する。
        for (float sign : { 1.0f, -1.0f }) {
            particles.Emit({ position.x + sign * side.x * kSideOffset, position.y,
                position.z + sign * side.z * kSideOffset }, kSideFlash.scale,
                { sign * side.x * kSideSpeed, 0.0f, sign * side.z * kSideSpeed },
                kSideFlash.color, kSideFlash.lifetime * kMuzzleFlashDurationScale, strength);
        }
    }
}
