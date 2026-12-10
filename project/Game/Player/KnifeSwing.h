#pragma once
#include <cstdint>

#include "../../Engine/Animation/Animation.h"
#include "../../Engine/Utils/FrameTiming.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace knifeSwing {
    // 再生時間に合わせて、振り抜きと構えに戻る時刻を同じ割合で縮める。
    inline constexpr std::int32_t kFrameCount = 39;
    inline constexpr float kFramesPerSecond = cg2Engine::frameTiming::kFramesPerSecond;
    inline constexpr float kDuration = kFrameCount / kFramesPerSecond;
    inline constexpr float kTimingScale = kDuration / 0.90f;
    // 斬撃が正面を横切る時刻。画面と命中判定で同じ値を使う。
    inline constexpr float kImpactTime = 0.43f * kTimingScale;
    // 歩行の接地中に足が後ろへ動く距離に合わせた、1フレームあたりの移動量。
    inline constexpr float kWalkSpeed = 0.054f;

    inline bool CrossedImpact(float previousTime, float currentTime) {
        return previousTime < kImpactTime && currentTime >= kImpactTime;
    }

    // 歩きの姿勢から振り始め、振り終わったら歩きの姿勢へ戻す。
    inline float GetPoseWeight(float time) {
        const auto smooth = [](float value) {
            value = std::clamp(value, 0.0f, 1.0f);
            return value * value * (3.0f - 2.0f * value);
        };
        return smooth(time / (0.19f * kTimingScale)) * smooth((kDuration - time) / (0.30f * kTimingScale));
    }

    // 斬撃の時刻は、途中で歩き始めたり止まったりしても進み続ける。
    class Playback {
    public:
        void Start() { frame_ = 0; }
        void Cancel() { frame_ = kFrameCount; }
        bool IsActive() const { return frame_ < kFrameCount; }
        float GetTime() const { return frame_ / kFramesPerSecond; }

        bool Advance() {
            if (!IsActive()) { return false; }
            const float previousTime = GetTime();
            ++frame_;
            return CrossedImpact(previousTime, GetTime());
        }

    private:
        std::int32_t frame_ = kFrameCount;
    };

    inline void Retime(cg2Engine::Animation& animation) {
        struct TimingKey { float source; float target; };
        // 元の斬撃を、構え・ため・振り抜き・戻しの区間ごとに調整する。
        const std::array<TimingKey, 6> timings{{
            { 0.0f, 0.0f }, { 0.20f, 0.23f * kTimingScale }, { 0.267f, 0.34f * kTimingScale },
            { 0.383f, kImpactTime }, { 0.48f, 0.52f * kTimingScale }, { animation.duration, kDuration },
        }};
        const auto retimeKeys = [&timings](auto& keys) {
            for (auto& key : keys) {
                const auto end = std::lower_bound(timings.begin() + 1, timings.end(), key.time,
                    [](const TimingKey& timing, float time) { return timing.source < time; });
                if (end == timings.end()) {
                    key.time = kDuration;
                    continue;
                }
                const auto& start = *(end - 1);
                const float fraction = (key.time - start.source) / (end->source - start.source);
                key.time = std::lerp(start.target, end->target, fraction);
            }
        };
        for (auto& [name, track] : animation.nodeAnimations) {
            retimeKeys(track.translate.keyframes);
            retimeKeys(track.rotate.keyframes);
            retimeKeys(track.scale.keyframes);
        }
        animation.duration = kDuration;
    }
}
