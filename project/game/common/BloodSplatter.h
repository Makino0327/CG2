#pragma once

#include "../../engine/particle/Particle.h"
#include "../collision/Collision.h"
#include <array>
#include <random>

namespace HitEffects {
    // 敵とプレイヤーで、発光しない暗赤色の血しぶきの見た目を統一する。
    inline void EmitBloodSplatter(
        ParticleSystem* bloodParticleSystem,
        const SurfaceContact& surface)
    {
        if (!bloodParticleSystem) {
            return;
        }

        // 上面や側面でも、ばらつきが表面に沿うように2本の軸を作る。
        const Vector3& outward = surface.normal;
        const auto [side, up] = surface.GetTangents();

        // 被弾方向を中心に密度の高い扇状の血しぶきを作る
        constexpr int kBloodParticleCount = 22;
        // 色は粒子番号に合わせ、暗い色から順に繰り返し使う。
        constexpr std::array<Vector4, 3> kBloodColors{{
            { 0.30f, 0.008f, 0.006f, 0.55f },
            { 0.52f, 0.014f, 0.008f, 0.50f },
            { 0.68f, 0.025f, 0.012f, 0.45f },
        }};

        // 粒子が同じ位置に重ならないよう発生位置をランダムに散らす
        static std::mt19937 randomEngine(std::random_device{}());
        std::uniform_real_distribution<float> sideOffsetDistribution(-0.38f, 0.38f);
        std::uniform_real_distribution<float> heightOffsetDistribution(-0.28f, 0.38f);
        std::uniform_real_distribution<float> depthOffsetDistribution(0.0f, 0.22f);
        std::uniform_real_distribution<float> sizeDistribution(0.55f, 1.0f);

        for (int index = 0; index < kBloodParticleCount; ++index) {
            float ratio = static_cast<float>(index) /
                static_cast<float>(kBloodParticleCount - 1);

            // -1.0から1.0へ変化させて左右へ広げる
            float sideRatio = ratio * 2.0f - 1.0f;
            float forwardPower = 1.2f + 0.18f * static_cast<float>(index % 6);
            float sidePower = sideRatio * (0.65f + 0.12f * static_cast<float>(index % 5));
            float upwardPower = 0.25f + 0.16f * static_cast<float>(index % 7);

            Vector3 velocity = {
                outward.x * forwardPower + side.x * sidePower + up.x * upwardPower,
                outward.y * forwardPower + up.y * upwardPower,
                outward.z * forwardPower + side.z * sidePower + up.z * upwardPower
            };

            float size = sizeDistribution(randomEngine);
            float lifeTime = 0.28f + 0.045f * static_cast<float>(index % 6);

            float sideOffset = sideOffsetDistribution(randomEngine);
            float heightOffset = heightOffsetDistribution(randomEngine);
            // 粒子の大きさに応じて余白を取り、最初のフレームから体の外へ出す。
            const Vector3 spawnBase = surface.Offset(size * 0.5f + 0.15f + depthOffsetDistribution(randomEngine));

            Vector3 spawnPosition = {
                spawnBase.x + side.x * sideOffset + up.x * heightOffset,
                spawnBase.y + up.y * heightOffset,
                spawnBase.z + side.z * sideOffset + up.z * heightOffset
            };

            const Vector4& color = kBloodColors[static_cast<size_t>(index) % kBloodColors.size()];

            bloodParticleSystem->Emit(
                spawnPosition,
                { size, size, size },
                velocity,
                color,
                lifeTime);
        }

        // 大きな粒はさらに外へ離し、胴体で隠れにくくする。
        bloodParticleSystem->Emit(
            surface.Offset(0.70f),
            { 1.1f, 1.1f, 1.1f },
            { outward.x * 0.7f + up.x * 0.3f, outward.y * 0.7f + up.y * 0.3f,
                outward.z * 0.7f + up.z * 0.3f },
            { 0.38f, 0.008f, 0.005f, 0.48f },
            0.22f);
    }
}

