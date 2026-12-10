#pragma once
#include <cstdint>

#include "../../Engine/Particle/Particle.h"
#include "../Collision/Collision.h"
#include <array>
#include <random>

namespace hitEffects {
    // 敵とプレイヤーで、発光しない暗赤色の血しぶきの見た目を統一する。
    inline void EmitBloodSplatter(
        cg2Engine::ParticleSystem* bloodParticleSystem,
        const SurfaceContact& surface) {
        if (!bloodParticleSystem) {
            return;
        }

        // 上面や側面でも、ばらつきが表面に沿うように2本の軸を作る。
        const cg2Engine::Vector3& outward = surface.normal;
        const auto [side, up] = surface.GetTangents();

        // 被弾方向を中心に密度の高い扇状の血しぶきを作る
        constexpr std::int32_t kBloodParticleCount = 22;
        // 色は粒子番号に合わせ、暗い色から順に繰り返し使う。
        constexpr std::array<cg2Engine::Vector4, 3> kBloodColors{{
            { 0.30f, 0.008f, 0.006f, 0.55f },
            { 0.52f, 0.014f, 0.008f, 0.50f },
            { 0.68f, 0.025f, 0.012f, 0.45f },
        }};

        // 着弾点から外へ飛ぶ粒子に、位置・速度・寿命のばらつきを付ける。
        const float kSideOffsetLimit = 0.38f;
        const float kHeightOffsetBelow = 0.28f;
        const float kHeightOffsetAbove = 0.38f;
        const float kDepthOffsetLimit = 0.22f;
        const float kMinParticleScale = 0.55f;
        const std::int32_t kForwardVariationSteps = 6;
        const std::int32_t kLifetimeVariationSteps = 6;
        const std::int32_t kSideVariationSteps = 5;
        const std::int32_t kUpVariationSteps = 7;
        const float kForwardPower = 1.2f;
        const float kForwardPowerStep = 0.18f;
        const float kSidePower = 0.65f;
        const float kSidePowerStep = 0.12f;
        const float kUpPower = 0.25f;
        const float kUpPowerStep = 0.16f;
        const float kMinParticleLifetime = 0.28f;
        const float kLifetimeStep = 0.045f;
        const float kSurfaceClearance = 0.15f;

        // 粒子が同じ位置に重ならないよう発生位置をランダムに散らす
        static std::mt19937 sRandomEngine(std::random_device{}());
        std::uniform_real_distribution<float> sideOffsetDistribution(-kSideOffsetLimit, kSideOffsetLimit);
        std::uniform_real_distribution<float> heightOffsetDistribution(-kHeightOffsetBelow, kHeightOffsetAbove);
        std::uniform_real_distribution<float> depthOffsetDistribution(0.0f, kDepthOffsetLimit);
        std::uniform_real_distribution<float> sizeDistribution(kMinParticleScale, 1.0f);

        for (std::int32_t index = 0; index < kBloodParticleCount; ++index) {
            float ratio = static_cast<float>(index) /
                static_cast<float>(kBloodParticleCount - 1);

            // -1.0から1.0へ変化させて左右へ広げる
            float sideRatio = ratio * 2.0f - 1.0f;
            float forwardPower = kForwardPower + kForwardPowerStep * static_cast<float>(index % kForwardVariationSteps);
            float sidePower = sideRatio * (kSidePower + kSidePowerStep * static_cast<float>(index % kSideVariationSteps));
            float upwardPower = kUpPower + kUpPowerStep * static_cast<float>(index % kUpVariationSteps);

            cg2Engine::Vector3 velocity = {
                outward.x * forwardPower + side.x * sidePower + up.x * upwardPower,
                outward.y * forwardPower + up.y * upwardPower,
                outward.z * forwardPower + side.z * sidePower + up.z * upwardPower
            };

            float size = sizeDistribution(sRandomEngine);
            float lifeTime = kMinParticleLifetime + kLifetimeStep * static_cast<float>(index % kLifetimeVariationSteps);

            float sideOffset = sideOffsetDistribution(sRandomEngine);
            float heightOffset = heightOffsetDistribution(sRandomEngine);
            // 粒子の大きさに応じて余白を取り、最初のフレームから体の外へ出す。
            const cg2Engine::Vector3 spawnBase = surface.Offset(size * 0.5f + kSurfaceClearance + depthOffsetDistribution(sRandomEngine));

            cg2Engine::Vector3 spawnPosition = {
                spawnBase.x + side.x * sideOffset + up.x * heightOffset,
                spawnBase.y + up.y * heightOffset,
                spawnBase.z + side.z * sideOffset + up.z * heightOffset
            };

            const cg2Engine::Vector4& color = kBloodColors[static_cast<size_t>(index) % kBloodColors.size()];

            bloodParticleSystem->Emit(
                spawnPosition,
                { size, size, size },
                velocity,
                color,
                lifeTime);
        }

        // 大きい血の粒を体から離して見えやすくする。
        const float kLargeParticleOffset = 0.70f;
        const float kLargeParticleSize = 1.1f;
        const float kLargeParticleOutwardSpeed = 0.7f;
        const float kLargeParticleUpSpeed = 0.3f;
        const float kLargeParticleLifetime = 0.22f;

        const cg2Engine::Vector4 kLargeParticleColor{ 0.38f, 0.008f, 0.005f, 0.48f };

        // 大きな粒はさらに外へ離し、胴体で隠れにくくする。
        bloodParticleSystem->Emit(
            surface.Offset(kLargeParticleOffset),
            { kLargeParticleSize, kLargeParticleSize, kLargeParticleSize },
            { outward.x * kLargeParticleOutwardSpeed + up.x * kLargeParticleUpSpeed, outward.y * kLargeParticleOutwardSpeed + up.y * kLargeParticleUpSpeed,
                outward.z * kLargeParticleOutwardSpeed + up.z * kLargeParticleUpSpeed },
            kLargeParticleColor,
            kLargeParticleLifetime);
    }
}

