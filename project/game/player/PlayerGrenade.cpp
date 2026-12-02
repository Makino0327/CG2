#include "PlayerGrenade.h"

#include <algorithm>
#include <cfloat>
#include <cmath>

#include "../camera/Camera.h"
#include "../../engine/3d/obj3d/Object3dCommon.h"

namespace {
    constexpr float kGrenadeGravity = 0.012f;
    constexpr float kGrenadeLift = 0.28f;
    constexpr int kMaxPreviewFrames = 180;

    // 初速の計算と実際の飛行で、上下の動きを同じ手順で進める。
    void StepGrenadeVertical(float& y, float& speedY)
    {
        speedY -= kGrenadeGravity;
        y += speedY;
    }
}

Vector3 PlayerGrenade::CalculateThrowVelocity(const Vector3& position, const Vector3& target)
{
    // 球の底が目標の床に届くまでのフレーム数を数える。
    const float contactY = target.y + kColliderRadius;
    float y = position.y;
    float speedY = kGrenadeLift;
    int flightFrames = 0;
    do {
        StepGrenadeVertical(y, speedY);
        ++flightFrames;
    } while (flightFrames < kMaxPreviewFrames && (speedY > 0.0f || y > contactY));

    // 滞空中に目標へ届くように、横方向の初速を調整する。
    const float frames = static_cast<float>(flightFrames);
    return { (target.x - position.x) / frames, kGrenadeLift, (target.z - position.z) / frames };
}

bool PlayerGrenade::TryPredictFirstLanding(
    const Vector3& position, const Vector3& throwVelocity,
    const std::vector<LevelColliderData>* floorColliders,
    const std::vector<LevelColliderData>* wallColliders,
    Vector3& landing, std::vector<Vector3>& trajectory)
{
    trajectory.clear();
    if (!floorColliders || floorColliders->empty()) { return false; }

    // GPUリソースを持たない一時オブジェクトで、実物と同じ飛行を先に進める。
    PlayerGrenade preview;
    preview.InitializeMotion(position, throwVelocity, floorColliders, wallColliders);
    trajectory.reserve(kMaxPreviewFrames + 1);
    trajectory.push_back(position);
    for (int frame = 0; frame < kMaxPreviewFrames; ++frame) {
        preview.StepMotion();
        // 壁への反射も含め、実物がフレームごとに通る位置をつなぐ。
        trajectory.push_back(preview.position_);
        if (preview.isLanded_) {
            landing = preview.position_;
            // マーカーを置く座標は、グレネードの中心から半径を引いた床の上面。
            landing.y -= kColliderRadius;
            return true;
        }
    }
    // 接地しない場合は、着地点と同じく軌道も表示しない。
    trajectory.clear();
    return false;
}

void PlayerGrenade::Initialize(
    Object3dCommon* object3dCommon,
    Camera* camera,
    const Vector3& position,
    const Vector3& throwVelocity,
    const std::vector<LevelColliderData>* floorColliders,
    const std::vector<LevelColliderData>* wallColliders)
{
    InitializeMotion(position, throwVelocity, floorColliders, wallColliders);

    // grenade.objを描画するObject3dを作る
    object_ = std::make_unique<Object3d>();
    object_->Initialize(object3dCommon);
    object_->SetCamera(camera);
    object_->SetModel("grenade/grenade.obj");
    object_->SetScale({ 0.24f, 0.24f, 0.24f });
    object_->SetRotate(rotation_);
    object_->SetTranslate(position_);
    object_->Update();
}

void PlayerGrenade::InitializeMotion(
    const Vector3& position, const Vector3& throwVelocity,
    const std::vector<LevelColliderData>* floorColliders,
    const std::vector<LevelColliderData>* wallColliders)
{
    // 実物と予測で、初速と衝突対象を同じ状態から始める。
    position_ = position;
    velocity_ = throwVelocity;
    floorColliders_ = floorColliders;
    wallColliders_ = wallColliders;
    fuseTimer_ = 0;
    isLanded_ = false;
    isExploded_ = false;
    isExplosionConsumed_ = false;
    isDead_ = false;
}

void PlayerGrenade::StepMotion()
{
    // 接地後は位置も回転も固定し、その地点で爆発を待つ。
    if (isLanded_) { return; }

    const Vector3 previousPosition = position_;

    // 重力を加え、飛んでいる間だけ移動と回転を進める。
    StepGrenadeVertical(position_.y, velocity_.y);
    position_.x += velocity_.x;
    position_.z += velocity_.z;
    rotation_.x += angularVelocity_.x;
    rotation_.y += angularVelocity_.y;
    rotation_.z += angularVelocity_.z;

    // 飛行中に壁へ当たった場合は跳ね返す。
    ResolveWallCollision(previousPosition);

    float groundY = 0.0f;
    if (velocity_.y > 0.0f || !GetGroundHeight(position_.x, position_.z, groundY)) { return; }
    const float landingY = groundY + kColliderRadius;
    if (position_.y > landingY) { return; }

    // 予測と同じ最初の接地点で、移動と回転を止める。
    position_.y = landingY;
    velocity_ = {};
    angularVelocity_ = {};
    isLanded_ = true;
}

void PlayerGrenade::Update()
{
    if (!object_ || isDead_) {
        return;
    }

    StepMotion();

    if (isLanded_) {
        // 床へ接触してから約1秒経過したら爆発させる
        fuseTimer_++;

        // 爆発が近づくほど点滅を速くする。
        const int remainingFrames = fuseDuration_ - fuseTimer_;
        const int blinkInterval = (remainingFrames < 30) ? 3 : 8;

        if ((fuseTimer_ / blinkInterval) % 2 == 0) {
            object_->SetColor({ 1.0f, 0.15f, 0.05f, 1.0f });
        } else {
            object_->SetColor({ 1.0f, 1.0f, 1.0f, 1.0f });
        }

        if (fuseTimer_ >= fuseDuration_) {
            Explode();
            return;
        }
    }

    // 計算したTransformを描画へ反映する
    object_->SetRotate(rotation_);
    object_->SetTranslate(position_);
    object_->Update();
}

void PlayerGrenade::Draw()
{
    if (!object_ || isDead_) {
        return;
    }

    // 爆発するまではグレネード本体を描画する
    object_->Draw();
}

bool PlayerGrenade::ConsumeExplosion(Vector3& explosionPosition)
{
    // 爆発前、またはすでに通知済みなら渡さない
    if (!isExploded_ || isExplosionConsumed_) {
        return false;
    }

    // 爆発したワールド座標をPlayerへ一度だけ渡す
    explosionPosition = position_;
    isExplosionConsumed_ = true;
    return true;
}
bool PlayerGrenade::GetGroundHeight(float x, float z, float& groundY) const
{
    if (!floorColliders_) {
        return false;
    }

    bool foundGround = false;
    float highestGroundY = -FLT_MAX;

    for (const LevelColliderData& collider : *floorColliders_) {
        // BOX型の床だけを接地対象にする
        if (!collider.hasCollider || collider.type != "BOX") {
            continue;
        }

        const float halfX = collider.size.x * 0.5f;
        const float halfY = collider.size.y * 0.5f;
        const float halfZ = collider.size.z * 0.5f;

        // グレネードのXZ座標が床の範囲外なら無視する
        if (x < collider.center.x - halfX ||
            x > collider.center.x + halfX ||
            z < collider.center.z - halfZ ||
            z > collider.center.z + halfZ) {
            continue;
        }

        const float topY = collider.center.y + halfY;
        if (!foundGround || topY > highestGroundY) {
            highestGroundY = topY;
            foundGround = true;
        }
    }

    if (foundGround) {
        groundY = highestGroundY;
    }

    return foundGround;
}

void PlayerGrenade::ResolveWallCollision(const Vector3& previousPosition)
{
    if (!wallColliders_) {
        return;
    }

    for (const LevelColliderData& collider : *wallColliders_) {
        // BOX型の壁だけを反射対象にする
        if (!collider.hasCollider || collider.type != "BOX") {
            continue;
        }

        const float halfX = collider.size.x * 0.5f;
        const float halfY = collider.size.y * 0.5f;
        const float halfZ = collider.size.z * 0.5f;

        const float minX = collider.center.x - halfX - kColliderRadius;
        const float maxX = collider.center.x + halfX + kColliderRadius;
        const float minY = collider.center.y - halfY - kColliderRadius;
        const float maxY = collider.center.y + halfY + kColliderRadius;
        const float minZ = collider.center.z - halfZ - kColliderRadius;
        const float maxZ = collider.center.z + halfZ + kColliderRadius;

        // 拡張した壁の範囲に入っていなければ衝突していない
        if (position_.x < minX || position_.x > maxX ||
            position_.y < minY || position_.y > maxY ||
            position_.z < minZ || position_.z > maxZ) {
            continue;
        }

        // 前フレームの位置から侵入した面を決め、対応する速度を反射する
        if (previousPosition.x <= minX) {
            position_.x = minX;
            velocity_.x = -std::fabs(velocity_.x) * 0.45f;
        } else if (previousPosition.x >= maxX) {
            position_.x = maxX;
            velocity_.x = std::fabs(velocity_.x) * 0.45f;
        } else if (previousPosition.z <= minZ) {
            position_.z = minZ;
            velocity_.z = -std::fabs(velocity_.z) * 0.45f;
        } else if (previousPosition.z >= maxZ) {
            position_.z = maxZ;
            velocity_.z = std::fabs(velocity_.z) * 0.45f;
        } else if (previousPosition.y >= maxY) {
            position_.y = maxY;
            velocity_.y = std::fabs(velocity_.y) * 0.30f;
        } else {
            // 面を特定できない場合は前の位置へ戻して減速させる
            position_ = previousPosition;
            velocity_.x *= -0.35f;
            velocity_.z *= -0.35f;
        }
    }
}

void PlayerGrenade::Explode()
{
    if (isExploded_) {
        return;
    }

    // 爆発状態へ移行し、モデルを描画対象から外す
    isExploded_ = true;
    isDead_ = true;

    // 後でここから爆発エフェクト、ダメージ、カメラシェイクを呼び出す
}
