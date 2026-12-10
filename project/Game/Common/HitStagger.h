#pragma once
#include <cstdint>

#include "../../Engine/Math/Math.h"

#include <cmath>

// 攻撃元の位置を覚え、ひるみ中だけ移動と攻撃の更新を止める。
class HitStagger {
public:
    void Start(const cg2Engine::Vector3& attackOrigin, std::int32_t frames) {
        attackOrigin_ = attackOrigin;
        framesRemaining_ = frames;
        active_ = frames > 0;
    }

    bool Update() {
        // 最後に停止したフレームでも、後から行う接触ダメージの判定を止める。
        active_ = framesRemaining_ > 0;
        if (active_) { --framesRemaining_; }
        return active_;
    }

    bool IsActive() const { return active_; }

    float GetFacingYaw(const cg2Engine::Vector3& position, float currentYaw) const {
        const float dx = attackOrigin_.x - position.x;
        const float dz = attackOrigin_.z - position.z;
        // 真上や真下など、水平方向を決められない攻撃では今の向きを保つ。
        return dx * dx + dz * dz > 0.000001f ? std::atan2(dx, dz) : currentYaw;
    }

private:
    cg2Engine::Vector3 attackOrigin_{};
    std::int32_t framesRemaining_ = 0;
    bool active_ = false;
};
