#pragma once
#include <cstdint>

#include <algorithm>
#include "../../Engine/Utils/FrameTiming.h"
#include <array>

// ショットガンの発砲後に行うポンプ操作の時刻と移動量。
// tools/blender/build_shotgun_animations.py の PUMP_KEYS などと同じ値を使う。
namespace shotgunPump {
    inline constexpr float kFramesPerSecond = cg2Engine::frameTiming::kFramesPerSecond;
    // 発砲アニメーション（Shotgun_Shoot）の長さ。
    inline constexpr float kDuration = 0.62f;
    // ポンプを引き切ったときの移動量（OBJ座標）。
    inline constexpr float kTravel = 0.065f;
    // ポンプを引き切った直後に空のシェルを排出する。
    inline constexpr float kShellEjectTime = 0.34f;

    struct Key { float time; float value; };
    // 反動の後に引き、少し止めてから前へ戻す。
    inline constexpr std::array<Key, 5> kPumpKeys{{
        { 0.0f, 0.0f }, { 0.20f, 0.0f }, { 0.31f, 1.0f }, { 0.37f, 1.0f }, { 0.50f, 0.0f },
    }};

    // 区間ごとに滑らかにつなぐ。Blender側の curve() と同じ計算。
    inline float GetPumpAmount(float time) {
        for (size_t i = 1; i < kPumpKeys.size(); ++i) {
            const Key& a = kPumpKeys[i - 1];
            const Key& b = kPumpKeys[i];
            if (time <= b.time) {
                float u = std::clamp((time - a.time) / (b.time - a.time), 0.0f, 1.0f);
                u = u * u * (3.0f - 2.0f * u);
                return a.value + (b.value - a.value) * u;
            }
        }
        return kPumpKeys.back().value;
    }

    // 発砲アニメーションと同じ1/60秒刻みで進め、排莢の瞬間を一度だけ知らせる。
    class Playback {
    public:
        void Start() { frame_ = 0; }
        void Cancel() { frame_ = kFrameCount; }
        bool IsActive() const { return frame_ < kFrameCount; }
        float GetTime() const { return frame_ / kFramesPerSecond; }
        // 再生していないときはポンプを前に置く。
        float GetPumpAmount() const { return IsActive() ? shotgunPump::GetPumpAmount(GetTime()) : 0.0f; }

        bool Advance() {
            if (!IsActive()) { return false; }
            const float previousTime = GetTime();
            ++frame_;
            return previousTime < kShellEjectTime && GetTime() >= kShellEjectTime;
        }

    private:
        static constexpr std::int32_t kFrameCount = static_cast<std::int32_t>(kDuration * kFramesPerSecond + 0.5f);
        std::int32_t frame_ = kFrameCount;
    };
}
