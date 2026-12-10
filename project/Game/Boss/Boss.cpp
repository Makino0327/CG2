#include <cstdint>
#include <array>
#include <numbers>
#include "../Common/DeathFragmentMotion.h"
#include "../../Engine/Utils/FrameTiming.h"
#include "../Player/PlayerBullet.h"
#include "Boss.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <random>

#include "../../Engine/Graphics3D/Object3d/Object3d.h"
#include "../../Engine/Graphics3D/Object3d/Object3dCommon.h"
#include "../../Engine/Graphics3D/Model/ModelManager.h"
#include "../../Engine/Particle/Particle.h"
#include "../Camera/Camera.h"
#include "../../Scene/LevelLoader.h"

namespace {
    // 撃破時の膨張と震え、破片から出る血の軌跡。
    const float kDeathSwellAmount = 0.43f;
    const float kDeathTremorBase = 0.025f;
    const float kDeathTremorGain = 0.18f;
    const std::int32_t kFragmentBloodInterval = 3;
    const std::int32_t kFragmentSplashCount = 6;
    const float kFragmentSplashFloorOffset = 0.05f;
    const size_t kFallbackFragmentPoolCapacity = 128;
    const float kFragmentMinStretch = 0.6f;
    const float kFragmentMaxStretch = 1.35f;
    const float kFragmentBloodSizeScale = 0.35f;

    // ボスが近接攻撃や突進を選ぶ距離。
    const float kMeleeExtraReach = 4.0f;
    const float kChargeStartDistance = 14.0f;

    // 攻撃ごとの溜め時間、硬直、再突進までの待ち時間。単位はフレーム。
    const std::int32_t kSlamWindupFrames = 54;
    const std::int32_t kStompWindupFrames = 72;
    const std::int32_t kSlamRecoveryFrames = 60;
    const std::int32_t kStompRecoveryFrames = 84;
    const std::int32_t kChargeRecoveryFrames = 90;
    const std::int32_t kChargeCooldownFrames = 180;
    const std::int32_t kChargeRetryFrames = 60;
    const float kRecoveryPoseFrames = 24.0f;

    // 踏みつけの頻度と、通常攻撃の範囲。
    const std::int32_t kAttacksPerStomp = 3;
    const float kStompExtraRadius = 4.5f;
    const float kSlamExtraRadius = 0.5f;
    const float kSlamExtraForwardReach = 1.0f;
    // ボスの追跡姿勢、近接攻撃の予告と着地、突進の表示。
    const float kColliderScale = 1.1f;
    const float kDirectionEpsilon = 0.001f;
    const float kMaxYawStep = 0.035f;
    const float kChaseStepPhase = 0.09f;
    const float kChaseRoll = 0.045f;
    const float kChaseBounce = 0.12f;
    const float kChargeWindupLean = 0.2f;
    const float kChargeRunLean = 0.3f;
    const float kChargeStepPhase = 0.55f;
    const float kChargeBounce = 0.2f;
    const float kStompWindupLean = 0.12f;
    const float kSlamWindupLean = 0.35f;
    const float kStompWindupRise = 0.9f;
    const float kSlamWindupRise = 0.3f;
    const float kWindupGreenReduction = 0.7f;
    const float kWindupBlueReduction = 0.8f;
    const float kStompImpactLean = 0.12f;
    const float kSlamImpactLean = 0.45f;
    const float kImpactScaleY = 0.8f;
    const float kRecoverySquashAmount = 0.2f;
    const float kAttackWarningFloorOffset = 0.1f;
    const float kChargeWarningFloorOffset = 0.07f;
    const float kAttackVerticalReach = 3.0f;

    // 溜めと被弾で使う赤い点滅色。
    const cg2Engine::Vector4 kBossAlertColor{ 1.0f, 0.25f, 0.15f, 1.0f };


    // 大きさの違う破片を混ぜ、大きな塊から細かい肉片まで飛び散らせる。
    struct FragmentTier {
        std::int32_t count;
        float minScale;   // ボスの大きさに対する比率
        float maxScale;
        float speedScale; // 小さいほど勢いよく遠くへ飛ぶ
        float bloodSize;  // 飛行中に垂らす血の粒の大きさ。0なら出さない
    };
    constexpr FragmentTier kFragmentTiers[] = {
        { 5, 0.15f, 0.24f, 0.75f, 0.55f },  // 大きな塊
        { 14, 0.08f, 0.14f, 1.0f, 0.35f },  // 中くらいの破片
        { 26, 0.025f, 0.07f, 1.35f, 0.0f }, // 細かい肉片
    };
}

Boss::~Boss() = default;

void Boss::Initialize(
    cg2Engine::Object3dCommon* object3dCommon,
    cg2Engine::Camera* camera,
    const cg2Engine::Vector3& position,
    const cg2Engine::Vector3& rotation,
    const cg2Engine::Vector3& scale) {
    // Blenderから受け取ったTransformをボス側に保存する
    position_ = position;
    rotation_ = rotation;
    baseScale_ = scale;
    object3dCommon_ = object3dCommon;
    camera_ = camera;

    // ボスの大きさに合わせて、ざっくり当たり判定半径を広げる
    float maxScale = baseScale_.x;
    if (baseScale_.y > maxScale) {
        maxScale = baseScale_.y;
    }
    if (baseScale_.z > maxScale) {
        maxScale = baseScale_.z;
    }
    colliderRadius_ = maxScale * kColliderScale;

    // 再生成時にHPと撃破状態を初期化する
    hp_ = maxHp_;
    isDead_ = false;
    isReadyToRemove_ = false;
    deathTimer_ = 0;
    deathFragments_.clear();

    // レベル再読み込み時に攻撃途中の状態を持ち越さない
    action_ = Action::kChase;
    actionTimer_ = 0;
    hitStagger_ = {};
    attackCount_ = 0;
    stompAttack_ = false;
    impactThisFrame_ = false;
    attackCenter_ = position_;
    attackRadius_ = 0.0f;
    walkPhase_ = 0.0f;
    charge_.Reset();
    chargeCooldown_ = 0;
    chargeRecovery_ = false;

    // ボス専用の3Dオブジェクトを作る
    object_ = std::make_unique<cg2Engine::Object3d>();
    object_->Initialize(object3dCommon);
    object_->SetCamera(camera);

    // 巨大ゾンビのモデルを使用する
    object_->SetModel("boss/boss.obj");
    object_->SetTranslate(position_);
    object_->SetRotate(rotation_);
    object_->SetScale(baseScale_);
    object_->Update();

    // 赤い帯と矢印を、床の少し上へ表示する専用モデル。
    chargeWarning_ = std::make_unique<cg2Engine::Object3d>();
    chargeWarning_->Initialize(object3dCommon);
    chargeWarning_->SetCamera(camera);
    chargeWarning_->SetModel("boss/charge_warning.obj");
}

// ボスの各行動も内部クラスに閉じ、描画姿勢だけを共通処理へ返す。
class Boss::ActionBehavior {
public:
    virtual ~ActionBehavior() = default;
    virtual void Update(Boss& boss, const cg2Engine::Vector3& targetPosition, DrawPose& pose) const = 0;
};

class Boss::ChaseBehavior final : public Boss::ActionBehavior {
public:
    // 行動の計算結果を姿勢へ反映し、モデルの更新は共通側で一度だけ行う。
    void Update(Boss& boss, const cg2Engine::Vector3& targetPosition, DrawPose& pose) const override {
        const float dx = targetPosition.x - boss.position_.x;
        const float dz = targetPosition.z - boss.position_.z;
        const float distance = std::sqrt(dx * dx + dz * dz);
        if (distance > kDirectionEpsilon) {
            // 向きを少しずつ変え、巨体の重さを表現する
            const float yawDifference = std::remainder(
                std::atan2(dx, dz) - boss.rotation_.y, (2.0f * std::numbers::pi_v<float>));
            boss.rotation_.y += std::clamp(yawDifference, -kMaxYawStep, kMaxYawStep);
        }
        if (distance <= boss.colliderRadius_ + kMeleeExtraReach) {
            boss.BeginAttack(targetPosition);
        } else if (distance >= kChargeStartDistance && boss.chargeCooldown_ == 0 && boss.BeginCharge(targetPosition)) {
            // 遠い相手には、追跡の代わりに1秒の予告付き突進を選ぶ。
        } else {
            boss.MoveTowards(targetPosition);
            boss.walkPhase_ += kChaseStepPhase;
        }
        pose.position = boss.position_;
        pose.rotation = boss.rotation_;
        pose.rotation.z += std::sin(boss.walkPhase_) * kChaseRoll;
        pose.position.y += std::abs(std::sin(boss.walkPhase_)) * kChaseBounce;
    }
};

class Boss::ChargeBehavior final : public Boss::ActionBehavior {
public:
    // 行動の計算結果を姿勢へ反映し、モデルの更新は共通側で一度だけ行う。
    void Update(Boss& boss, const cg2Engine::Vector3&, DrawPose& pose) const override {
        const bool windingUp = boss.charge_.IsWindingUp();
        boss.charge_.Update();
        boss.position_ = boss.charge_.GetPosition();
        pose.position = boss.position_;
        pose.rotation = boss.rotation_;
        // 溜めでは身を引き、走り出したら前傾して勢いを見せる。
        pose.rotation.x += windingUp ? -kChargeWindupLean * boss.charge_.GetWindupProgress() : kChargeRunLean;
        if (windingUp) {
            boss.object_->SetColor(kBossAlertColor);
        } else {
            boss.walkPhase_ += kChargeStepPhase;
            pose.position.y += std::abs(std::sin(boss.walkPhase_)) * kChargeBounce;
        }
        if (boss.charge_.IsFinished()) {
            boss.action_ = Action::kRecovery;
            boss.actionTimer_ = 0;
            boss.chargeRecovery_ = true;
            boss.chargeCooldown_ = kChargeCooldownFrames;
        }
    }
};

class Boss::WindupBehavior final : public Boss::ActionBehavior {
public:
    // 行動の計算結果を姿勢へ反映し、モデルの更新は共通側で一度だけ行う。
    void Update(Boss& boss, const cg2Engine::Vector3&, DrawPose& pose) const override {
        // 叩きつけは0.9秒、踏みつけは1.2秒溜めてから攻撃する。
        const std::int32_t windupFrames = boss.stompAttack_ ? kStompWindupFrames : kSlamWindupFrames;
        const float progress = static_cast<float>(++boss.actionTimer_) /
            static_cast<float>(windupFrames);
        pose.rotation.x -= progress * (boss.stompAttack_ ? kStompWindupLean : kSlamWindupLean);
        pose.position.y += progress * (boss.stompAttack_ ? kStompWindupRise : kSlamWindupRise);
        boss.object_->SetColor({ 1.0f, 1.0f - progress * kWindupGreenReduction, 1.0f - progress * kWindupBlueReduction, 1.0f });
        if (boss.actionTimer_ >= windupFrames) {
            // 溜め終わりに一度だけ範囲攻撃を発生させる
            boss.impactThisFrame_ = true;
            boss.action_ = Action::kRecovery;
            boss.actionTimer_ = 0;
            pose.position = boss.position_;
            pose.rotation = boss.rotation_;
            pose.rotation.x += boss.stompAttack_ ? kStompImpactLean : kSlamImpactLean;
            pose.scale.y *= kImpactScaleY;
            boss.object_->SetColor({ 1.0f, 1.0f, 1.0f, 1.0f });
        }
    }
};

class Boss::RecoveryBehavior final : public Boss::ActionBehavior {
public:
    // 行動の計算結果を姿勢へ反映し、モデルの更新は共通側で一度だけ行う。
    void Update(Boss& boss, const cg2Engine::Vector3&, DrawPose& pose) const override {
        // 攻撃後の隙を短くし、叩きつけは1秒、踏みつけは1.4秒で次の行動へ戻る。
        const std::int32_t recoveryFrames = boss.chargeRecovery_ ? kChargeRecoveryFrames
            : (boss.stompAttack_ ? kStompRecoveryFrames : kSlamRecoveryFrames);
        const float recovery = 1.0f - std::clamp(
            static_cast<float>(++boss.actionTimer_) / kRecoveryPoseFrames, 0.0f, 1.0f);
        pose.rotation.x += recovery * (boss.stompAttack_ ? kStompImpactLean : kSlamImpactLean);
        pose.scale.y *= 1.0f - recovery * kRecoverySquashAmount;
        if (boss.actionTimer_ >= recoveryFrames) {
            boss.action_ = Action::kChase;
            boss.actionTimer_ = 0;
            boss.chargeRecovery_ = false;
            boss.charge_.Reset();
        }
    }
};

const Boss::ActionBehavior& Boss::SelectActionBehavior() const {
    static const ChaseBehavior sChase;
    static const WindupBehavior sWindup;
    static const ChargeBehavior sCharge;
    static const RecoveryBehavior sRecovery;
    // enumは状態の識別にだけ使い、振る舞いの実行は仮想関数に任せる。
    const std::array<const ActionBehavior*,4> actions{&sChase,&sWindup,&sCharge,&sRecovery};
    return *actions.at(static_cast<size_t>(action_));
}

void Boss::Update(const cg2Engine::Vector3& targetPosition, bool canAttack) {
    charge_.BeginFrame();
    // 攻撃判定は着地した瞬間だけ発生させ、連続ダメージを防ぐ
    impactThisFrame_ = false;
    if (!object_) {
        return;
    }

    if (isDead_) {
        UpdateDeathEffect();
    } else {
        const bool staggering = hitStagger_.Update();
        if (!staggering && chargeCooldown_ > 0) { --chargeCooldown_; }
        // 描画だけを揺らし、当たり判定の中心は地上の移動位置に保つ
        DrawPose pose{position_,rotation_,baseScale_};
        object_->SetColor({ 1.0f, 1.0f, 1.0f, 1.0f });

        if (!canAttack) {
            // プレイヤー死亡後は追跡と攻撃を中止する
            action_ = Action::kChase;
            actionTimer_ = 0;
            charge_.Reset();
            chargeRecovery_ = false;
        } else if (staggering) {
            // 攻撃や移動の時計を止め、身をかがめた高さや前傾を保ったまま攻撃元を向く。
            pose = { object_->GetTranslate(), object_->GetRotate(), object_->GetScale() };
            pose.rotation.y = hitStagger_.GetFacingYaw(position_, rotation_.y);
            // 追跡中と攻撃後は向きを更新する。予告済みの攻撃方向は再開時に使う。
            if (action_ == Action::kChase || action_ == Action::kRecovery) { rotation_.y = pose.rotation.y; }
            object_->SetColor(kBossAlertColor);
        } else {
            SelectActionBehavior().Update(*this, targetPosition, pose);
        }

        // 行動と攻撃姿勢をモデルへ反映する
        object_->SetTranslate(pose.position);
        object_->SetRotate(pose.rotation);
        object_->SetScale(pose.scale);
        object_->Update();
    }
}

void Boss::UpdateRenderOnly() {
    // デバッグカメラ中は攻撃も撃破演出も進めない
    if (object_) {
        object_->Update();
    }
    for (auto& fragment : deathFragments_) { fragment.object->UpdateTransform(); }
}

void Boss::UpdateDeathEffect() {
    if (isReadyToRemove_) { return; }
    ++deathTimer_;
    if (deathTimer_ < kDeathBurstFrame) {
        // 徐々に膨らみ、爆発が近づくほど揺れを強める。足元は床の高さに残す。
        const float progress = static_cast<float>(deathTimer_) / kDeathBurstFrame;
        const float swell = 1.0f + kDeathSwellAmount * progress * progress;
        const float tremor = (kDeathTremorBase + kDeathTremorGain * progress * progress) * colliderRadius_;
        const float phase = static_cast<float>(deathTimer_);
        object_->SetScale({ baseScale_.x * swell, baseScale_.y * swell, baseScale_.z * swell });
        object_->SetTranslate({ position_.x + std::sin(phase * 1.9f) * tremor,
            position_.y + baseScale_.y * (swell - 1.0f), position_.z + std::sin(phase * 2.7f) * tremor });
        object_->SetRotate({ rotation_.x + std::sin(phase * 1.5f) * 0.09f * progress,
            rotation_.y, rotation_.z + std::cos(phase * 2.3f) * 0.12f * progress });
        object_->SetColor({ 1.0f, 1.0f - 0.74f * progress, 1.0f - 0.90f * progress, 1.0f });
        object_->Update();
        return;
    }

    if (deathTimer_ == kDeathBurstFrame) { SpawnDeathFragments(); }

    // 通常の敵と同じく、重力で落として床で数回跳ね、時間が来たら縮めて消す。
    constexpr float kDeltaTime = cg2Engine::frameTiming::kSecondsPerFrame;
    constexpr float kGravity = 12.0f;
    const std::int32_t fragmentFrame = deathTimer_ - kDeathBurstFrame;
    float shrinkRatio = 1.0f;
    if (fragmentFrame > kFragmentShrinkStartFrames) {
        shrinkRatio = 1.0f - static_cast<float>(fragmentFrame - kFragmentShrinkStartFrames) /
            static_cast<float>(kFragmentLifeFrames - kFragmentShrinkStartFrames);
        shrinkRatio = (std::max)(shrinkRatio, 0.0f);
    }
    for (auto& fragment : deathFragments_) {
        if (!fragment.landed) {
            const float previousHeight = fragment.position.y;
            fragment.velocity.y -= kGravity * kDeltaTime;
            fragment.position.x += fragment.velocity.x * kDeltaTime;
            fragment.position.y += fragment.velocity.y * kDeltaTime;
            fragment.position.z += fragment.velocity.z * kDeltaTime;
            fragment.rotation.x += fragment.spin.x * kDeltaTime;
            fragment.rotation.y += fragment.spin.y * kDeltaTime;
            fragment.rotation.z += fragment.spin.z * kDeltaTime;
            // 大きめの破片は、飛んでいる間に血の筋を引く。
            if (!fragment.hasSplashed && --fragment.trailTimer <= 0) {
                fragment.trailTimer = kFragmentBloodInterval;
                EmitFragmentBlood(fragment.position, fragment.bloodSize, 1, false);
            }
            // OBJは中心から上下1の箱なので、Yの拡大率が床から中心までの高さになる。
            float floorY = 0.0f;
            if (FindFragmentFloor(fragment.position, previousHeight, floorY) &&
                fragment.position.y <= floorY + fragment.scale.y) {
                fragment.position.y = floorY + fragment.scale.y;
                if (!fragment.hasSplashed) {
                    // 最初に床へ叩きつけられた瞬間だけ、足元へ血を跳ねさせる。
                    fragment.hasSplashed = true;
                    EmitFragmentBlood({ fragment.position.x, floorY + kFragmentSplashFloorOffset, fragment.position.z },
                        fragment.bloodSize, kFragmentSplashCount, true);
                }
                if (fragment.velocity.y < -deathFragmentMotion::kMinimumBounceSpeed) {
                    // 落下の勢いが残っている間は小さく跳ね返す
                    fragment.velocity.y *= -deathFragmentMotion::kBounceRestitution;
                    fragment.velocity.x *= deathFragmentMotion::kFloorFriction;
                    fragment.velocity.z *= deathFragmentMotion::kFloorFriction;
                } else {
                    fragment.velocity = {};
                    fragment.spin = {};
                    fragment.landed = true;
                }
            }
        }
        // 床との判定に使う大きさは変えず、描画だけを縮める。
        fragment.object->SetScale({ fragment.scale.x * shrinkRatio,
            fragment.scale.y * shrinkRatio, fragment.scale.z * shrinkRatio });
        fragment.object->SetTranslate(fragment.position);
        fragment.object->SetRotate(fragment.rotation);
        fragment.object->Update();
    }
    isReadyToRemove_ = deathTimer_ >= kDeathDuration;
    if (isReadyToRemove_) { deathFragments_.clear(); } // 消えた破片は共有プールへ返す。
}

void Boss::SpawnDeathFragments() {
    deathFragments_.clear();
    if (!fragmentPool_) { fragmentPool_ = std::make_shared<cg2Engine::ObjectPool<cg2Engine::Object3d>>(kFallbackFragmentPoolCapacity); }
    // 通常の敵と同じく、本体のOBJを小さくした破片を中心付近からランダムに飛ばす。
    // ボスは体が大きいので、出現範囲・飛ぶ速さ・破片の大きさを体格に合わせて広げる。
    const cg2Engine::Vector3 center = object_->GetTranslate();
    const cg2Engine::Vector3 bodyScale = object_->GetScale();
    const float bodySize = (std::max)({ std::abs(bodyScale.x), std::abs(bodyScale.y), std::abs(bodyScale.z), 1.0f });
    const float speedScale = std::sqrt(bodySize);
    static std::mt19937 sRandomEngine{ std::random_device{}() };
    std::uniform_real_distribution<float> unit(0.0f, 1.0f);
    std::uniform_real_distribution<float> offsetDistribution(-deathFragmentMotion::kSpawnOffset, deathFragmentMotion::kSpawnOffset);
    std::uniform_real_distribution<float> sideVelocityDistribution(-deathFragmentMotion::kMaxSideSpeed, deathFragmentMotion::kMaxSideSpeed);
    std::uniform_real_distribution<float> upVelocityDistribution(deathFragmentMotion::kMinUpSpeed, deathFragmentMotion::kMaxUpSpeed);
    std::uniform_real_distribution<float> rotationDistribution(-deathFragmentMotion::kMaxInitialRotation, deathFragmentMotion::kMaxInitialRotation);
    std::uniform_real_distribution<float> angularDistribution(-deathFragmentMotion::kMaxAngularSpeed, deathFragmentMotion::kMaxAngularSpeed);
    std::uniform_real_distribution<float> stretchDistribution(kFragmentMinStretch, kFragmentMaxStretch);
    // 破片の予約数を各段階の設定から求める。
    size_t fragmentCount = 0;
    for (const auto& tier : kFragmentTiers) { fragmentCount += tier.count; }
    deathFragments_.reserve(fragmentCount);
    for (const FragmentTier& tier : kFragmentTiers) {
        std::uniform_real_distribution<float> scaleDistribution(tier.minScale, tier.maxScale);
        for (std::int32_t index = 0; index < tier.count; ++index) {
            // 通常敵の死亡演出が返した描画枠も、ボス用に設定し直して利用する。
            auto object = fragmentPool_->Acquire([this](cg2Engine::Object3d& value) { value.Initialize(object3dCommon_); });
            if (!object) { continue; }
            auto& fragment = deathFragments_.emplace_back();
            fragment.object = std::move(object);
            fragment.position = {
                center.x + offsetDistribution(sRandomEngine) * bodyScale.x,
                center.y + offsetDistribution(sRandomEngine) * bodyScale.y,
                center.z + offsetDistribution(sRandomEngine) * bodyScale.z,
            };
            const float speed = speedScale * tier.speedScale;
            fragment.velocity = {
                sideVelocityDistribution(sRandomEngine) * speed,
                upVelocityDistribution(sRandomEngine) * speed,
                sideVelocityDistribution(sRandomEngine) * speed,
            };
            fragment.rotation = {
                rotationDistribution(sRandomEngine),
                rotationDistribution(sRandomEngine),
                rotationDistribution(sRandomEngine),
            };
            // 小さい欠片ほど速く回し、大きな塊には重さを残す。
            fragment.spin = {
                angularDistribution(sRandomEngine) * tier.speedScale,
                angularDistribution(sRandomEngine) * tier.speedScale,
                angularDistribution(sRandomEngine) * tier.speedScale,
            };
            // 軸ごとに伸び縮みさせ、同じOBJでも形の違う肉片に見せる。
            const float fragmentScale = scaleDistribution(sRandomEngine);
            fragment.scale = {
                fragmentScale * stretchDistribution(sRandomEngine) * bodyScale.x,
                fragmentScale * stretchDistribution(sRandomEngine) * deathFragmentMotion::kVerticalScale * bodyScale.y,
                fragmentScale * stretchDistribution(sRandomEngine) * bodyScale.z,
            };
            fragment.bloodSize = tier.bloodSize * bodySize * kFragmentBloodSizeScale;
            fragment.trailTimer = static_cast<std::int32_t>(unit(sRandomEngine) * kFragmentBloodInterval);
            fragment.object->SetCamera(camera_);
            fragment.object->SetModel("boss/boss.obj");
            fragment.object->SetLightingType(cg2Engine::LightingType::kHalfLambert);
            // 血に濡れた肉片を混ぜ、暗い赤みの差で破片の見分けをつける。
            const float wet = unit(sRandomEngine);
            fragment.object->SetColor({ 1.0f - 0.25f * wet, 1.0f - 0.65f * wet, 1.0f - 0.68f * wet, 1.0f });
            fragment.object->SetScale(fragment.scale);
            fragment.object->SetRotate(fragment.rotation);
            fragment.object->SetTranslate(fragment.position);
            fragment.object->Update();
        }
    }
}

void Boss::EmitFragmentBlood(const cg2Engine::Vector3& position, float size, std::int32_t count, bool splash) {
    if (!bloodParticleSystem_ || size <= 0.0f) { return; }
    static std::mt19937 sRandomEngine{ std::random_device{}() };
    std::uniform_real_distribution<float> unit(0.0f, 1.0f);
    std::uniform_real_distribution<float> side(-1.0f, 1.0f);
    for (std::int32_t index = 0; index < count; ++index) {
        // 粒ごとに大きさを変え、細かい飛沫と大きなしずくを混ぜる。
        const float dropSize = size * (0.4f + 0.9f * unit(sRandomEngine));
        const cg2Engine::Vector3 velocity = splash
            ? cg2Engine::Vector3{ side(sRandomEngine) * 3.2f, 0.6f + 1.8f * unit(sRandomEngine), side(sRandomEngine) * 3.2f }
            : cg2Engine::Vector3{ side(sRandomEngine) * 0.5f, -0.3f - 0.8f * unit(sRandomEngine), side(sRandomEngine) * 0.5f };
        const cg2Engine::Vector4 color = (index % 2 == 0)
            ? cg2Engine::Vector4{ 0.55f, 0.01f, 0.005f, 0.75f }
            : cg2Engine::Vector4{ 0.32f, 0.004f, 0.003f, 0.82f };
        bloodParticleSystem_->Emit(position, { dropSize, dropSize, dropSize }, velocity, color,
            (splash ? 0.5f : 0.35f) + 0.4f * unit(sRandomEngine));
    }
}

bool Boss::FindFragmentFloor(const cg2Engine::Vector3& position, float previousHeight, float& floorY) const {
    if (!floorColliders_) { return false; }
    // 破片の足元にある床のうち、前フレームの中心より低い最上面を選ぶ。
    floorY = std::numeric_limits<float>::lowest();
    for (const auto& floor : *floorColliders_) {
        if (!floor.hasCollider || floor.type != "BOX" ||
            std::abs(position.x - floor.center.x) > floor.size.x * 0.5f ||
            std::abs(position.z - floor.center.z) > floor.size.z * 0.5f) { continue; }
        const float top = floor.center.y + floor.size.y * 0.5f;
        // 破片を受け止める床の高さに設ける余白。
        const float kFragmentFloorTolerance = 0.05f;

        if (top <= previousHeight + kFragmentFloorTolerance) { floorY = (std::max)(floorY, top); }
    }
    return floorY != std::numeric_limits<float>::lowest();
}

void Boss::MoveTowards(const cg2Engine::Vector3& targetPosition) {
    const float dx = targetPosition.x - position_.x;
    const float dz = targetPosition.z - position_.z;
    const float distance = std::sqrt(dx * dx + dz * dz);
    if (distance <= kDirectionEpsilon) {
        return;
    }

    // 球の半径を考慮して壁を広げ、ボスの中心が入らないようにする
    const auto canMove = [this](const cg2Engine::Vector3& next) {
        if (!wallColliders_) {
            return true;
        }
        for (const LevelColliderData& wall : *wallColliders_) {
            if (!wall.hasCollider || wall.type != "BOX") {
                continue;
            }
            if (std::abs(next.y - wall.center.y) < wall.size.y * 0.5f + colliderRadius_ &&
                std::abs(next.x - wall.center.x) < wall.size.x * 0.5f + colliderRadius_ &&
                std::abs(next.z - wall.center.z) < wall.size.z * 0.5f + colliderRadius_) {
                return false;
            }
        }
        return true;
    };

    // XとZを別々に判定して、斜めに壁へ接触しても滑るように移動する
    const float step = (std::min)(distance, moveSpeed_);
    cg2Engine::Vector3 next = position_;
    next.x += dx / distance * step;
    if (canMove(next)) {
        position_ = next;
    }
    next = position_;
    next.z += dz / distance * step;
    if (canMove(next)) {
        position_ = next;
    }
}

void Boss::BeginAttack(const cg2Engine::Vector3& targetPosition) {
    chargeRecovery_ = false;
    charge_.Reset();
    action_ = Action::kWindup;
    actionTimer_ = 0;
    stompAttack_ = (++attackCount_ % kAttacksPerStomp == 0);

    // 攻撃開始時に向きと攻撃地点を固定する。溜め中はプレイヤーを追尾しない
    const float dx = targetPosition.x - position_.x;
    const float dz = targetPosition.z - position_.z;
    // 目標とほぼ同じ座標で向きが急に変わるのを防ぐ。
    const float kMinAttackDirectionSquared = 0.000001f;

    if (dx * dx + dz * dz > kMinAttackDirectionSquared) {
        rotation_.y = std::atan2(dx, dz);
    }
    attackCenter_ = position_;
    // モデルの足元に予告円を置く。現在のボスステージは平らな床を使用する
    attackCenter_.y -= std::abs(baseScale_.y) - kAttackWarningFloorOffset;
    attackRadius_ = colliderRadius_ + (stompAttack_ ? kStompExtraRadius : kSlamExtraRadius);
    if (!stompAttack_) {
        // 両腕の叩きつけはボスの前方に着地する
        const float reach = colliderRadius_ + kSlamExtraForwardReach;
        attackCenter_.x += std::sin(rotation_.y) * reach;
        attackCenter_.z += std::cos(rotation_.y) * reach;
    }
}

bool Boss::BeginCharge(const cg2Engine::Vector3& targetPosition) {
    // 壁で進めない場合は通常の追跡へ戻し、次の再判定まで少し間を空ける。
    chargeCooldown_ = kChargeRetryFrames;
    if (!charge_.Begin(position_, targetPosition, colliderRadius_, wallColliders_)) { return false; }
    action_ = Action::kCharge;
    actionTimer_ = 0;
    stompAttack_ = false;
    chargeRecovery_ = false;
    rotation_.y = std::atan2(charge_.GetDirection().x, charge_.GetDirection().z);
    return true;
}

void Boss::DrawAttackWarning() {
    if (isDead_ || action_ != Action::kCharge || !charge_.IsWindingUp() || !chargeWarning_) { return; }
    const cg2Engine::Vector3& direction = charge_.GetDirection();
    const cg2Engine::Vector3& start = charge_.GetStart();
    const cg2Engine::Vector3& end = charge_.GetEnd();
    const float length = std::hypot(end.x - start.x, end.z - start.z);
    // 本体の半径を含む通過範囲を示し、予告の外へ横に避けられるようにする。
    chargeWarning_->SetTranslate({ start.x - direction.x * colliderRadius_,
        position_.y - std::abs(baseScale_.y) + kChargeWarningFloorOffset, start.z - direction.z * colliderRadius_ });
    chargeWarning_->SetRotate({ 0.0f, rotation_.y, 0.0f });
    chargeWarning_->SetScale({ colliderRadius_, 1.0f, length + colliderRadius_ * 2.0f });
    chargeWarning_->SetColor({ 1.0f, 0.08f, 0.02f, 0.25f + charge_.GetWindupProgress() * 0.2f });
    chargeWarning_->UpdateTransform();
    chargeWarning_->Draw();
}

bool Boss::IsAttackHit(const SphereCollider& target) {
    if (isDead_) { return false; }
    // 終点へ到着したフレームも含め、突進した移動区間で命中を判定する。
    if (action_ == Action::kCharge || chargeRecovery_) { return charge_.TryHit(target); }
    if (!IsImpactFrame()) {
        return false;
    }

    // 予告円と同じXZ範囲を使い、高さが大きく離れた相手には当てない
    const float dx = target.center.x - attackCenter_.x;
    const float dz = target.center.z - attackCenter_.z;
    const float radius = attackRadius_ + target.radius;
    return dx * dx + dz * dz <= radius * radius &&
        std::abs(target.center.y - attackCenter_.y) <= kAttackVerticalReach + target.radius;
}

void Boss::Draw() {
    if (deathTimer_ >= kDeathBurstFrame) {
        for (auto& fragment : deathFragments_) { fragment.object->Draw(); }
        return;
    }
    if (!object_) {
        return;
    }

    // ボス本体を描画する
    object_->Draw();
}

SphereCollider Boss::GetCollider() const {
    // 現在位置と半径からボス用の球コライダーを作る
    return { position_, colliderRadius_ };
}

void Boss::OnHit() {
    if (isDead_) {
        return;
    }

    // 弾が当たるたびにHPを1減らす
    hp_--;

    // 被弾した瞬間だけ赤く光らせる
    if (object_) {
        object_->SetColor(kBossAlertColor);
    }

    if (hp_ <= 0) {
        // HPを0で止めて、撃破演出へ入る
        hp_ = 0;
        isDead_ = true;
        deathTimer_ = 0;
        // 撃破と着地が同じフレームなら、ボスの攻撃を取り消す
        impactThisFrame_ = false;
    }
}

// ボスは球の判定を使い、通常の敵の箱判定とは独立して実装する。
bool Boss::CheckBulletHit(const PlayerBullet& bullet, float& hitTime) const {
    return bullet.CheckHit(GetCollider(), hitTime);
}

BulletHitFeedback Boss::ApplyBulletHit(const PlayerBullet& bullet, float) {
    OnHit();
    if (!IsDead()) {
        // ボスのひるみは短くし、ライフルの連射の間にも行動を進められるようにする。
        constexpr std::int32_t kStaggerFrames = 5;
        hitStagger_.Start(bullet.GetLaunchPosition(), kStaggerFrames);
    }
    // 撃破時だけ注視位置を通知し、カメラの具体的な操作はシーンへ任せる。
    return { IsDead() ? std::optional<cg2Engine::Vector3>(GetCollider().center) : std::nullopt };
}
