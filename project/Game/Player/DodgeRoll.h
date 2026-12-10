#pragma once
#include <cstdint>

#include "../../Engine/Animation/Animation.h"
#include "../../Engine/Utils/FrameTiming.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

// 回避ローリングの時間・移動量・無敵時間。画面の動きと当たり判定で同じ値を使う。
namespace dodgeRoll {
    inline constexpr std::int32_t kFrameCount = 36;
    inline constexpr float kFramesPerSecond = cg2Engine::frameTiming::kFramesPerSecond;
    inline constexpr float kDuration = kFrameCount / kFramesPerSecond;
    // SwatRoll.gltf の4方向の転がり（元は約1.33秒）を、回避に使える速さまで一様に縮める。
    // 元のモーションは最初から回り始めるため、区間ごとに縮めると出だしが不自然に速くなる。
    inline constexpr float kSourceDuration = 1.3333334f;
    inline constexpr float kTimeScale = kDuration / kSourceDuration;
    // 体が回り始めてから床を転がり終えるまでを無敵にし、出だしと立ち上がりは被弾する。
    inline constexpr std::int32_t kInvincibleStartFrame = 3;
    inline constexpr std::int32_t kInvincibleEndFrame = 30;

    // 移動方向を、体の向きに対する前・後・左・右に分ける。並びはモーションファイルと同じ。
    enum class Direction { kForward, kBack, kLeft, kRight };
    // 連続して転がり続けられないよう、終わってから次を受け付けるまでの待ち時間。
    inline constexpr std::int32_t kCooldownFrames = 18;
    // 1フレームあたりの最大移動量。走る速さ（0.2）より少し速い。
    inline constexpr float kPeakSpeed = 0.22f;

    inline bool IsInvincible(std::int32_t frame) {
        return frame >= kInvincibleStartFrame && frame < kInvincibleEndFrame;
    }

    // 蹴り出しで素早く加速し、転がる間は速さを保ち、起き上がりながら止まる。
    inline float GetSpeed(std::int32_t frame) {
        if (frame < 0 || frame >= kFrameCount) { return 0.0f; }
        const auto smooth = [](float value) {
            value = std::clamp(value, 0.0f, 1.0f);
            return value * value * (3.0f - 2.0f * value);
        };
        const float start = smooth((frame + 1) / 4.0f);
        const float stop = smooth((kFrameCount - 2 - frame) / 10.0f);
        return kPeakSpeed * start * stop;
    }

    // 元のモーションのキー時刻を一律に縮める。
    inline void Retime(cg2Engine::Animation& animation) {
        for (auto& [name, track] : animation.nodeAnimations) {
            for (auto& key : track.translate.keyframes) { key.time *= kTimeScale; }
            for (auto& key : track.rotate.keyframes) { key.time *= kTimeScale; }
            for (auto& key : track.scale.keyframes) { key.time *= kTimeScale; }
        }
        animation.duration = kDuration;
    }

    // 体の正面（yaw）と移動方向から、どの向きの転がりを使うかを決める。
    // forward/right は移動方向を体の前方向と右方向へ分けた量。移動モーションの選び方と同じ。
    inline Direction Classify(float forward, float right) {
        if (std::abs(forward) >= std::abs(right)) { return forward >= 0.0f ? Direction::kForward : Direction::kBack; }
        return right < 0.0f ? Direction::kLeft : Direction::kRight;
    }

    // 選んだ転がりの向きが移動方向とぴったり合うよう、体の向き（yaw）を決め直す。
    // 前転は移動方向を向き、後転は背を向け、横転がりは移動方向を体の左右に置く。
    inline float GetBodyYaw(float moveYaw, Direction direction) {
        constexpr float kHalfPi = 1.5707963f;

        // Direction の定義順に、前・後・左・右の補正角度を並べる。
        constexpr std::array<float, 4> kYawOffsets{
            0.0f, 2.0f * kHalfPi, kHalfPi, -kHalfPi
        };

        // 方向に対応する角度を足す。範囲外なら移動方向をそのまま返す。
        const auto index = static_cast<std::size_t>(direction);
        return index < kYawOffsets.size() ? moveYaw + kYawOffsets[index] : moveYaw;
    }

    // 1/60秒ずつ進め、モーションと移動・無敵時間を同じフレーム番号で扱う。
    class Playback {
    public:
        void Start() { frame_ = 0; }
        void Cancel() { frame_ = kFrameCount; }
        bool IsActive() const { return frame_ < kFrameCount; }
        std::int32_t GetFrame() const { return frame_; }
        bool IsInvincible() const { return IsActive() && dodgeRoll::IsInvincible(frame_); }

        // このフレームの移動量を返し、次のフレームへ進める。
        float Advance() {
            if (!IsActive()) { return 0.0f; }
            return GetSpeed(frame_++);
        }

    private:
        std::int32_t frame_ = kFrameCount;
    };
}
