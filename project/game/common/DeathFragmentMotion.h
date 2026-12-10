#pragma once

namespace DeathFragmentMotion {
    // 敵とボスに共通する、破片の飛び出す位置・初速・回転の範囲。
    inline constexpr float kSpawnOffset = 0.45f;
    inline constexpr float kMaxSideSpeed = 2.8f;
    inline constexpr float kMinUpSpeed = 3.5f;
    inline constexpr float kMaxUpSpeed = 6.0f;
    inline constexpr float kMaxInitialRotation = 3.14f;
    inline constexpr float kMaxAngularSpeed = 7.0f;
    inline constexpr float kVerticalScale = 0.7f;

    // 床では一定以上の落下速度があるときだけ跳ね返る。
    inline constexpr float kMinimumBounceSpeed = 1.2f;
    inline constexpr float kBounceRestitution = 0.22f;
    inline constexpr float kFloorFriction = 0.55f;
}
