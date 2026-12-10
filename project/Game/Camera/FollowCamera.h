#pragma once
#include <cstdint>

#include "../../Engine/Math/Math.h"

namespace cg2Engine {
class Camera;
} // cg2Engine 名前空間の終わり

class FollowCamera {
public:
    // カメラを初期化する
    void Initialize(cg2Engine::Camera* camera);

    // ターゲット座標に向かってカメラを追従させる
    void Update();

    // 追従対象のワールド座標を設定する
    void SetTarget(const cg2Engine::Vector3& targetPosition);

    // 指定した強さとフレーム数でカメラシェイクを開始する
    void StartShake(float power = 0.85f, std::int32_t durationFrames = 24);

private:
    // 実際に動かすカメラ
    cg2Engine::Camera* camera_ = nullptr;

    // 追従対象の座標
    cg2Engine::Vector3 targetPosition_ = { 0.0f, 0.0f, 0.0f };

    // 見下ろす角度を保ったままカメラを下げ、キャラクターを約1.2倍に大きく映す。
    // 高さと後ろへの距離を同じ比率で縮め、画面内のプレイヤーの位置は変えない。
    cg2Engine::Vector3 offset_ = { 0.0f, 42.0f, -4.96f };

    // 少し上から見るための回転
    cg2Engine::Vector3 rotate_ = { 1.5f, 0.0f, 0.0f };

    // 追従のなめらかさ
    float easeRate_ = 0.08f;

    // 追従補間だけを行った、シェイク前のカメラ位置
    cg2Engine::Vector3 smoothedPosition_ = { 0.0f, 0.0f, 0.0f };

    // シェイクの最大振れ幅
    float shakePower_ = 0.0f;

    // シェイク全体のフレーム数
    std::int32_t shakeDurationFrames_ = 0;

    // シェイクの残りフレーム数
    std::int32_t shakeRemainingFrames_ = 0;

    // 初回だけ補間なしで合わせるためのフラグ
    bool isFirstUpdate_ = true;
};
