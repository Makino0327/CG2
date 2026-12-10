#pragma once
#include <algorithm>
#include <cmath>
#include "../../engine/math/Math.h"

namespace CG2Engine {
class ParticleSystem;
} // CG2Engine 名前空間の終わり

// タイトルと本編で共有する射撃の発光設定。変更は範囲を確認する関数を通す。
class ShootingBloom final {
public:
    // 演出の長さは固定値として公開し、外部からの変更を禁止する。
    static constexpr float muzzleFlashDurationScale = 1.50f;
    static constexpr int muzzleLightDurationFrames = 9;
    static constexpr CG2Engine::Vector3 kMuzzleLightColor{ 1.0f, 0.65f, 0.30f };
    static constexpr float kShotShockwaveSeconds = 0.16f;

    // 調整画面と設定関数で、同じ許容範囲を使う。
    static constexpr float kMaxBulletTrailStrength = 3.0f;
    static constexpr float kMaxMuzzleFlashStrength = 3.0f;
    static constexpr float kMaxMuzzleLightIntensity = 20.0f;
    static constexpr float kMinMuzzleLightRadius = 1.0f;
    static constexpr float kMaxMuzzleLightRadius = 10.0f;

    // タイトルと本編で、同じ発射炎を発射位置に重ねる。
    static void EmitMuzzleFlash(CG2Engine::ParticleSystem& particles, const CG2Engine::Vector3& position,
        const CG2Engine::Vector3& direction, bool isShotgun);

    // 設定値はコピーで返し、内部変数への参照やポインタを渡さない。
    static float GetBulletTrailStrength() { return bulletTrailStrength_; }
    static float GetMuzzleFlashStrength() { return muzzleFlashStrength_; }
    static float GetMuzzleLightIntensity() { return muzzleLightIntensity_; }
    static float GetMuzzleLightRadius() { return muzzleLightRadius_; }
    static bool IsMuzzleLightPreviewEnabled() { return previewMuzzleLight_; }

    // 無効な数値は採用せず、現在の調整画面で扱う範囲に制限する。
    static void SetBulletTrailStrength(float strength) {
        if (std::isfinite(strength)) { bulletTrailStrength_ = std::clamp(strength, 0.0f, kMaxBulletTrailStrength); }
    }
    static void SetMuzzleFlashStrength(float strength) {
        if (std::isfinite(strength)) { muzzleFlashStrength_ = std::clamp(strength, 0.0f, kMaxMuzzleFlashStrength); }
    }
    static void SetMuzzleLightIntensity(float intensity) {
        if (std::isfinite(intensity)) { muzzleLightIntensity_ = std::clamp(intensity, 0.0f, kMaxMuzzleLightIntensity); }
    }
    static void SetMuzzleLightRadius(float radius) {
        if (std::isfinite(radius)) { muzzleLightRadius_ = std::clamp(radius, kMinMuzzleLightRadius, kMaxMuzzleLightRadius); }
    }
    // 点灯し続けるデバッグ表示だけを切り替える。
    static void SetMuzzleLightPreviewEnabled(bool enabled) { previewMuzzleLight_ = enabled; }

private:
    // 設定専用のクラスなので、インスタンスは生成しない。
    ShootingBloom() = delete;

    inline static float bulletTrailStrength_ = 1.80f;
    inline static float muzzleFlashStrength_ = 2.60f;
    inline static float muzzleLightIntensity_ = 20.0f;
    inline static float muzzleLightRadius_ = 6.0f;
    inline static bool previewMuzzleLight_ = false;
};
