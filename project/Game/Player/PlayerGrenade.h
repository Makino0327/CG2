#pragma once
#include <cstdint>

#include <memory>
#include <vector>

#include "../../Engine/Graphics3D/Object3d/Object3d.h"
#include "../../Engine/Math/Math.h"
#include "../../Scene/LevelLoader.h"

namespace cg2Engine {
class Camera;
class Object3dCommon;
} // cg2Engine 名前空間の終わり

class PlayerGrenade {
public:
    // 投擲開始位置と方向を受け取り、グレネードを初期化する
    void Initialize(
        cg2Engine::Object3dCommon* object3dCommon,
        cg2Engine::Camera* camera,
        const cg2Engine::Vector3& position,
        const cg2Engine::Vector3& throwVelocity,
        const std::vector<LevelColliderData>* floorColliders,
        const std::vector<LevelColliderData>* wallColliders);

    // 目標までの水平距離と滞空時間から初速を求める。
    static cg2Engine::Vector3 CalculateThrowVelocity(const cg2Engine::Vector3& position, const cg2Engine::Vector3& target);

    // 飛行と同じ衝突処理で、投げた位置から最初の接地点までを予測する。
    static bool TryPredictFirstLanding(
        const cg2Engine::Vector3& position, const cg2Engine::Vector3& throwVelocity,
        const std::vector<LevelColliderData>* floorColliders,
        const std::vector<LevelColliderData>* wallColliders,
        cg2Engine::Vector3& landing, std::vector<cg2Engine::Vector3>& trajectory);

    // 放物運動、壁の反射、床への着地、爆発タイマーを更新する。
    void Update();

    // 爆発前のグレネードを描画する
    void Draw();

    // 爆発処理が終わり、Playerの配列から削除してよいか返す
    bool IsDead() const { return isDead_; }

    // 爆発が始まったか返す
    bool IsExploded() const { return isExploded_; }

    // 爆発位置を一度だけPlayerへ渡す
    bool ConsumeExplosion(cg2Engine::Vector3& explosionPosition);

    // 現在のワールド座標を返す
    const cg2Engine::Vector3& GetWorldPosition() const { return position_; }

private:
    // 描画リソースを作らずに飛行を始める準備をする。
    void InitializeMotion(
        const cg2Engine::Vector3& position, const cg2Engine::Vector3& throwVelocity,
        const std::vector<LevelColliderData>* floorColliders,
        const std::vector<LevelColliderData>* wallColliders);

    // 重力を加え、壁や床への接触を1フレーム分処理する。
    void StepMotion();

    // 現在位置にある床の上面を取得する
    bool GetGroundHeight(float x, float z, float& groundY) const;

    // 壁へ入り込んだ分を戻し、速度を反射させる
    void ResolveWallCollision(const cg2Engine::Vector3& previousPosition);

    // 1秒後に呼ばれる爆発処理をまとめる
    void Explode();

private:
    // グレネードの3Dモデル
    std::unique_ptr<cg2Engine::Object3d> object_;

    // 現在位置
    cg2Engine::Vector3 position_ = { 0.0f, 0.0f, 0.0f };

    // 移動速度
    cg2Engine::Vector3 velocity_ = { 0.0f, 0.0f, 0.0f };

    // 現在の回転
    cg2Engine::Vector3 rotation_ = { 0.0f, 0.0f, 0.0f };

    // 投擲中の回転速度
    cg2Engine::Vector3 angularVelocity_ = { 0.11f, 0.16f, 0.08f };

    // Blender JSONから読み込んだ床コライダー一覧
    const std::vector<LevelColliderData>* floorColliders_ = nullptr;

    // Blender JSONから読み込んだ壁コライダー一覧
    const std::vector<LevelColliderData>* wallColliders_ = nullptr;

    // 球として扱うグレネードの半径
    static constexpr float kColliderRadius = 0.24f;

    // 最初に床へ接触してからの経過フレーム
    std::int32_t fuseTimer_ = 0;

    // 床への接触後、60FPSで約1秒後に爆発させる
    std::int32_t fuseDuration_ = 60;

    // 床に着地して停止し、爆発待ちに入ったか。
    bool isLanded_ = false;

    // 爆発処理を開始したか
    bool isExploded_ = false;

    // 爆発通知をPlayerへ渡し終えたか
    bool isExplosionConsumed_ = false;

    // Playerの配列から削除してよいか
    bool isDead_ = false;
};
