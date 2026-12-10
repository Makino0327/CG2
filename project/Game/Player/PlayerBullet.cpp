#include <cstdint>
#include "PlayerBullet.h"
#include "ShootingBloom.h"
#include "BulletAim.h"
#include "BulletFlight.h"

#include <algorithm>
#include <cmath>

#include "../Camera/Camera.h"
#include "../../Engine/Input/Input.h"
#include "../../Engine/Base/WinApp/WinApp.h"
#include "../../Engine/Particle/Particle.h"
namespace {
    // 弾本体は軌跡より小さくし、銃弾らしい真ちゅう色にする。
    const cg2Engine::Vector3 kBulletModelScale{ 0.045f, 0.045f, 0.12f };
    const cg2Engine::Vector4 kBulletModelColor{ 0.85f, 0.68f, 0.35f, 1.0f };
}

// 弾の軌跡に重ねる外光、炎、白い芯の太さと持続時間。
const std::int32_t kTrailGlowSpacing = 3;
const float kTrailGlowScale = 0.60f;
const float kTrailGlowLifetime = 0.06f;
const float kTrailMinGreen = 0.22f;
const float kTrailGreenGain = 0.40f;
const float kTrailMinBlue = 0.015f;
const float kTrailBlueGain = 0.065f;
const float kTrailFlameScale = 0.30f;
const float kTrailFlameOpacity = 0.32f;
const float kTrailFlameLifetime = 0.11f;
const float kTrailCoreScale = 0.10f;
const float kTrailCoreLifetime = 0.045f;
const float kTrailHeadScale = 0.38f;

const cg2Engine::Vector4 kTrailGlowColor{ 1.0f, 0.45f, 0.08f, 0.08f };
const cg2Engine::Vector4 kTrailCoreColor{ 1.0f, 0.95f, 0.72f, 0.32f };
const cg2Engine::Vector4 kTrailHeadColor{ 1.0f, 0.95f, 0.65f, 0.45f };


void PlayerBullet::PrepareResources(cg2Engine::Object3dCommon* object3dCommon) {
    if (object_ && resourceCommon_ == object3dCommon) { return; }
    // プールで再利用している間は、同じGPUリソースとモデルを使い続ける。
    object_ = std::make_unique<cg2Engine::Object3d>();
    object_->Initialize(object3dCommon);
    object_->SetModel("bullet/bullet.obj");
    resourceCommon_ = object3dCommon;
}

void PlayerBullet::Initialize(
    cg2Engine::Object3dCommon* object3dCommon,
    const cg2Engine::Vector3& position,
    const cg2Engine::Vector3& velocity,
    const std::vector<LevelColliderData>* wallColliders,
    cg2Engine::ParticleSystem* particleSystem,
    std::optional<float> flightHeight,
    size_t shotNumber) {
    // 初期位置を保存する
    position_ = previousPosition_ = movementEnd_ = launchPosition_ = position;
    wallHitTime_ = 1.0f;
    isDead_ = wallHitPending_ = effectsPending_ = false;
    lifeTime_ = kLifetimeFrames;
    sparkFrame_ = 0;
    shotNumber_ = shotNumber; // 前の発砲の番号や命中集計を引き継がない。

    // 初速度を保存する
    velocity_ = velocity;
    flightHeight_ = flightHeight;

    // Blender JSON の壁コライダー一覧を保存する
    wallColliders_ = wallColliders;

    // 全プレイヤー弾で共有する軌跡用パーティクルを保存する
    particleSystem_ = particleSystem;

    // 移動や判定のデータだけを戻し、準備済みの描画リソースは再利用する。
    PrepareResources(object3dCommon);

    // 弾本体は小さく細長い形にし、発射炎より目立たないようにする。
    object_->SetScale(kBulletModelScale);

    // 細長くしたZ軸を進行方向へ向け、銃口から下向きに撃つ場合も弾と軌跡をそろえる。
    float bulletAngle = std::atan2(velocity_.x, velocity_.z);
    const float horizontalSpeed = std::sqrt(velocity_.x*velocity_.x + velocity_.z*velocity_.z);
    const float bulletPitch = -std::atan2(velocity_.y, horizontalSpeed);
    object_->SetRotate({ bulletPitch, bulletAngle, 0.0f });

    // 弾本体の金属色を少し明るくし、細い発光の芯と合わせて見やすくする。
    object_->SetColor(kBulletModelColor);
    object_->SetLightingType(cg2Engine::LightingType::kHalfLambert);

    // 位置を設定する
    object_->SetTranslate(position_);
}

void PlayerBullet::Update(bool deferEffects) {
    if (!object_ || isDead_) { return; }

    // 移動前の位置を保存し、弾が通った区間全体を判定する。
    previousPosition_ = position_;
    AdvanceBulletFlight(position_, velocity_, flightHeight_);
    effectsPending_ = true;

    // 一覧の順序に関係なく、移動区間で最初に触れる壁を探す。
    movementEnd_ = position_;
    float nearestTime = 1.0f;
    const LevelColliderData* hitWall = nullptr;
    if (wallColliders_) {
        for (const LevelColliderData& collider : *wallColliders_) {
            if (!collider.hasCollider || collider.type != "BOX") { continue; }
            const cg2Engine::Vector3 minimum{
                collider.center.x-collider.size.x*0.5f,
                collider.center.y-collider.size.y*0.5f,
                collider.center.z-collider.size.z*0.5f };
            const cg2Engine::Vector3 maximum{
                collider.center.x+collider.size.x*0.5f,
                collider.center.y+collider.size.y*0.5f,
                collider.center.z+collider.size.z*0.5f };
            float hitTime = 0.0f;
            if (Collision::SweepSphereAabb(previousPosition_, position_, colliderRadius_,
                minimum, maximum, hitTime) && hitTime <= nearestTime) {
                nearestTime = hitTime;
                hitWall = &collider;
            }
        }
    }
    // 壁より向こう側の敵は判定せず、手前の敵への命中を先に調べられるようにする。
    wallHitTime_ = nearestTime;
    wallHitPending_ = hitWall != nullptr;
    if (hitWall) {
        position_ = cg2Engine::Lerp(previousPosition_, movementEnd_, wallHitTime_);
        // 火花は弾の中心座標からではなく、最初に当たった壁の面を基準に出す。
        const BoxCollider wall{ hitWall->center,
            { hitWall->size.x * 0.5f, hitWall->size.y * 0.5f, hitWall->size.z * 0.5f }, 0.0f };
        wallImpactSurface_ = Collision::GetBoxSurfaceContact(position_, wall,
            { -velocity_.x, -velocity_.y, -velocity_.z });
    }
    object_->SetTranslate(position_);
    object_->Update();
    if (!deferEffects) { FinishUpdate(); }
}

void PlayerBullet::FinishUpdate() {
    if (!effectsPending_) { return; }
    effectsPending_ = false;
    // 敵への命中で位置が短縮された場合も、軌跡をその位置までに収める。
    EmitTrail(previousPosition_, position_);
    if (!isDead_ && wallHitPending_) {
        EmitWallImpact();
        isDead_ = true;
    }
    // 最終フレームの当たり判定と軌跡を処理してから、寿命で消す。
    if (--lifeTime_ <= 0) { isDead_ = true; }
}

void PlayerBullet::EmitWallImpact() {
    if (!particleSystem_) { return; }
    // 壁の外へ火花を飛ばしながら、命中面に沿って左右と上へ散らす。
    const cg2Engine::Vector3& outward = wallImpactSurface_.normal;
    const auto [side, up] = wallImpactSurface_.GetTangents();
    // 壁に当たったときに表面から広げる火花と閃光。
    const float kWallSparkOffset = 0.22f;
    const std::int32_t kWallSparkCount = 10;
    const std::int32_t kWallSparkColumns = 5;
    const float kWallSparkColumnSpacing = 0.35f;
    const float kWallSparkUpSpeed = 0.8f;
    const float kWallSparkUpSpeedIncrement = 0.08f;
    const float kWallSparkOutwardSpeed = 2.5f;
    const float kWallSparkLifetime = 0.18f;
    const float kWallFlashOffset = 0.36f;
    const float kWallFlashLifetime = 0.08f;

    const cg2Engine::Vector3 kWallSparkSize{ 0.12f, 0.12f, 0.12f };
    const cg2Engine::Vector4 kWallSparkBright{ 1.0f, 0.75f, 0.20f, 0.90f };
    const cg2Engine::Vector4 kWallSparkWarm{ 1.0f, 0.30f, 0.04f, 0.80f };
    const cg2Engine::Vector3 kWallFlashSize{ 0.55f, 0.55f, 0.55f };
    const cg2Engine::Vector4 kWallFlashColor{ 1.0f, 0.90f, 0.50f, 0.85f };

    const cg2Engine::Vector3 sparkPosition = wallImpactSurface_.Offset(kWallSparkOffset);

    // 火花の色を黄色とオレンジで交互に変える。
    for (std::int32_t index = 0; index < kWallSparkCount; ++index) {
        const float sideOffset =
            (static_cast<float>(index % kWallSparkColumns) - (kWallSparkColumns - 1) * 0.5f) * kWallSparkColumnSpacing;
        const float upwardSpeed = kWallSparkUpSpeed + index * kWallSparkUpSpeedIncrement;

        particleSystem_->Emit(
            sparkPosition,
            kWallSparkSize,
            {
                outward.x * kWallSparkOutwardSpeed + side.x * sideOffset + up.x * upwardSpeed,
                outward.y * kWallSparkOutwardSpeed + up.y * upwardSpeed,
                outward.z * kWallSparkOutwardSpeed + side.z * sideOffset + up.z * upwardSpeed
            },
            index % 2 == 0
                ? kWallSparkBright
                : kWallSparkWarm,
            kWallSparkLifetime);
    }

    // 大きい閃光も、壁の面から離して見える位置に置く。
    particleSystem_->Emit(
        wallImpactSurface_.Offset(kWallFlashOffset),
        kWallFlashSize,
        { 0.0f, 0.0f, 0.0f },
        kWallFlashColor,
        kWallFlashLifetime);
}

void PlayerBullet::Draw() {
    if (!object_ || isDead_) {
        return;
    }

    // 前と同じく、弾の見た目は先端の発光粒子と軌跡で表現する。
}

void PlayerBullet::EmitTrail(const cg2Engine::Vector3& start, const cg2Engine::Vector3& end) {
    if (!particleSystem_ || !particleSystem_->IsSegmentVisible(start, end)) {
        return;
    }

    // 距離に応じて粒子数を決め、短い区間へ大量の粒子を出して枠を使い切らないようにする。
    // 白い芯は全ての点へ出し、最も速い散弾でも点の間隔を一定以下に保つ。
    // 前の発光軌跡の色と寿命を保ち、全ての粒子を80%の大きさにする。
    constexpr float kVisualScale = 0.80f;
    constexpr float kMaxPointSpacing = 0.06f * kVisualScale;
    const float dx = end.x-start.x;
    const float dy = end.y-start.y;
    const float dz = end.z-start.z;
    const float distance = std::sqrt(dx*dx+dy*dy+dz*dz);
    const std::int32_t divisionCount = (std::max)(1, static_cast<std::int32_t>(std::ceil(distance/kMaxPointSpacing)));

    for (std::int32_t index = 0; index < divisionCount; ++index) {
        // 区間の端ではなく各分割の中央へ置き、フレーム境界の粒子重複を防ぐ
        const float t =
            (static_cast<float>(index) + 0.5f) /
            static_cast<float>(divisionCount);

        cg2Engine::Vector3 trailPosition = {
            start.x + (end.x - start.x) * t,
            start.y + (end.y - start.y) * t,
            start.z + (end.z - start.z) * t
        };

        // 軌跡の周囲に大きく薄いオレンジ色の光を重ね、光のにじみを作る。
        // 3点に1回だけ出し、連射や散弾でも光が強くなりすぎないようにする。
        if (index % kTrailGlowSpacing == 0) {
            particleSystem_->Emit(
                trailPosition,
                { kTrailGlowScale * kVisualScale, kTrailGlowScale * kVisualScale, kTrailGlowScale * kVisualScale },
                { 0.0f, 0.0f, 0.0f },
                kTrailGlowColor,
                kTrailGlowLifetime, ShootingBloom::GetBulletTrailStrength());
        }

        // 後ろ側の赤橙色から先端側の黄色へ滑らかに変化させる
        const float trailGreen = kTrailMinGreen + kTrailGreenGain * t;
        const float trailBlue = kTrailMinBlue + kTrailBlueGain * t;

        // 粒子を少し大きくし、密に重ねて太めの一本線に見せる
        particleSystem_->Emit(
            trailPosition,
            { kTrailFlameScale * kVisualScale, kTrailFlameScale * kVisualScale, kTrailFlameScale * kVisualScale },
            { 0.0f, 0.0f, 0.0f },
            { 1.0f, trailGreen, trailBlue, kTrailFlameOpacity },
            kTrailFlameLifetime, ShootingBloom::GetBulletTrailStrength());

        // 細く短い白黄色の芯を重ね、周囲の薄い光との明るさの差を付ける。
        particleSystem_->Emit(
            trailPosition,
            { kTrailCoreScale * kVisualScale, kTrailCoreScale * kVisualScale, kTrailCoreScale * kVisualScale },
            { 0.0f, 0.0f, 0.0f },
            kTrailCoreColor,
            kTrailCoreLifetime, ShootingBloom::GetBulletTrailStrength());
    }

    // 軌跡の先端は白黄色へ寄せ、弾の現在位置が最も明るく見えるようにする。
    particleSystem_->Emit(
        end,
        { kTrailHeadScale * kVisualScale, kTrailHeadScale * kVisualScale, kTrailHeadScale * kVisualScale },
        { 0.0f, 0.0f, 0.0f },
        kTrailHeadColor,
        kTrailCoreLifetime, ShootingBloom::GetBulletTrailStrength());
}

void PlayerBullet::EmitSparks() {
    if (!particleSystem_) {
        return;
    }

    // 粒子数が増えすぎないよう2フレームごとに火花を出す
    sparkFrame_++;
    if ((sparkFrame_ % 2) != 0) {
        return;
    }

    cg2Engine::Vector3 direction = cg2Engine::Normalize(velocity_);
    cg2Engine::Vector3 sideDirection = { -direction.z, 0.0f, direction.x };

    // 発生方向が機械的に見えないよう左右の強さを交互に変える
    // 飛行中に出る大小の火花を発生位置と速度で調整する。
    const float kSparkWeakVariation = 0.65f;
    const float kBrightSparkSideOffset = 0.16f;
    const float kBrightSparkUpOffset = 0.04f;
    const float kWarmSparkSideOffset = 0.13f;
    const float kWarmSparkDownOffset = 0.03f;
    const float kBrightSparkSideSpeed = 2.8f;
    const float kBrightSparkRearSpeed = 0.8f;
    const float kBrightSparkUpSpeed = 0.8f;
    const float kWarmSparkSideSpeed = 2.2f;
    const float kWarmSparkDownSpeed = 0.35f;
    const std::int32_t kExtraSparkInterval = 4;
    const float kExtraSparkSideSpeed = 0.8f;
    const float kExtraSparkUpSpeed = 1.8f;

    float variation = ((sparkFrame_ / 2) % 2 == 0) ? 1.0f : kSparkWeakVariation;

    cg2Engine::Vector3 leftPosition = {
        position_.x + sideDirection.x * kBrightSparkSideOffset,
        position_.y + kBrightSparkUpOffset,
        position_.z + sideDirection.z * kBrightSparkSideOffset
    };
    cg2Engine::Vector3 rightPosition = {
        position_.x - sideDirection.x * kWarmSparkSideOffset,
        position_.y - kWarmSparkDownOffset,
        position_.z - sideDirection.z * kWarmSparkSideOffset
    };

    // 左側へ剥がれる金色の火花
    particleSystem_->Emit(
        leftPosition,
        { 0.11f, 0.11f, 0.11f },
        {
            sideDirection.x * kBrightSparkSideSpeed * variation - direction.x * kBrightSparkRearSpeed,
            kBrightSparkUpSpeed,
            sideDirection.z * kBrightSparkSideSpeed * variation - direction.z * kBrightSparkRearSpeed
        },
        { 1.0f, 0.72f, 0.18f, 0.85f },
        0.16f);

    // 右側へ剥がれる濃い橙色の火花
    particleSystem_->Emit(
        rightPosition,
        { 0.085f, 0.085f, 0.085f },
        {
            -sideDirection.x * kWarmSparkSideSpeed - direction.x * 1.0f,
            -kWarmSparkDownSpeed,
            -sideDirection.z * kWarmSparkSideSpeed - direction.z * 1.0f
        },
        { 1.0f, 0.38f, 0.06f, 0.78f },
        0.20f);

    // ときどき上方向へ小さな白黄色の火花を追加する
    if ((sparkFrame_ % kExtraSparkInterval) == 0) {
        particleSystem_->Emit(
            position_,
            { 0.07f, 0.07f, 0.07f },
            {
                sideDirection.x * kExtraSparkSideSpeed,
                kExtraSparkUpSpeed,
                sideDirection.z * kExtraSparkSideSpeed
            },
            { 1.0f, 0.9f, 0.45f, 0.9f },
            0.13f);
    }
}

SphereCollider PlayerBullet::GetCollider() const {
    // 現在位置と半径から球コライダーを返す
    return { position_, colliderRadius_ };
}

bool PlayerBullet::CheckHit(const LevelColliderData& target, float& hitTime) const {
    if (!target.hasCollider || target.type != "BOX") { return false; }
    const cg2Engine::Vector3 minimum{ target.center.x - target.size.x * 0.5f,
        target.center.y - target.size.y * 0.5f, target.center.z - target.size.z * 0.5f };
    const cg2Engine::Vector3 maximum{ target.center.x + target.size.x * 0.5f,
        target.center.y + target.size.y * 0.5f, target.center.z + target.size.z * 0.5f };
    return Collision::SweepSphereAabb(previousPosition_, movementEnd_, colliderRadius_,
        minimum, maximum, hitTime) && hitTime <= wallHitTime_;
}

bool PlayerBullet::CheckHit(const SphereCollider& target, float& hitTime) const {
    // 壁と同じフレーム時刻で判定し、壁より後の命中は除外する。
    return Collision::SweepSphere(previousPosition_, movementEnd_, colliderRadius_, target, hitTime)
        && hitTime <= wallHitTime_;
}

void PlayerBullet::OnHit(float hitTime) {
    // 移動途中の命中位置へ戻し、軌跡が敵を通り抜けないようにする。
    position_ = cg2Engine::Lerp(previousPosition_, movementEnd_, std::clamp(hitTime, 0.0f, wallHitTime_));
    if (object_) { object_->SetTranslate(position_); }
    isDead_ = true;
}

bool PlayerBullet::CheckHit(const BoxCollider& target, float& hitTime) const {
    // 止まっている箱は、移動前と移動後の中心を同じ位置として判定する。
    return CheckHit(target, target.center, hitTime);
}

bool PlayerBullet::CheckHit(const BoxCollider& target, const cg2Engine::Vector3& previousCenter, float& hitTime) const {
    // 弾と敵の移動を同じ時間軸で調べ、壁より手前での命中だけを採用する。
    return Collision::SweepMovingSphereBox(previousPosition_, movementEnd_, colliderRadius_,
        target, previousCenter, hitTime) && hitTime <= wallHitTime_;
}

cg2Engine::Vector3 PlayerBullet::CalcDirectionToMouseGround(
    const cg2Engine::Vector3& startPosition,
    cg2Engine::Camera* camera,
    cg2Engine::Input* input) {
    // マウスが指している地面の位置を求める
    cg2Engine::Vector3 targetPosition = GetMousePositionOnGround(camera, input);

    // 発射位置から目標位置への方向を求める
    cg2Engine::Vector3 direction = {
        targetPosition.x - startPosition.x,
        0.0f,
        targetPosition.z - startPosition.z
    };

    return cg2Engine::Normalize(direction);
}

cg2Engine::Vector3 PlayerBullet::CalcDirectionToMouseAtHeight(
    const cg2Engine::Vector3& startPosition,
    const cg2Engine::Vector3& playerPosition,
    cg2Engine::Camera* camera,
    cg2Engine::Input* input,
    float targetHeight) {
    if (!camera || !input) { return { 0.0f, 0.0f, 0.0f }; }

    // マウス位置を狙う高さへ投影し、床への投影による近距離のずれを防ぐ。
    const cg2Engine::Vector3 targetPosition = GetMousePositionOnPlane(camera, input, targetHeight);
    return CalculateBulletAimDirection(startPosition, playerPosition, targetPosition, targetHeight);
}

cg2Engine::Vector3 PlayerBullet::GetMousePositionOnGround(cg2Engine::Camera* camera, cg2Engine::Input* input) {
    // 移動方向やグレネードは、これまで通り床の位置を使う。
    return GetMousePositionOnPlane(camera, input, 0.0f);
}

bool PlayerBullet::GetMouseRay(cg2Engine::Camera* camera, cg2Engine::Input* input, cg2Engine::Vector3& start, cg2Engine::Vector3& end) {
    if (!camera || !input) { return false; }
    // マウス座標を取得する
    cg2Engine::Vector2 mousePosition = input->GetMousePosition();

    // 画面座標を -1 から 1 の範囲に変換する
    float ndcX = (mousePosition.x / static_cast<float>(cg2Engine::WinApp::kClientWidth)) * 2.0f - 1.0f;
    float ndcY = -((mousePosition.y / static_cast<float>(cg2Engine::WinApp::kClientHeight)) * 2.0f - 1.0f);

    // ビュープロジェクション行列の逆行列を求める
    cg2Engine::Matrix4x4 inverseViewProjection = cg2Engine::Inverse(camera->GetViewProjectionMatrix());

    cg2Engine::Vector4 nearPoint = { ndcX, ndcY, 0.0f, 1.0f };
    cg2Engine::Vector4 farPoint = { ndcX, ndcY, 1.0f, 1.0f };

    auto transformPoint = [](const cg2Engine::Vector4& point, const cg2Engine::Matrix4x4& matrix) -> cg2Engine::Vector3 {
        float w =
            point.x * matrix.m[0][3] +
            point.y * matrix.m[1][3] +
            point.z * matrix.m[2][3] +
            point.w * matrix.m[3][3];

        cg2Engine::Vector3 result{};
        result.x =
            (point.x * matrix.m[0][0] +
                point.y * matrix.m[1][0] +
                point.z * matrix.m[2][0] +
                point.w * matrix.m[3][0]) / w;

        result.y =
            (point.x * matrix.m[0][1] +
                point.y * matrix.m[1][1] +
                point.z * matrix.m[2][1] +
                point.w * matrix.m[3][1]) / w;

        result.z =
            (point.x * matrix.m[0][2] +
                point.y * matrix.m[1][2] +
                point.z * matrix.m[2][2] +
                point.w * matrix.m[3][2]) / w;

        return result;
    };

    // 画面上の点をワールド座標へ戻す
    start = transformPoint(nearPoint, inverseViewProjection);
    end = transformPoint(farPoint, inverseViewProjection);

    // 不正な投影座標を当たり判定へ渡さない。
    return std::isfinite(start.x) && std::isfinite(start.y) && std::isfinite(start.z)
        && std::isfinite(end.x) && std::isfinite(end.y) && std::isfinite(end.z);
}

cg2Engine::Vector3 PlayerBullet::GetMousePositionOnPlane(cg2Engine::Camera* camera, cg2Engine::Input* input, float height) {
    cg2Engine::Vector3 start{}, end{};
    if (!GetMouseRay(camera, input, start, end)) { return { 0, height, 0 }; }
    const cg2Engine::Vector3 delta{ end.x-start.x, end.y-start.y, end.z-start.z };
    // 指定した高さの平面へ、マウスから伸ばした線を交差させる。
    // 水平な区間では、飛行線を高さで割らず終点を求める。
    const float kHeightInterpolationEpsilon = 0.00001f;

    if (std::abs(delta.y) <= kHeightInterpolationEpsilon) { return { start.x, height, start.z }; }
    const float t = (height-start.y)/delta.y;
    return { start.x+delta.x*t, height, start.z+delta.z*t };
}
