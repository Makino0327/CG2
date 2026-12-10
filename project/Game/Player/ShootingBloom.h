#pragma once
#include <cstdint>
#include <algorithm>
#include <cmath>
#include "../../Engine/Math/Math.h"

namespace cg2Engine {
class ParticleSystem;
} // cg2Engine 名前空間の終わり

// タイトルと本編で共有する射撃の発光設定。変更は範囲を確認する関数を通す。
class ShootingBloom final {
public:
    // 演出の長さは固定値として公開し、外部からの変更を禁止する。
    static constexpr float kMuzzleFlashDurationScale = 1.50f;
    static constexpr std::int32_t kMuzzleLightDurationFrames = 9;
    static constexpr cg2Engine::Vector3 kMuzzleLightColor{ 1.0f, 0.65f, 0.30f };
    static constexpr float kShotShockwaveSeconds = 0.16f;

    // 調整画面と設定関数で、同じ許容範囲を使う。
    static constexpr float kMaxBulletTrailStrength = 3.0f;
    static constexpr float kMaxMuzzleFlashStrength = 3.0f;
    static constexpr float kMaxMuzzleLightIntensity = 20.0f;
    static constexpr float kMinMuzzleLightRadius = 1.0f;
    static constexpr float kMaxMuzzleLightRadius = 10.0f;

    // タイトルと本編で、同じ発射炎を発射位置に重ねる。
    static void EmitMuzzleFlash(cg2Engine::ParticleSystem& particles, const cg2Engine::Vector3& position,
        const cg2Engine::Vector3& direction, bool isShotgun);

    // 設定値はコピーで返し、内部変数への参照やポインタを渡さない。
    static float GetBulletTrailStrength() { return sBulletTrailStrength; }
    static float GetMuzzleFlashStrength() { return sMuzzleFlashStrength; }
    static float GetMuzzleLightIntensity() { return sMuzzleLightIntensity; }
    static float GetMuzzleLightRadius() { return sMuzzleLightRadius; }
    static bool IsMuzzleLightPreviewEnabled() { return sPreviewMuzzleLight; }

    // 無効な数値は採用せず、現在の調整画面で扱う範囲に制限する。
    static void SetBulletTrailStrength(float strength) {
        if (std::isfinite(strength)) { sBulletTrailStrength = std::clamp(strength, 0.0f, kMaxBulletTrailStrength); }
    }
    static void SetMuzzleFlashStrength(float strength) {
        if (std::isfinite(strength)) { sMuzzleFlashStrength = std::clamp(strength, 0.0f, kMaxMuzzleFlashStrength); }
    }
    static void SetMuzzleLightIntensity(float intensity) {
        if (std::isfinite(intensity)) { sMuzzleLightIntensity = std::clamp(intensity, 0.0f, kMaxMuzzleLightIntensity); }
    }
    static void SetMuzzleLightRadius(float radius) {
        if (std::isfinite(radius)) { sMuzzleLightRadius = std::clamp(radius, kMinMuzzleLightRadius, kMaxMuzzleLightRadius); }
    }
    // 点灯し続けるデバッグ表示だけを切り替える。
    static void SetMuzzleLightPreviewEnabled(bool enabled) { sPreviewMuzzleLight = enabled; }

private:
    // 設定専用のクラスなので、インスタンスは生成しない。
    ShootingBloom() = delete;

    inline static float sBulletTrailStrength = 1.80f;
    inline static float sMuzzleFlashStrength = 2.60f;
    inline static float sMuzzleLightIntensity = 20.0f;
    inline static float sMuzzleLightRadius = 6.0f;
    inline static bool sPreviewMuzzleLight = false;
};
