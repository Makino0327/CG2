#include <cstdint>
#include "../Player/PlayerBullet.h"
#include <numbers>
#include "../Common/DeathFragmentMotion.h"
#include "../../Engine/Utils/FrameTiming.h"
#include "Enemy.h"
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <random>
#include <queue>
#include <utility>

#include "../../Engine/Graphics3D/Object3d/Object3dCommon.h"
#include "../../Engine/Graphics3D/Model/ModelManager.h"
#include "../Common/AnimationBranch.h"
#include <cassert>
#include "../../Engine/Particle/Particle.h"
#include "../Generator/GeneratorApproach.h"
#include "../Common/BloodSplatter.h"
#include "../Common/BloodPool.h"

namespace {
    // 追跡中の旋回、発電機への移動、経路の再探索に使う調整値。
    const float kChaseTurnResponse = 0.05f;
    const float kMaximumYawStep = 0.04f;
    const float kGeneratorArrivalDistance = 0.35f;
    const float kGeneratorDirectApproachDistance = 1.0f;
    const float kGeneratorClearance = 1.25f;
    const std::int32_t kGeneratorRetryFrames = 60;
    const std::int32_t kNavMeshRefreshFrames = 30;
    const float kNavMeshWallClearance = 0.15f;
    const float kWallProbeMinimumHitTime = 0.02f;
    const float kCornerClearance = 0.9f;
    const float kBlockedPathPenalty = 120.0f;

    // 姿勢切り替えと移動判定のしきい値。
    const float kZombieDeathBlendSeconds = 0.12f;
    const float kZombieMotionBlendSeconds = 0.25f;
    const float kMovingDistanceSquared = 0.0001f;
    const float kDirectionEpsilon = 0.001f;
    const float kIntersectionEpsilon = 0.0001f;
    const float kDetectDistanceEpsilon = 0.0001f;

    // SWATの骨と体を流用したゾンビ。tools/blender/build_zombie_model.py で生成する。
    constexpr char kZombieModel[] = "zombie/Zombie.gltf";
    // プレイヤーと同じ倍率で描き、足元を当たり判定の下端（中心から半径1下）に合わせる。
    constexpr float kZombieScale = 2.4f;
    // この距離までプレイヤーへ近づいたら、つかみかかる動きを見せる。
    constexpr float kZombieAttackRange = 2.8f;
    constexpr std::int32_t kZombieAttackCooldownFrames = 60;
    // 撃破直後は死体を残し、画面外で片付けられるまで最低3秒待つ。
    constexpr float kZombieCorpseMinAge = 3.0f;
    // タイトルでは倒れる動きを見せた後、床へ少しずつ沈める。
    constexpr float kZombieCorpseSinkStart = 2.2f;
    constexpr float kZombieCorpseSinkDepth = 1.2f;
    // 撃破時の位置からずれた頭や足まで含め、画面の端で急に消えないよう余裕を持たせる。
    constexpr float kZombieCorpseViewRadius = 5.0f;

    bool IsCorpseOutsideView(const cg2Engine::Vector3& center, const cg2Engine::Matrix4x4& viewProjection) {
        // クリップ空間の6つの面のどれかより、死体を包む球全体が外側にあるか調べる。
        const auto outsidePlane = [&](std::int32_t axis, float sign, float w) {
            const float a = sign * viewProjection.m[0][axis] + w * viewProjection.m[0][3];
            const float b = sign * viewProjection.m[1][axis] + w * viewProjection.m[1][3];
            const float c = sign * viewProjection.m[2][axis] + w * viewProjection.m[2][3];
            const float d = sign * viewProjection.m[3][axis] + w * viewProjection.m[3][3];
            const float distance = a * center.x + b * center.y + c * center.z + d;
            return distance < -kZombieCorpseViewRadius * std::sqrt(a * a + b * b + c * c);
        };

        return outsidePlane(0, 1.0f, 1.0f) || outsidePlane(0, -1.0f, 1.0f) ||
            outsidePlane(1, 1.0f, 1.0f) || outsidePlane(1, -1.0f, 1.0f) ||
            outsidePlane(2, 1.0f, 0.0f) || outsidePlane(2, -1.0f, 1.0f);
    }

    // 全ての敵で共有する、読み込み済みのゾンビの動き。
    struct ZombieAnimations {
        cg2Engine::Animation walk;
        cg2Engine::Animation idle;
        cg2Engine::Animation attack; // 上半身だけに重ねる
        cg2Engine::Animation hit;    // 上半身だけに重ねる
        cg2Engine::Animation death;
        bool upperBodyOnly = false;
    };

    ZombieAnimations& GetZombieAnimations() {
        static ZombieAnimations sAnimations = [] {
            ZombieAnimations result;
            // tools/blender/build_zombie_animations.py が書き出す順（歩き・待機・攻撃）。
            const std::string zombieDirectory = "Resources/zombie";
            result.walk = cg2Engine::LoadAnimationFile(zombieDirectory, "ZombieAnim.gltf", 0);
            result.idle = cg2Engine::LoadAnimationFile(zombieDirectory, "ZombieAnim.gltf", 1);
            result.attack = cg2Engine::LoadAnimationFile(zombieDirectory, "ZombieAnim.gltf", 2);
            // 被弾と死亡は、同じ骨を持つSWATの元の動きを使う。
            const std::string swatDirectory = "Resources/player_modular";
            const auto names = cg2Engine::GetAnimationNames(swatDirectory, "Swat.gltf");
            const auto load = [&](const char* name) {
                const auto found = std::find(names.begin(), names.end(), name);
                assert(found != names.end());
                return cg2Engine::LoadAnimationFile(swatDirectory, "Swat.gltf", static_cast<uint32_t>(found - names.begin()));
            };
            result.hit = load("HitRecieve");
            result.death = load("Death");
            return result;
        }();
        return sAnimations;
    }


    // a から b を引いたベクトルを返す
    cg2Engine::Vector3 SubtractVector3(const cg2Engine::Vector3& a, const cg2Engine::Vector3& b) {
        return {
            a.x - b.x,
            a.y - b.y,
            a.z - b.z
        };
    }

    // 2つのベクトルの内積を返す
    float DotVector3(const cg2Engine::Vector3& a, const cg2Engine::Vector3& b) {
        return a.x * b.x + a.y * b.y + a.z * b.z;
    }

    // 角度を -pi から pi の範囲に収める
    float NormalizeAngle(float angle) {
        while (angle > std::numbers::pi_v<float>) {
            angle -= (2.0f * std::numbers::pi_v<float>);
        }
        while (angle < -std::numbers::pi_v<float>) {
            angle += (2.0f * std::numbers::pi_v<float>);
        }
        return angle;
    }

    // 目標角度へ一気に向かず、一定量だけ回転する
    float ApproachAngle(float currentAngle, float targetAngle, float maxStep, float stopThreshold) {
        const float angleDiff = NormalizeAngle(targetAngle - currentAngle);

        // 角度差が小さいときは動かさず、細かい首振りを止める
        if (std::fabs(angleDiff) <= stopThreshold) {
            return currentAngle;
        }

        if (std::fabs(angleDiff) <= maxStep) {
            return targetAngle;
        }
        return currentAngle + ((angleDiff > 0.0f) ? maxStep : -maxStep);
    }

    // XZ平面上の距離の二乗を返す
    float GetDistanceSqXZ(const cg2Engine::Vector3& a, const cg2Engine::Vector3& b) {
        const float x = a.x - b.x;
        const float z = a.z - b.z;
        return x * x + z * z;
    }

    // 点がXZ平面上の三角形の中にあるか調べる
    bool IsPointInTriangleXZ(const cg2Engine::Vector3& point, const cg2Engine::Vector3& a, const cg2Engine::Vector3& b, const cg2Engine::Vector3& c) {
        const float denominator =
            (b.z - c.z) * (a.x - c.x) +
            (c.x - b.x) * (a.z - c.z);

        if (std::fabs(denominator) < kIntersectionEpsilon) {
            return false;
        }

        const float weightA =
            ((b.z - c.z) * (point.x - c.x) +
                (c.x - b.x) * (point.z - c.z)) / denominator;
        const float weightB =
            ((c.z - a.z) * (point.x - c.x) +
                (a.x - c.x) * (point.z - c.z)) / denominator;
        const float weightC = 1.0f - weightA - weightB;

        const float margin = -0.001f;
        return weightA >= margin && weightB >= margin && weightC >= margin;
    }

    // 線分が3Dの箱に触れるか調べる。視線用なので敵の体の半径は加えない
    bool IntersectSightSegmentAabb(
        const cg2Engine::Vector3& start,
        const cg2Engine::Vector3& end,
        const cg2Engine::Vector3& boxCenter,
        const cg2Engine::Vector3& boxSize) {
        // 線分の始点を0、終点を1として、箱の中を通る区間を絞り込む
        float tMin = 0.0f;
        float tMax = 1.0f;
        const float startValues[] = { start.x, start.y, start.z };
        const float endValues[] = { end.x, end.y, end.z };
        const float centerValues[] = { boxCenter.x, boxCenter.y, boxCenter.z };
        const float sizeValues[] = { boxSize.x, boxSize.y, boxSize.z };

        // X・Y・Zのすべてで、線分が箱の範囲に入る共通区間を探す
        for (std::int32_t axis = 0; axis < 3; ++axis) {
            const float halfSize = std::fabs(sizeValues[axis]) * 0.5f;
            const float minValue = centerValues[axis] - halfSize;
            const float maxValue = centerValues[axis] + halfSize;
            const float direction = endValues[axis] - startValues[axis];

            // この軸に沿って動かない線分は、箱の範囲外なら交差しない
            if (std::fabs(direction) < kIntersectionEpsilon) {
                if (startValues[axis] < minValue || startValues[axis] > maxValue) {
                    return false;
                }
                continue;
            }

            // 箱に入る位置と出る位置を求め、負方向の線分でも小さい順に並べる
            float enterT = (minValue - startValues[axis]) / direction;
            float exitT = (maxValue - startValues[axis]) / direction;
            if (enterT > exitT) {
                std::swap(enterT, exitT);
            }

            if (enterT > tMin) { tMin = enterT; }
            if (exitT < tMax) { tMax = exitT; }
            if (tMin > tMax) {
                return false;
            }
        }

        // 共通区間が残っていれば、プレイヤーまでの視線が箱に遮られている
        return true;
    }

    // 直線がXZ平面上のAABBへ入る位置を求める
    bool IntersectSegmentAabbXZ(
        const cg2Engine::Vector3& start,
        const cg2Engine::Vector3& end,
        float minX,
        float maxX,
        float minZ,
        float maxZ,
        float& enterT) {
        float tMin = 0.0f;
        float tMax = 1.0f;
        const float dirX = end.x - start.x;
        const float dirZ = end.z - start.z;

        if (std::fabs(dirX) < kIntersectionEpsilon) {
            if (start.x < minX || start.x > maxX) {
                return false;
            }
        } else {
            float tx1 = (minX - start.x) / dirX;
            float tx2 = (maxX - start.x) / dirX;
            if (tx1 > tx2) {
                const float temp = tx1;
                tx1 = tx2;
                tx2 = temp;
            }
            if (tx1 > tMin) { tMin = tx1; }
            if (tx2 < tMax) { tMax = tx2; }
            if (tMin > tMax) {
                return false;
            }
        }

        if (std::fabs(dirZ) < kIntersectionEpsilon) {
            if (start.z < minZ || start.z > maxZ) {
                return false;
            }
        } else {
            float tz1 = (minZ - start.z) / dirZ;
            float tz2 = (maxZ - start.z) / dirZ;
            if (tz1 > tz2) {
                const float temp = tz1;
                tz1 = tz2;
                tz2 = temp;
            }
            if (tz1 > tMin) { tMin = tz1; }
            if (tz2 < tMax) { tMax = tz2; }
            if (tMin > tMax) {
                return false;
            }
        }

        enterT = tMin;
        return tMax >= 0.0f && tMin <= 1.0f;
    }
}

void Enemy::Initialize(cg2Engine::Object3dCommon* object3dCommon, cg2Engine::Camera* camera, const cg2Engine::Vector3& position) {
    // 死亡時の破片生成に使用する情報を保存する
    object3dCommon_ = object3dCommon;
    camera_ = camera;

    // 再生成時はHPと死亡状態を初期値へ戻す
    hp_ = maxHp_;
    isDead_ = false;
    deathDropConsumed_ = false;
    hitStagger_ = {};
    // 同じ敵を再初期化する場合も、前回の破片を共有プールへ返す。
    for (auto& fragment : deathFragments_) { fragment = DeathFragment{}; }

    // 再生成時はプレイヤー発見状態も解除する
    isTargetInSight_ = false;
    lastSeenPosition_ = position;
    lostSightSearchTimer_ = 0;
    lostSightLookTimer_ = 0;
    lostSightLookStartYaw_ = 0.0f;
    hearingTimer_ = 0;
    soundSearchTimer_ = 0;
    hasReachedGenerator_ = false;
    generatorApproachRetryTimer_ = 0;
    navMeshPath_.clear();
    navMeshPathRefreshTimer_ = 0;
    navMeshSmoothedDirection_ = { 0.0f, 0.0f, 0.0f };
    ChangeState(GetState<PatrolState>());

    // 死亡演出の状態も初期化する
    deathEffectTimer_ = 0.0f;
    pendingCorpseBloodPosition_.reset();
    isReadyToRemove_ = false;

    // 初期位置を設定する
    position_ = prevPosition_ = position;

    // WaypointMover を初期化する
    waypointMover_.Initialize(object3dCommon, camera);
    waypointMover_.SetModel("enemy/enemy.obj");
    waypointMover_.SetScale(scale_);
    waypointMover_.SetRotation(rotation_);
    waypointMover_.SetPosition(position_);
    waypointMover_.SetMoveSpeed(moveSpeed_);
    waypointMover_.SetLoop(true);

    // 初期状態を反映する
    waypointMover_.Update();

    // 見た目はSWATと同じ骨のゾンビで描く。巡回クラスの立方体は移動の計算だけに使う。
    PreloadZombieAssets();
    if (!zombie_) {
        zombie_ = std::make_unique<cg2Engine::Object3d>();
        zombie_->Initialize(object3dCommon);
        zombie_->SetModel(kZombieModel);
    }
    zombie_->SetCamera(camera);
    zombie_->SetScale({ kZombieScale, kZombieScale, kZombieScale });
    zombie_->SetModelOffset({ 0.0f, 2.0f / 3.0f - colliderRadius_ / kZombieScale, 0.0f });
    ZombieAnimations& animations = GetZombieAnimations();
    if (!animations.upperBodyOnly) {
        // 攻撃と被弾は腹部より上の骨だけに重ね、歩きの足運びを残す。
        KeepAnimationBranch(animations.attack, zombie_->GetSkeleton(), "Abdomen");
        KeepAnimationBranch(animations.hit, zombie_->GetSkeleton(), "Abdomen");
        animations.upperBodyOnly = true;
    }
    zombie_->StopAnimationOverlay();
    zombieMotion_ = ZombieMotion::kNone;
    zombieAttackCooldown_ = 0;
    PlayZombieMotion(ZombieMotion::kIdle);
    // 骨の姿勢まで計算して、最初のフレームから待機の姿勢で描く。
    UpdateZombieBody(true);
}

void Enemy::PreloadZombieAssets() {
    cg2Engine::ModelManager::GetInstance()->LoadModel(kZombieModel);
    GetZombieAnimations();
}

void Enemy::PlayZombieMotion(ZombieMotion motion) {
    if (!zombie_ || zombieMotion_ == motion) { return; }
    const ZombieAnimations& animations = GetZombieAnimations();
    const cg2Engine::Animation& animation = motion == ZombieMotion::kWalk ? animations.walk :
        (motion == ZombieMotion::kDeath ? animations.death : animations.idle);
    // 倒れる動きだけは一度きりで、最後の姿勢のまま止める。
    zombie_->SetAnimationLooping(motion != ZombieMotion::kDeath);
    if (zombieMotion_ == ZombieMotion::kNone) {
        zombie_->ResetSkeletonPose();
        zombie_->SetAnimation(animation);
        zombie_->ResetAnimationTime();
        zombie_->SetIsAnimationPlaying(true);
    } else {
        zombie_->TransitionToAnimation(animation, motion == ZombieMotion::kDeath ? kZombieDeathBlendSeconds : kZombieMotionBlendSeconds, false);
    }
    zombieMotion_ = motion;
}

void Enemy::UpdateZombieBody(bool advanceAnimation) {
    if (!zombie_) { return; }
    zombie_->SetTranslate(position_);
    zombie_->SetRotate(rotation_);
    if (advanceAnimation) {
        zombie_->Update();
    } else {
        zombie_->UpdateTransform();
    }
}

// 共通の通知と更新を仮想関数にし、現在の状態自身が遷移先を決める。
class Enemy::State {
public:
    virtual ~State() = default;
    // 状態へ入る際に必要なタイマーや経路だけを初期化する。
    virtual void Enter(Enemy&) const {}
    virtual void Update(Enemy& enemy, cg2Engine::Vector3& nextPosition) const = 0;
    virtual void OnTargetSeen(Enemy& enemy, bool wasInSight) const;
    virtual void OnTargetLost(Enemy&) const {}
    virtual void OnHearSound(Enemy& enemy, const cg2Engine::Vector3& soundPosition) const;
    virtual void OnHearGenerator(Enemy& enemy, const cg2Engine::Vector3& center, const cg2Engine::Vector3& size,
        const std::vector<cg2Engine::Vector3>& reservedPositions) const;
    // 巡回・見回し・巡回地点への復帰中は、発電機の音を調べられる。
    virtual bool CanInvestigateGenerator() const { return true; }
};

class Enemy::ChaseState final : public Enemy::State {
public:
    // 他の行動を中断して追跡を始め、古い目的地への経路を捨てる。
    void Enter(Enemy& enemy) const override {
        enemy.hasReachedGenerator_ = false;
        enemy.lostSightSearchTimer_ = 0;
        enemy.ResetNavigation();
    }
    // 見えている間だけ対象の位置を記憶し、再発見時には経路を作り直す。
    void OnTargetSeen(Enemy& enemy, bool wasInSight) const override {
        if (!wasInSight) { enemy.ResetNavigation(); }
        enemy.lastSeenPosition_ = enemy.targetPosition_;
        enemy.lostSightSearchTimer_ = 0;
    }
    void OnTargetLost(Enemy& enemy) const override { enemy.ResetNavigation(); }
    // 追跡中は銃声や発電機の音より、記憶したプレイヤーの位置を優先する。
    void OnHearSound(Enemy&, const cg2Engine::Vector3&) const override {}
    bool CanInvestigateGenerator() const override { return false; }

    void Update(Enemy& enemy, cg2Engine::Vector3& nextPosition) const override {
        if (!enemy.isTargetInSight_) {
            ++enemy.lostSightSearchTimer_;
            const float distanceSq = GetDistanceSqXZ(enemy.position_, enemy.lastSeenPosition_);
            if (distanceSq <= enemy.lastSeenReachDistance_ * enemy.lastSeenReachDistance_ ||
                enemy.lostSightSearchTimer_ >= enemy.lostSightSearchMaxFrames_) {
                // 記憶した場所への到着か時間切れを、この状態自身が判断する。
                enemy.ChangeState(GetState<LookAroundState>());
                // 従来どおり、到着したフレームから見回しを進める。
                enemy.state_->Update(enemy, nextPosition);
                return;
            }
        }

        // 見えていれば最新位置、見失っていれば最後に見た位置へ壁を回り込んで進む
        cg2Engine::Vector3 direction = enemy.CalculateNavMeshChaseDirection(enemy.lastSeenPosition_);
        const float distanceToLastSeen = std::sqrt(GetDistanceSqXZ(enemy.position_, enemy.lastSeenPosition_));
        const float step = (distanceToLastSeen < enemy.moveSpeed_) ? distanceToLastSeen : enemy.moveSpeed_;

        // 回り込める方向がある場合だけ移動する
        if (direction.x != 0.0f || direction.z != 0.0f) {
            nextPosition.x += direction.x * step;
            nextPosition.z += direction.z * step;

            // 実際に進む方向へ少しずつ向く
            const float targetYaw = std::atan2(direction.x, direction.z);
            enemy.rotation_.y = ApproachAngle(enemy.rotation_.y, targetYaw, kChaseTurnResponse, kMaximumYawStep);
        }
    }
};

class Enemy::GeneratorState final : public Enemy::State {
public:
    // 同じ発電機の通知では入り直さず、決定した停止地点を維持する。
    void Enter(Enemy& enemy) const override {
        enemy.hasReachedGenerator_ = false;
        enemy.ResetNavigation();
    }
    bool CanInvestigateGenerator() const override { return false; }
    // 外周へ移動し、到着後は発電機を向いて待機する。
    void Update(Enemy& enemy, cg2Engine::Vector3& nextPosition) const override {
        // 発電機の中心へは入らず、外周の到着地点で停止する
        const float distance = std::sqrt(GetDistanceSqXZ(enemy.position_, enemy.generatorApproachPosition_));
        if (distance <= kGeneratorArrivalDistance) {
            enemy.hasReachedGenerator_ = true;
        }
        if (!enemy.hasReachedGenerator_) {
            cg2Engine::Vector3 direction;
            // 最後の短い距離は直線で合わせ、経路平滑化による行き過ぎを防ぐ
            if (distance < kGeneratorDirectApproachDistance && !enemy.IsSegmentBlockedByWall(enemy.position_, enemy.generatorApproachPosition_, nullptr)) {
                direction = {
                    (enemy.generatorApproachPosition_.x - enemy.position_.x) / distance,
                    0.0f,
                    (enemy.generatorApproachPosition_.z - enemy.position_.z) / distance
                };
            } else {
                direction = enemy.CalculateNavMeshChaseDirection(enemy.generatorApproachPosition_);
            }
            const float step = (std::min)(distance, enemy.moveSpeed_);
            nextPosition.x += direction.x * step;
            nextPosition.z += direction.z * step;
            if (direction.x != 0.0f || direction.z != 0.0f) {
                enemy.rotation_.y = ApproachAngle(enemy.rotation_.y, std::atan2(direction.x, direction.z), kChaseTurnResponse, kMaximumYawStep);
            }
        } else {
            // 到着後は発電機を向いて待機し、繰り返し聞こえる音では移動を再開しない
            const float yaw = std::atan2(enemy.generatorSoundPosition_.x - enemy.position_.x,
                enemy.generatorSoundPosition_.z - enemy.position_.z);
            enemy.rotation_.y = ApproachAngle(enemy.rotation_.y, yaw, enemy.hearingTurnSpeed_, kMaximumYawStep);
        }
    }
};

class Enemy::LookAroundState final : public Enemy::State {
public:
    // 捜索を始めた瞬間の向きと、見回す残り時間を保存する。
    void Enter(Enemy& enemy) const override {
        enemy.lostSightSearchTimer_ = 0;
        enemy.lostSightLookTimer_ = enemy.lostSightLookDuration_;
        enemy.lostSightLookStartYaw_ = enemy.rotation_.y;
        enemy.ResetNavigation();
    }
    void Update(Enemy& enemy, cg2Engine::Vector3& nextPosition) const override {
        // 記憶した場所へ到着したら、その場に止まって左右を見渡す
        enemy.lostSightLookTimer_--;

        const float lookProgress = 1.0f - static_cast<float>(enemy.lostSightLookTimer_) /
            static_cast<float>(enemy.lostSightLookDuration_);
        const float lookOffset = std::sin(lookProgress * (2.0f * std::numbers::pi_v<float>)) * 1.0f;
        enemy.rotation_.y = enemy.lostSightLookStartYaw_ + lookOffset;

        if (enemy.lostSightLookTimer_ == 0) {
            // 見回しが終わったら巡回ルートへ戻る
            enemy.waypointMover_.ResumePatrol();
            enemy.ChangeState(GetState<ReturnToPatrolState>());
        }
    }
};

class Enemy::HearTurnState final : public Enemy::State {
public:
    // 新しい銃声を聞くたびに、振り向く時間を最初から取り直す。
    void Enter(Enemy& enemy) const override {
        enemy.hearingTimer_ = enemy.hearingTurnFrames_;
        enemy.hasReachedGenerator_ = false;
    }
    // 振り向いている間の銃声は目的地だけを更新し、振り向きの時間は取り直さない。
    // 取り直すと連射中は時間が尽きず、その場で振り向き続けて寄ってこなくなる。
    void OnHearSound(Enemy& enemy, const cg2Engine::Vector3& soundPosition) const override {
        enemy.heardSoundPosition_ = soundPosition;
    }
    bool CanInvestigateGenerator() const override { return false; }
    void Update(Enemy& enemy, cg2Engine::Vector3& nextPosition) const override {
        // 音を聞いたときは移動を止めて、音のした方向へその場で振り向く
        enemy.hearingTimer_--;

        const cg2Engine::Vector3 toSound = {
            enemy.heardSoundPosition_.x - enemy.position_.x,
            0.0f,
            enemy.heardSoundPosition_.z - enemy.position_.z
        };

        if (std::fabs(toSound.x) > kDirectionEpsilon || std::fabs(toSound.z) > kDirectionEpsilon) {
            const float targetYaw = std::atan2(toSound.x, toSound.z);

            // 最短の回転方向を求めて一定速度で旋回する
            constexpr float kPi = 3.14159265f;
            float yawDiff = targetYaw - enemy.rotation_.y;
            while (yawDiff > kPi) { yawDiff -= kPi * 2.0f; }
            while (yawDiff < -kPi) { yawDiff += kPi * 2.0f; }

            if (std::fabs(yawDiff) <= enemy.hearingTurnSpeed_) {
                enemy.rotation_.y = targetYaw;
            } else {
                enemy.rotation_.y +=
                    (yawDiff > 0.0f) ? enemy.hearingTurnSpeed_ : -enemy.hearingTurnSpeed_;
            }
        }

        // 振り向き終わったら、音のした位置まで調べに行く
        if (enemy.hearingTimer_ == 0) {
            enemy.ChangeState(GetState<InvestigateState>());
        }
    }
};

class Enemy::InvestigateState final : public Enemy::State {
public:
    void Enter(Enemy& enemy) const override {
        enemy.soundSearchTimer_ = 0;
        enemy.ResetNavigation();
    }
    // 調査中の銃声は目的地だけを更新し、振り向き状態へは戻らない。
    void OnHearSound(Enemy& enemy, const cg2Engine::Vector3& soundPosition) const override {
        enemy.heardSoundPosition_ = soundPosition;
        enemy.soundSearchTimer_ = 0;
    }
    bool CanInvestigateGenerator() const override { return false; }
    void Update(Enemy& enemy, cg2Engine::Vector3& nextPosition) const override {
        // 銃声のした位置へ壁を回り込みながら近づく
        enemy.soundSearchTimer_++;
        const float distance = std::sqrt(GetDistanceSqXZ(enemy.position_, enemy.heardSoundPosition_));

        if (distance <= enemy.soundReachDistance_ || enemy.soundSearchTimer_ >= enemy.soundSearchMaxFrames_) {
            // 到着したら(または到達できなければ)、その場で左右を見渡してから巡回へ戻る
            enemy.ChangeState(GetState<LookAroundState>());
        } else {
            const cg2Engine::Vector3 direction = enemy.CalculateNavMeshChaseDirection(enemy.heardSoundPosition_);
            const float step = (std::min)(distance, enemy.moveSpeed_);
            if (direction.x != 0.0f || direction.z != 0.0f) {
                nextPosition.x += direction.x * step;
                nextPosition.z += direction.z * step;
                enemy.rotation_.y = ApproachAngle(enemy.rotation_.y, std::atan2(direction.x, direction.z), kChaseTurnResponse, kMaximumYawStep);
            }
        }
    }
};

class Enemy::ReturnToPatrolState final : public Enemy::State {
public:
    // 見回し終了地点から巡回地点へ戻るため、経路を作り直す。
    void Enter(Enemy& enemy) const override { enemy.ResetNavigation(); }
    void Update(Enemy& enemy, cg2Engine::Vector3& nextPosition) const override {
        if (enemy.waypointMover_.HasWaypoints()) {
            // 追跡終了後の戻りだけはNavMeshで移動して、壁へ直線で突っ込まないようにする
            const cg2Engine::Vector3 patrolTarget = enemy.waypointMover_.GetCurrentWaypointPosition();
            cg2Engine::Vector3 toPatrolTarget = {
                patrolTarget.x - enemy.position_.x,
                0.0f,
                patrolTarget.z - enemy.position_.z
            };
            const float patrolDistanceSq =
                toPatrolTarget.x * toPatrolTarget.x +
                toPatrolTarget.z * toPatrolTarget.z;
            const float reachDistance = 0.05f;

            if (patrolDistanceSq <= reachDistance * reachDistance) {
                // ほぼ戻れたら現在位置のまま通常巡回へ戻す
                enemy.waypointMover_.SetPosition(nextPosition);
                enemy.waypointMover_.SetRotation(enemy.rotation_);
                enemy.ChangeState(GetState<PatrolState>());
            } else {
                cg2Engine::Vector3 direction = enemy.CalculateNavMeshChaseDirection(patrolTarget);
                if (direction.x != 0.0f || direction.z != 0.0f) {
                    nextPosition.x += direction.x * enemy.moveSpeed_;
                    nextPosition.z += direction.z * enemy.moveSpeed_;

                    // 戻り中も急に向きを変えず、進行方向へ少しずつ向く
                    const float targetYaw = std::atan2(direction.x, direction.z);
                    enemy.rotation_.y = ApproachAngle(enemy.rotation_.y, targetYaw, kChaseTurnResponse, kMaximumYawStep);
                }
            }
        } else {
            // 巡回地点がない敵は、その場の通常巡回へ戻す。
            enemy.ChangeState(GetState<PatrolState>());
            enemy.state_->Update(enemy, nextPosition);
        }
    }
};

class Enemy::PatrolState final : public Enemy::State {
public:
    // 通常の巡回を進め、計算した位置と向きを共通の衝突処理へ渡す。
    void Update(Enemy& enemy, cg2Engine::Vector3& nextPosition) const override {
        enemy.waypointMover_.Update();
        nextPosition = enemy.waypointMover_.GetPosition();
        enemy.rotation_ = enemy.waypointMover_.GetRotation();
    }
};

template<class T>
const Enemy::State& Enemy::GetState() {
    // 状態そのものは不変なので全敵で共有し、遷移のたびに確保しない。
    static const T sTate;
    return sTate;
}

template<class T>
bool Enemy::IsInState() const {
    return state_ == &GetState<T>();
}

Enemy::Enemy() : state_(&GetState<PatrolState>()) {}

void Enemy::ChangeState(const State& nextState) {
    // 共有状態は破棄せず、参照先を替えて開始処理を一度実行する。
    state_ = &nextState;
    state_->Enter(*this);
}

void Enemy::ResetNavigation() {
    // 目的地が切り替わった際に、古い経路や補間方向を引き継がない。
    navMeshPath_.clear();
    navMeshPathRefreshTimer_ = 0;
    navMeshSmoothedDirection_ = { 0.0f, 0.0f, 0.0f };
}

void Enemy::State::OnTargetSeen(Enemy& enemy, bool wasInSight) const {
    // どの行動中でも、プレイヤーを見つけたら追跡を最優先する。
    enemy.ChangeState(GetState<ChaseState>());
    enemy.state_->OnTargetSeen(enemy, wasInSight);
}

void Enemy::State::OnHearSound(Enemy& enemy, const cg2Engine::Vector3& soundPosition) const {
    // 巡回・見回し・発電機の調査を中断し、まず銃声の方向へ振り向く。
    enemy.heardSoundPosition_ = soundPosition;
    enemy.ChangeState(GetState<HearTurnState>());
}

void Enemy::State::OnHearGenerator(Enemy& enemy, const cg2Engine::Vector3& center, const cg2Engine::Vector3& size,
    const std::vector<cg2Engine::Vector3>& reservedPositions) const {
    // 状態の優先順位と目的地の確保が両方成立した場合だけ、発電機へ向かう。
    if (CanInvestigateGenerator() && enemy.TryFindGeneratorDestination(center, size, reservedPositions)) {
        enemy.ChangeState(GetState<GeneratorState>());
    }
}

void Enemy::Update() {
    // 死亡後は通常移動を止め、倒れる動き（または破片）だけを更新する
    if (isDead_) {
        UpdateDeathFragments();
        return;
    }

    if (!waypointMover_.IsInitialized()) {
        return;
    }

    // 前フレームの状態を保存する
    prevPosition_ = position_;
    if (hitStagger_.Update()) {
        // 被弾中は巡回や追跡を進めず、攻撃元を向いて足元だけ床に合わせる。
        rotation_.y = hitStagger_.GetFacingYaw(position_, rotation_.y);
        ResolveGroundHeight(position_);
        UpdateRenderOnly();
        PlayZombieMotion(ZombieMotion::kIdle);
        UpdateZombieBody(true);
        return;
    }
    if (isPassive_) {
        // 練習用の敵は床に立たせるだけで、視界や移動のAIを動かさない。
        isTargetInSight_ = false;
        ResolveGroundHeight(position_);
        UpdateRenderOnly();
        PlayZombieMotion(ZombieMotion::kIdle);
        UpdateZombieBody(true);
        return;
    }
    if (generatorApproachRetryTimer_ > 0) {
        --generatorApproachRetryTimer_;
    }
    const bool wasTargetInSight = isTargetInSight_;

    // 次に使う位置を現在の描画位置から取得する
    cg2Engine::Vector3 nextPosition = waypointMover_.GetPosition();

    // 壁に遮られている場合は、このフレームの位置を記憶しない
    isTargetInSight_ = CheckTargetInSight();

    if (isTargetInSight_) {
        // 視認の結果だけを通知し、追跡へ移る判断は状態クラスへ任せる。
        state_->OnTargetSeen(*this, wasTargetInSight);
    } else if (wasTargetInSight) {
        state_->OnTargetLost(*this);
    }

    // 現在の状態を保持したまま仮想関数で更新し、床と壁の補正は共通で行う。
    state_->Update(*this, nextPosition);

    // 床コライダーで高さを補正する
    ResolveGroundHeight(nextPosition);

    // 壁コライダーで衝突を解決する
    ResolveWallCollision(nextPosition);

    // 計算後の位置を確定する
    position_ = nextPosition;

    // 内部オブジェクトを取り出さず、巡回クラスの専用関数から描画へ反映する。
    UpdateRenderOnly();

    // 実際に動いた距離で歩きと待機を切り替え、近くで見つけたプレイヤーへつかみかかる。
    const float movedX = position_.x - prevPosition_.x;
    const float movedZ = position_.z - prevPosition_.z;
    PlayZombieMotion(movedX * movedX + movedZ * movedZ > kMovingDistanceSquared ? ZombieMotion::kWalk : ZombieMotion::kIdle);
    if (zombieAttackCooldown_ > 0) {
        --zombieAttackCooldown_;
    } else if (zombie_ && isTargetInSight_) {
        const float toTargetX = targetPosition_.x - position_.x;
        const float toTargetZ = targetPosition_.z - position_.z;
        if (toTargetX * toTargetX + toTargetZ * toTargetZ < kZombieAttackRange * kZombieAttackRange) {
            zombie_->PlayAnimationOverlay(GetZombieAnimations().attack);
            zombieAttackCooldown_ = kZombieAttackCooldownFrames;
        }
    }
    UpdateZombieBody(true);
}

void Enemy::Draw() {
    // 生存中はゾンビを描画する。ゾンビが無い場合だけ従来の敵モデルを描く。
    if (!isDead_) {
        if (zombie_) {
            zombie_->Draw();
        } else {
            waypointMover_.Draw();
        }
        return;
    }

    // ゾンビは、各シーンの死亡演出で片付けられるまで描画する。
    if (zombie_) {
        if (!isReadyToRemove_) { zombie_->Draw(); }
        return;
    }

    // 死亡後は敵モデルの代わりに破片を描画する
    for (DeathFragment& fragment : deathFragments_) {
        if (fragment.object) {
            fragment.object->Draw();
        }
    }
}

void Enemy::SetPosition(const cg2Engine::Vector3& position) {
    // 補正後の位置を設定する
    position_ = position;

    // 描画オブジェクトの操作は所有者の関数に任せる。
    if (waypointMover_.IsInitialized()) {
        waypointMover_.SetPosition(position_);
        // 押し戻し後の位置を、通常更新を繰り返さずに描画へ反映する。
        waypointMover_.UpdateTransform();
    }
    if (!isDead_) { UpdateZombieBody(false); }
}

cg2Engine::Vector3 Enemy::GetWorldPosition() const {
    // 現在位置を返す
    return position_;
}

bool Enemy::ConsumeDeathDrop() {
    // 生存中やドロップ済みの敵からは何も落とさない。
    if (!isDead_ || deathDropConsumed_) { return false; }
    deathDropConsumed_ = true;
    return true;
}

void Enemy::OnHearSound(const cg2Engine::Vector3& soundPosition) {
    // 死亡中と練習用の敵は反応しない
    if (isDead_ || isPassive_) {
        return;
    }

    // 通知だけを渡し、無視・振り向き・目的地の更新は現在の状態が選ぶ。
    state_->OnHearSound(*this, soundPosition);
}

void Enemy::OnHearGenerator(const cg2Engine::Vector3& center, const cg2Engine::Vector3& size,
    const std::vector<cg2Engine::Vector3>& reservedPositions) {
    // 死亡・練習中・視認中・再検索待ちの通知は受け付けない。
    if (isDead_ || isPassive_ || isTargetInSight_ || generatorApproachRetryTimer_ > 0) {
        return;
    }
    // 行動の優先順位と発電機への遷移は、現在の状態側で判断する。
    state_->OnHearGenerator(*this, center, size, reservedPositions);
}

bool Enemy::GetGeneratorDestination(cg2Engine::Vector3& destination) const {
    // 行動フラグを重複して持たず、現在の状態から予約中の停止地点を判断する。
    if (isDead_ || !IsInState<GeneratorState>()) { return false; }
    destination = generatorApproachPosition_;
    return true;
}

bool Enemy::TryFindGeneratorDestination(const cg2Engine::Vector3& center, const cg2Engine::Vector3& size,
    const std::vector<cg2Engine::Vector3>& reservedPositions) {

    // 敵の半径に1.25の余白を足した地点を、現在位置から近い順に調べる
    auto candidates = GetGeneratorApproachPoints(center, size, colliderRadius_ + kGeneratorClearance, position_.y);
    std::sort(candidates.begin(), candidates.end(), [this](const cg2Engine::Vector3& a, const cg2Engine::Vector3& b) {
        return GetDistanceSqXZ(position_, a) < GetDistanceSqXZ(position_, b);
    });
    const bool hasNavMesh = navMesh_ && !navMesh_->triangles.empty();
    const std::int32_t startTriangle = hasNavMesh ? FindNavMeshTriangle(position_) : -1;
    for (const cg2Engine::Vector3& candidate : candidates) {
        float groundY = 0.0f;
        // 敵同士が同じ到着地点を目指して押し合わないよう、停止場所の間隔を取る
        const float spacing = bodyRadius_ * 2.0f + 0.5f;
        const bool isReserved = std::any_of(reservedPositions.begin(), reservedPositions.end(),
            [&candidate, spacing](const cg2Engine::Vector3& reserved) {
                return GetDistanceSqXZ(candidate, reserved) < spacing * spacing;
            });
        if (isReserved) {
            continue;
        }
        // 壁の中や床のない場所を停止地点にしない
        if (IsPositionBlockedByWall(candidate) || !GetGroundHeight(candidate.x, candidate.z, groundY)) {
            continue;
        }
        if (hasNavMesh && startTriangle >= 0) {
            std::vector<std::int32_t> path;
            const std::int32_t goalTriangle = FindNavMeshTriangle(candidate);
            if (!FindNavMeshPath(startTriangle, goalTriangle, path)) {
                continue;
            }
        } else if (IsSegmentBlockedByWall(position_, candidate, nullptr)) {
            // 経路情報がない場合は直線で到達できる地点だけを選ぶ
            continue;
        }

        generatorSoundPosition_ = center;
        generatorApproachPosition_ = candidate;
        return true;
    }
    // ドアが開くなど周辺状況が変わる可能性があるため、後で再検索する
    generatorApproachRetryTimer_ = kGeneratorRetryFrames;
    return false;
}

SphereCollider Enemy::GetCollider() const {
    // 位置と半径から球コライダーを作る
    return { position_, colliderRadius_ };
}

BoxCollider Enemy::GetBulletCollider(float frameTime) const {
    // enemy.objは各軸が-1～1の立方体なので、拡大率が箱の半分の大きさになる。
    // 命中演出では、敵の移動途中の位置へ箱の表面を合わせる。
    return { cg2Engine::Lerp(prevPosition_, position_, std::clamp(frameTime, 0.0f, 1.0f)),
        { std::abs(scale_.x), std::abs(scale_.y), std::abs(scale_.z) }, rotation_.y };
}

void Enemy::OnHit(const SurfaceContact& hitSurface, const cg2Engine::Vector3& attackOrigin) {
    if (isDead_) {
        return;
    }

    // 命中面の法線を使い、敵の外へ向かって血しぶきを飛ばす。
    hitEffects::EmitBloodSplatter(bloodParticleSystem_, hitSurface);

    // 被弾するたびにHPを1減らす
    hp_--;

    // HPが0になったときだけ撃破扱いにする
    if (hp_ <= 0) {
        // HPを0で止める
        hp_ = 0;

        // 死亡状態にして、通常の敵モデルを非表示にする
        isDead_ = true;

        // 大きな血しぶきとOBJ破片を発生させる
        StartDeathEffect();
        return;
    }

    // 命中するたびに短いひるみを取り直し、連続命中で時間を足し合わせない。
    constexpr std::int32_t kStaggerFrames = 10;
    hitStagger_.Start(attackOrigin, kStaggerFrames);
    // 上半身をのけぞらせる。つかみかかりの途中でも被弾の動きを優先する。
    if (zombie_) { zombie_->PlayAnimationOverlay(GetZombieAnimations().hit); }
}

void Enemy::OnExplosionHit() {
    if (isDead_) {
        return;
    }

    // 通常HPに関係なく、その場で撃破状態へ移行する
    hp_ = 0;
    isDead_ = true;

    // 通常死亡と同じOBJ破片と血しぶき演出を開始する
    StartDeathEffect();
}
void Enemy::StartDeathEffect() {
    // 死亡演出の時間を最初から開始する
    deathEffectTimer_ = 0.0f;
    isReadyToRemove_ = false;

    // 敵の中心から通常より大きな血しぶきを出す
    EmitDeathBurst();

    // ゾンビは破片にせず、その場で倒れる動きを再生する。
    if (zombie_) {
        zombie_->StopAnimationOverlay();
        PlayZombieMotion(ZombieMotion::kDeath);
        return;
    }
    // 単体で使う敵にも対応し、シーンから渡された共有プールを優先する。
    if (!fragmentPool_) { fragmentPool_ = std::make_shared<cg2Engine::ObjectPool<cg2Engine::Object3d>>(deathFragments_.size()); }

    // 毎回同じ飛び方にならないよう乱数を用意する
    static std::mt19937 sRandomEngine(std::random_device{}());
    std::uniform_real_distribution<float> offsetDistribution(-deathFragmentMotion::kSpawnOffset, deathFragmentMotion::kSpawnOffset);
    std::uniform_real_distribution<float> sideVelocityDistribution(-deathFragmentMotion::kMaxSideSpeed, deathFragmentMotion::kMaxSideSpeed);
    std::uniform_real_distribution<float> upVelocityDistribution(deathFragmentMotion::kMinUpSpeed, deathFragmentMotion::kMaxUpSpeed);
    std::uniform_real_distribution<float> rotationDistribution(-deathFragmentMotion::kMaxInitialRotation, deathFragmentMotion::kMaxInitialRotation);
    std::uniform_real_distribution<float> angularDistribution(-deathFragmentMotion::kMaxAngularSpeed, deathFragmentMotion::kMaxAngularSpeed);
    std::uniform_real_distribution<float> scaleDistribution(0.18f, 0.32f);

    for (DeathFragment& fragment : deathFragments_) {
        // 使用を終えた他の敵の破片を借り、初期化済みのGPUリソースを再利用する。
        fragment = DeathFragment{};
        fragment.object = fragmentPool_->Acquire([this](cg2Engine::Object3d& object) { object.Initialize(object3dCommon_); });
        if (!fragment.object) { continue; } // 満杯でも死亡処理は進め、追加の破片だけを省く。
        fragment.object->SetCamera(camera_);
        fragment.object->SetModel("enemy/enemy.obj");
        fragment.object->SetColor({ 1, 1, 1, 1 }); // ボスの破片に付いていた赤みを残さない。
        fragment.object->SetLightingType(cg2Engine::LightingType::kHalfLambert);

        // 敵の中心付近から破片を発生させる
        fragment.position = {
            position_.x + offsetDistribution(sRandomEngine),
            position_.y + offsetDistribution(sRandomEngine),
            position_.z + offsetDistribution(sRandomEngine)
        };

        // 横方向へ散らしながら上へ飛ばす
        fragment.velocity = {
            sideVelocityDistribution(sRandomEngine),
            upVelocityDistribution(sRandomEngine),
            sideVelocityDistribution(sRandomEngine)
        };

        // 落下中に破片を回転させる
        fragment.rotation = {
            rotationDistribution(sRandomEngine),
            rotationDistribution(sRandomEngine),
            rotationDistribution(sRandomEngine)
        };
        fragment.angularVelocity = {
            angularDistribution(sRandomEngine),
            angularDistribution(sRandomEngine),
            angularDistribution(sRandomEngine)
        };

        // 同じOBJでも大きさを少し変えて破片らしく見せる
        const float fragmentScale = scaleDistribution(sRandomEngine);
        fragment.scale = {
            fragmentScale,
            fragmentScale * deathFragmentMotion::kVerticalScale,
            fragmentScale
        };
        fragment.isLanded = false;

        // 作成直後のTransformを反映する
        fragment.object->SetScale(fragment.scale);
        fragment.object->SetRotate(fragment.rotation);
        fragment.object->SetTranslate(fragment.position);
        fragment.object->Update();
    }
}

void Enemy::EmitDeathBurst() {
    if (!bloodParticleSystem_) {
        return;
    }

    // 敵モデルのおおよその中心を発生位置にする
    cg2Engine::Vector3 centerPosition = position_;
    centerPosition.y += 0.25f;

    // 通常被弾より多い粒子を使い、死亡時の塊を作る
    constexpr std::int32_t kDeathParticleCount = 48;

    static std::mt19937 sRandomEngine(std::random_device{}());
    std::uniform_real_distribution<float> directionDistribution(-1.0f, 1.0f);
    std::uniform_real_distribution<float> upwardDistribution(0.4f, 2.8f);
    std::uniform_real_distribution<float> sizeDistribution(1.1f, 2.0f);
    std::uniform_real_distribution<float> lifeDistribution(0.75f, 1.25f);
    std::uniform_real_distribution<float> positionDistribution(-0.3f, 0.3f);

    for (std::int32_t index = 0; index < kDeathParticleCount; ++index) {
        // 中心から全方向へ広がる速度を作る
        cg2Engine::Vector3 velocity = {
            directionDistribution(sRandomEngine) * 2.8f,
            upwardDistribution(sRandomEngine),
            directionDistribution(sRandomEngine) * 2.8f
        };

        // 完全に一点へ重ならないよう中心付近で少しだけ散らす
        cg2Engine::Vector3 spawnPosition = {
            centerPosition.x + positionDistribution(sRandomEngine),
            centerPosition.y + positionDistribution(sRandomEngine),
            centerPosition.z + positionDistribution(sRandomEngine)
        };

        const float size = sizeDistribution(sRandomEngine);
        const float lifeTime = lifeDistribution(sRandomEngine);

        // 暗い赤と明るい赤を混ぜて立体感を出す
        cg2Engine::Vector4 color = (index % 2 == 0)
            ? cg2Engine::Vector4{ 0.55f, 0.01f, 0.005f, 0.65f }
            : cg2Engine::Vector4{ 0.82f, 0.025f, 0.008f, 0.55f };

        bloodParticleSystem_->Emit(
            spawnPosition,
            { size, size, size },
            velocity,
            color,
            lifeTime);
    }

    // 中央に大きく、少し長く残る血の塊を追加する
    bloodParticleSystem_->Emit(
        centerPosition,
        { 3.0f, 3.0f, 3.0f },
        { 0.0f, 0.25f, 0.0f },
        { 0.42f, 0.005f, 0.003f, 0.72f },
        1.35f);
}

bool Enemy::IsReadyToRemove() const {
    if (!isDead_) { return false; }
    if (!zombie_ || corpseMode_ == CorpseMode::kSink) { return isReadyToRemove_; }

    // 長いクリップでも最後の姿勢を計算し終えてから回収する。
    const float minAge = (std::max)(kZombieCorpseMinAge, GetZombieAnimations().death.duration);
    if (deathEffectTimer_ < minAge) { return false; }

    return camera_ && IsCorpseOutsideView(position_, camera_->GetViewProjectionMatrix());
}

std::unique_ptr<BloodPool> Enemy::TakeCorpseBloodPool() {
    const auto ground = std::exchange(pendingCorpseBloodPosition_, std::nullopt);
    if (!ground) { return nullptr; }

    auto bloodPool = std::make_unique<BloodPool>();
    bloodPool->Start(object3dCommon_, camera_, BloodPool::Layers::kMainOnly);
    // 後ろへ倒れる姿勢に合わせ、胴体から頭側へ血だまりが広がる向きにする。
    bloodPool->SetAnchor(*ground, { -std::sin(rotation_.y), 0.0f, -std::cos(rotation_.y) });
    return bloodPool;
}

void Enemy::UpdateDeathFragments() {
    if (isReadyToRemove_) { return; }
    // 現在のEnemy::Updateがフレーム単位なので60FPS相当で計算する
    constexpr float kDeltaTime = cg2Engine::frameTiming::kSecondsPerFrame;

    if (zombie_) {
        if (corpseMode_ == CorpseMode::kSink) {
            // タイトルは倒れてから2.2秒で沈み始め、3秒で片付ける。
            deathEffectTimer_ += kDeltaTime;
            const float sink = std::clamp((deathEffectTimer_ - kZombieCorpseSinkStart) /
                (kZombieCorpseMinAge - kZombieCorpseSinkStart), 0.0f, 1.0f);
            zombie_->SetTranslate({ position_.x, position_.y - kZombieCorpseSinkDepth * sink, position_.z });
            zombie_->SetRotate(rotation_);
            zombie_->Update();
            isReadyToRemove_ = deathEffectTimer_ >= kZombieCorpseMinAge;
            return;
        }

        const float deathDuration = (std::max)(kDeltaTime, GetZombieAnimations().death.duration);
        const bool isFalling = deathEffectTimer_ < deathDuration;
        deathEffectTimer_ += kDeltaTime;
        // 倒れたあとは最後に変形した頂点を再利用し、カメラ行列だけを更新する。
        UpdateZombieBody(isFalling);
        if (isFalling && deathEffectTimer_ >= deathDuration) {
            // 倒れた胴体の位置を、床に残す血だまりの中心にする。
            cg2Engine::Vector3 bloodPosition{ position_.x, position_.y - colliderRadius_, position_.z };
            const cg2Engine::Skeleton& skeleton = zombie_->GetSkeleton();
            const auto body = skeleton.jointMap.find("Body");
            if (body != skeleton.jointMap.end()) {
                const cg2Engine::Matrix4x4 bodyWorld = cg2Engine::Multiply(skeleton.joints[body->second].skeletonSpaceMatrix,
                    zombie_->GetWorldMatrix());
                float groundY = 0.0f;
                // 胴体が床の端から出たときは、倒れ始めた床に血だまりを配置する。
                if (GetGroundHeight(bodyWorld.m[3][0], bodyWorld.m[3][2], groundY) &&
                    std::abs(groundY - bloodPosition.y) <= 0.1f) {
                    bloodPosition = { bodyWorld.m[3][0], groundY, bodyWorld.m[3][2] };
                }
            }
            pendingCorpseBloodPosition_ = bloodPosition;
        }
        return;
    }

    // 破片を床へ落とす重力加速度
    constexpr float kGravity = 12.0f;

    // この時間を過ぎたら破片を徐々に小さくする
    constexpr float kShrinkStartTime = 1.2f;

    // この時間で死亡演出を終了する
    constexpr float kDeathEffectDuration = 2.2f;

    deathEffectTimer_ += kDeltaTime;

    // 縮小開始までは元の大きさを保つ
    float shrinkRatio = 1.0f;

    if (deathEffectTimer_ > kShrinkStartTime) {
        // 縮小開始から演出終了まで、1.0から0.0へ変化させる
        shrinkRatio = 1.0f -
            (deathEffectTimer_ - kShrinkStartTime) /
            (kDeathEffectDuration - kShrinkStartTime);

        // フレームずれで負の大きさにならないよう0.0で止める
        if (shrinkRatio < 0.0f) {
            shrinkRatio = 0.0f;
        }
    }

    for (DeathFragment& fragment : deathFragments_) {
        if (!fragment.object) {
            continue;
        }

        if (!fragment.isLanded) {
            // 重力でY方向の速度を下げる
            fragment.velocity.y -= kGravity * kDeltaTime;

            // 速度に従って位置を動かす
            fragment.position.x += fragment.velocity.x * kDeltaTime;
            fragment.position.y += fragment.velocity.y * kDeltaTime;
            fragment.position.z += fragment.velocity.z * kDeltaTime;

            // 飛んでいる間は回転させる
            fragment.rotation.x += fragment.angularVelocity.x * kDeltaTime;
            fragment.rotation.y += fragment.angularVelocity.y * kDeltaTime;
            fragment.rotation.z += fragment.angularVelocity.z * kDeltaTime;

            float groundY = 0.0f;

            // 破片のXZ位置にある床の高さを調べる
            if (GetGroundHeight(fragment.position.x, fragment.position.z, groundY)) {
                // 破片の中心が床より下へ入ったら接地させる
                const float fragmentBottomOffset = fragment.scale.y;

                if (fragment.position.y <= groundY + fragmentBottomOffset) {
                    fragment.position.y = groundY + fragmentBottomOffset;

                    // 落下速度が大きい間は小さく跳ね返す
                    if (fragment.velocity.y < -deathFragmentMotion::kMinimumBounceSpeed) {
                        fragment.velocity.y *= -deathFragmentMotion::kBounceRestitution;
                        fragment.velocity.x *= deathFragmentMotion::kFloorFriction;
                        fragment.velocity.z *= deathFragmentMotion::kFloorFriction;
                    } else {
                        // 勢いが弱くなったら床で停止させる
                        fragment.velocity = { 0.0f, 0.0f, 0.0f };
                        fragment.angularVelocity = { 0.0f, 0.0f, 0.0f };
                        fragment.isLanded = true;
                    }
                }
            }
        }

        // 当たり判定用の大きさは変えず、描画サイズだけを徐々に小さくする
        cg2Engine::Vector3 drawScale = {
            fragment.scale.x * shrinkRatio,
            fragment.scale.y * shrinkRatio,
            fragment.scale.z * shrinkRatio
        };

        // 計算した位置、回転、縮小後の大きさを描画へ反映する
        fragment.object->SetScale(drawScale);
        fragment.object->SetRotate(fragment.rotation);
        fragment.object->SetTranslate(fragment.position);
        fragment.object->Update();
    }

    // 破片が完全に小さくなってから削除可能にする
    if (deathEffectTimer_ >= kDeathEffectDuration) {
        isReadyToRemove_ = true;
        // 見えなくなった描画枠を返し、同じフレーム以降の死亡演出に再利用させる。
        for (auto& fragment : deathFragments_) { fragment.object.reset(); }
    }
}

bool Enemy::TryGetReinforcementPosition(const cg2Engine::Vector3& marker, cg2Engine::Vector3& position) const {
    // 床のない場所や、高さの違う床へ飛び移る配置は使わない。
    constexpr float kMaxHeightFromFloor = 1.0f;
    float groundY = 0.0f;
    if (!GetGroundHeight(marker.x, marker.z, groundY) ||
        std::abs(marker.y - groundY) > kMaxHeightFromFloor) {
        return false;
    }

    // 敵の中心を床から半径分上げ、歩行範囲と体の大きさを確認する。
    const cg2Engine::Vector3 candidate{ marker.x, groundY + colliderRadius_, marker.z };
    if (FindNavMeshTriangle(candidate) < 0 || IsPositionBlockedByWall(candidate)) {
        return false;
    }

    position = candidate;
    return true;
}

bool Enemy::GetGroundHeight(float x, float z, float& groundY) const {
    // 敵の移動や破片の接地でも、同じ床の検索を使う。
    return Collision::TryGetGroundHeight(floorColliders_, x, z, groundY);
}
void Enemy::SetTargetPosition(const cg2Engine::Vector3& targetPosition) {
    // 追跡対象の位置を保存する
    targetPosition_ = targetPosition;
}

void Enemy::SetWaypoints(const std::vector<cg2Engine::Vector3>& waypoints) {
    // JSON から読んだウェイポイントを設定する
    waypointMover_.SetWaypoints(waypoints);
}

void Enemy::SetMap(const MapChipField* mapField, float tileSize) {
    // CSV マップへの参照を保存する
    mapField_ = mapField;
    tileSize_ = tileSize;
}

void Enemy::SetNavMesh(const LevelNavMeshData* navMesh) {
    // 接続情報は全敵で共有し、この敵自身の経路だけを初期化する。
    navMesh_ = navMesh;
    navMeshPath_.clear();
    navMeshPathRefreshTimer_ = 0;
    navMeshSmoothedDirection_ = { 0.0f, 0.0f, 0.0f };
}

std::int32_t Enemy::FindNavMeshTriangle(const cg2Engine::Vector3& position) const {
    // 現在位置が乗っているNavMesh三角形を探す
    if (!navMesh_) {
        return -1;
    }

    for (std::int32_t triangleIndex = 0; triangleIndex < static_cast<std::int32_t>(navMesh_->triangles.size()); ++triangleIndex) {
        const LevelNavMeshTriangle& triangle = navMesh_->triangles[triangleIndex];

        if (triangle.index0 < 0 || triangle.index1 < 0 || triangle.index2 < 0 ||
            triangle.index0 >= static_cast<std::int32_t>(navMesh_->vertices.size()) ||
            triangle.index1 >= static_cast<std::int32_t>(navMesh_->vertices.size()) ||
            triangle.index2 >= static_cast<std::int32_t>(navMesh_->vertices.size())) {
            continue;
        }

        const cg2Engine::Vector3& a = navMesh_->vertices[triangle.index0];
        const cg2Engine::Vector3& b = navMesh_->vertices[triangle.index1];
        const cg2Engine::Vector3& c = navMesh_->vertices[triangle.index2];

        if (IsPointInTriangleXZ(position, a, b, c)) {
            return triangleIndex;
        }
    }

    return -1;
}

cg2Engine::Vector3 Enemy::GetNavMeshTriangleCenter(std::int32_t triangleIndex) const {
    // 三角形の3頂点の平均を中心として使う
    if (!navMesh_ || triangleIndex < 0 || triangleIndex >= static_cast<std::int32_t>(navMesh_->triangles.size())) {
        return position_;
    }

    const LevelNavMeshTriangle& triangle = navMesh_->triangles[triangleIndex];
    const cg2Engine::Vector3& a = navMesh_->vertices[triangle.index0];
    const cg2Engine::Vector3& b = navMesh_->vertices[triangle.index1];
    const cg2Engine::Vector3& c = navMesh_->vertices[triangle.index2];

    return {
        (a.x + b.x + c.x) / 3.0f,
        position_.y,
        (a.z + b.z + c.z) / 3.0f
    };
}

bool Enemy::FindNavMeshPath(std::int32_t startTriangle, std::int32_t goalTriangle, std::vector<std::int32_t>& outPath) const {
    // A*で三角形のつながりをたどる
    outPath.clear();

    if (!navMesh_ || navMesh_->neighbors.empty() ||
        startTriangle < 0 || goalTriangle < 0 ||
        startTriangle >= static_cast<std::int32_t>(navMesh_->neighbors.size()) ||
        goalTriangle >= static_cast<std::int32_t>(navMesh_->neighbors.size())) {
        return false;
    }

    if (startTriangle == goalTriangle) {
        outPath.push_back(startTriangle);
        return true;
    }

    struct OpenNode {
        std::int32_t triangle = -1;
        float score = 0.0f;
    };

    struct CompareOpenNode {
        bool operator()(const OpenNode& a, const OpenNode& b) const {
            return a.score > b.score;
        }
    };

    const std::int32_t triangleCount = static_cast<std::int32_t>(navMesh_->neighbors.size());
    std::vector<float> costFromStart(triangleCount, FLT_MAX);
    std::vector<std::int32_t> parent(triangleCount, -1);
    std::priority_queue<OpenNode, std::vector<OpenNode>, CompareOpenNode> openQueue;

    const cg2Engine::Vector3 goalCenter = GetNavMeshTriangleCenter(goalTriangle);
    costFromStart[startTriangle] = 0.0f;
    openQueue.push({ startTriangle, GetDistanceSqXZ(GetNavMeshTriangleCenter(startTriangle), goalCenter) });

    while (!openQueue.empty()) {
        const OpenNode current = openQueue.top();
        openQueue.pop();

        if (current.triangle == goalTriangle) {
            break;
        }

        const cg2Engine::Vector3 currentCenter = GetNavMeshTriangleCenter(current.triangle);
        for (std::int32_t neighbor : navMesh_->neighbors[current.triangle]) {
            const cg2Engine::Vector3 neighborCenter = GetNavMeshTriangleCenter(neighbor);
            const float moveCost = GetDistanceSqXZ(currentCenter, neighborCenter);
            const float newCost = costFromStart[current.triangle] + moveCost;

            if (newCost >= costFromStart[neighbor]) {
                continue;
            }

            costFromStart[neighbor] = newCost;
            parent[neighbor] = current.triangle;
            const float heuristic = GetDistanceSqXZ(neighborCenter, goalCenter);
            openQueue.push({ neighbor, newCost + heuristic });
        }
    }

    if (parent[goalTriangle] == -1) {
        return false;
    }

    std::int32_t current = goalTriangle;
    while (current != -1) {
        outPath.push_back(current);
        if (current == startTriangle) {
            break;
        }
        current = parent[current];
    }

    std::reverse(outPath.begin(), outPath.end());
    return !outPath.empty();
}

cg2Engine::Vector3 Enemy::CalculateNavMeshChaseDirection(const cg2Engine::Vector3& chaseTarget) {
    // NavMeshがない場合は、今までの壁回避追跡を使う
    if (!navMesh_ || navMesh_->triangles.empty() || navMesh_->neighbors.empty()) {
        return CalculateChaseDirection(chaseTarget);
    }

    const std::int32_t startTriangle = FindNavMeshTriangle(position_);
    const std::int32_t goalTriangle = FindNavMeshTriangle(chaseTarget);
    if (startTriangle < 0 || goalTriangle < 0) {
        return CalculateChaseDirection(chaseTarget);
    }

    // 経路を頻繁に作り直すと三角形をまたぐたびに目標が跳ねるので、少し長めに保持する
    if (navMeshPathRefreshTimer_ <= 0 || navMeshPath_.empty() || navMeshPath_.back() != goalTriangle) {
        FindNavMeshPath(startTriangle, goalTriangle, navMeshPath_);
        navMeshPathRefreshTimer_ = kNavMeshRefreshFrames;
    } else {
        navMeshPathRefreshTimer_--;
    }

    if (navMeshPath_.empty()) {
        return CalculateChaseDirection(chaseTarget);
    }

    // 近すぎる三角形中心を追うと左右に振れやすいので、少し先の三角形を目標にする
    std::int32_t targetPathIndex = 0;
    for (std::int32_t index = 0; index < static_cast<std::int32_t>(navMeshPath_.size()); ++index) {
        if (navMeshPath_[index] == startTriangle) {
            targetPathIndex = index;
            const float lookAheadDistance = 4.5f;
            float pathDistance = 0.0f;
            cg2Engine::Vector3 previousCenter = GetNavMeshTriangleCenter(navMeshPath_[index]);

            for (std::int32_t aheadIndex = index + 1; aheadIndex < static_cast<std::int32_t>(navMeshPath_.size()); ++aheadIndex) {
                const cg2Engine::Vector3 nextCenter = GetNavMeshTriangleCenter(navMeshPath_[aheadIndex]);
                pathDistance += std::sqrt(GetDistanceSqXZ(previousCenter, nextCenter));
                targetPathIndex = aheadIndex;
                previousCenter = nextCenter;

                if (pathDistance >= lookAheadDistance) {
                    break;
                }
            }
            break;
        }
    }

    cg2Engine::Vector3 routeTarget = GetNavMeshTriangleCenter(navMeshPath_[targetPathIndex]);
    if (startTriangle == goalTriangle || targetPathIndex == static_cast<std::int32_t>(navMeshPath_.size()) - 1) {
        routeTarget = chaseTarget;
    }

    cg2Engine::Vector3 toRouteTarget = {
        routeTarget.x - position_.x,
        0.0f,
        routeTarget.z - position_.z
    };

    const float distanceSq = toRouteTarget.x * toRouteTarget.x + toRouteTarget.z * toRouteTarget.z;
    if (distanceSq <= kMovingDistanceSquared) {
        return { 0.0f, 0.0f, 0.0f };
    }

    const cg2Engine::Vector3 desiredDirection = cg2Engine::Normalize(toRouteTarget);

    // 進行方向を少しずつ混ぜて、左右に急反転する動きを抑える
    const bool hasSmoothDirection =
        std::fabs(navMeshSmoothedDirection_.x) > kDirectionEpsilon ||
        std::fabs(navMeshSmoothedDirection_.z) > kDirectionEpsilon;

    if (!hasSmoothDirection) {
        navMeshSmoothedDirection_ = desiredDirection;
        return desiredDirection;
    }

    const float oldDirectionRate = 0.88f;
    const float newDirectionRate = 1.0f - oldDirectionRate;
    cg2Engine::Vector3 mixedDirection = {
        navMeshSmoothedDirection_.x * oldDirectionRate + desiredDirection.x * newDirectionRate,
        0.0f,
        navMeshSmoothedDirection_.z * oldDirectionRate + desiredDirection.z * newDirectionRate
    };

    const float mixedDistanceSq = mixedDirection.x * mixedDirection.x + mixedDirection.z * mixedDirection.z;
    if (mixedDistanceSq <= kMovingDistanceSquared) {
        navMeshSmoothedDirection_ = desiredDirection;
        return desiredDirection;
    }

    navMeshSmoothedDirection_ = cg2Engine::Normalize(mixedDirection);
    return navMeshSmoothedDirection_;
}

bool Enemy::IsSegmentBlockedByWall(
    const cg2Engine::Vector3& start,
    const cg2Engine::Vector3& end,
    const LevelColliderData** hitWall,
    const LevelColliderData* ignoredWall) const {
    // 壁コライダーがなければ直線移動できる
    if (!wallColliders_) {
        return false;
    }

    const float margin = colliderRadius_ + kNavMeshWallClearance;
    float nearestT = FLT_MAX;
    const LevelColliderData* nearestWall = nullptr;

    for (const LevelColliderData& collider : *wallColliders_) {
        // 無視対象の壁とBOX型以外は遮蔽物から外す
        if (&collider == ignoredWall ||
            !collider.hasCollider || collider.type != "BOX") {
            continue;
        }

        const float halfX = collider.size.x * 0.5f + margin;
        const float halfZ = collider.size.z * 0.5f + margin;
        const float minX = collider.center.x - halfX;
        const float maxX = collider.center.x + halfX;
        const float minZ = collider.center.z - halfZ;
        const float maxZ = collider.center.z + halfZ;
        float enterT = 0.0f;

        if (!IntersectSegmentAabbXZ(
            start, end, minX, maxX, minZ, maxZ, enterT)) {
            continue;
        }

        // 自分の足元の壁判定は無視して、進行方向にある壁だけ拾う
        if (enterT < kWallProbeMinimumHitTime || enterT >= nearestT) {
            continue;
        }

        nearestT = enterT;
        nearestWall = &collider;
    }

    if (hitWall) {
        *hitWall = nearestWall;
    }

    return nearestWall != nullptr;
}

bool Enemy::IsPositionBlockedByWall(const cg2Engine::Vector3& pos) const {
    // 壁コライダーがなければ移動できる扱いにする
    if (!wallColliders_) {
        return false;
    }

    // 敵の半径で当たり判定を作り、壁にめり込む一歩だけを避ける
    const float halfSize = colliderRadius_;
    const float enemyLeft = pos.x - halfSize;
    const float enemyRight = pos.x + halfSize;
    const float enemyBack = pos.z - halfSize;
    const float enemyFront = pos.z + halfSize;

    for (const LevelColliderData& collider : *wallColliders_) {
        // BOX型の壁だけ判定する
        if (!collider.hasCollider || collider.type != "BOX") {
            continue;
        }

        const float halfX = collider.size.x * 0.5f;
        const float halfZ = collider.size.z * 0.5f;

        const float wallLeft = collider.center.x - halfX;
        const float wallRight = collider.center.x + halfX;
        const float wallBack = collider.center.z - halfZ;
        const float wallFront = collider.center.z + halfZ;

        // 敵の四角と壁の四角が重なったら、その位置は使わない
        const bool overlapX = enemyRight > wallLeft && enemyLeft < wallRight;
        const bool overlapZ = enemyFront > wallBack && enemyBack < wallFront;
        if (overlapX && overlapZ) {
            return true;
        }
    }

    return false;
}

cg2Engine::Vector3 Enemy::CalculateChaseDirection(const cg2Engine::Vector3& chaseTarget) const {
    cg2Engine::Vector3 directToTarget = {
        chaseTarget.x - position_.x,
        0.0f,
        chaseTarget.z - position_.z
    };

    const float directDistanceSq =
        directToTarget.x * directToTarget.x +
        directToTarget.z * directToTarget.z;
    if (directDistanceSq <= kMovingDistanceSquared) {
        return { 0.0f, 0.0f, 0.0f };
    }

    cg2Engine::Vector3 routeTarget = chaseTarget;
    const LevelColliderData* blockingWall = nullptr;

    if (IsSegmentBlockedByWall(position_, chaseTarget, &blockingWall) && blockingWall) {
        // 遮っている壁の外側四隅を一時目標にして、最も短く回り込める角を選ぶ
        const float cornerMargin = colliderRadius_ + kCornerClearance;
        const float halfX = blockingWall->size.x * 0.5f + cornerMargin;
        const float halfZ = blockingWall->size.z * 0.5f + cornerMargin;
        const cg2Engine::Vector3 cornerTargets[] = {
            { blockingWall->center.x - halfX, position_.y, blockingWall->center.z - halfZ },
            { blockingWall->center.x - halfX, position_.y, blockingWall->center.z + halfZ },
            { blockingWall->center.x + halfX, position_.y, blockingWall->center.z - halfZ },
            { blockingWall->center.x + halfX, position_.y, blockingWall->center.z + halfZ }
        };

        float bestScore = FLT_MAX;

        for (const cg2Engine::Vector3& cornerTarget : cornerTargets) {
            // 角そのものが壁に近すぎる場合は候補から外す
            if (IsPositionBlockedByWall(cornerTarget)) {
                continue;
            }

            // 自分から角までの道が塞がっている候補は避ける
            if (IsSegmentBlockedByWall(position_, cornerTarget, nullptr, blockingWall)) {
                continue;
            }

            float score = GetDistanceSqXZ(position_, cornerTarget) +
                GetDistanceSqXZ(cornerTarget, chaseTarget);

            // 角からプレイヤーまでがまだ壁越しなら、少し優先度を下げる
            if (IsSegmentBlockedByWall(cornerTarget, chaseTarget, nullptr)) {
                score += kBlockedPathPenalty;
            }

            if (score < bestScore) {
                bestScore = score;
                routeTarget = cornerTarget;
            }
        }
    }

    cg2Engine::Vector3 desired = {
        routeTarget.x - position_.x,
        0.0f,
        routeTarget.z - position_.z
    };

    const float desiredDistanceSq =
        desired.x * desired.x +
        desired.z * desired.z;
    if (desiredDistanceSq <= kMovingDistanceSquared) {
        return { 0.0f, 0.0f, 0.0f };
    }

    const cg2Engine::Vector3 forward = cg2Engine::Normalize(desired);
    const cg2Engine::Vector3 left = { -forward.z, 0.0f, forward.x };
    const cg2Engine::Vector3 right = { forward.z, 0.0f, -forward.x };

    // 斜め方向は一度Vector3にして、Normalizeの型をはっきりさせる
    const cg2Engine::Vector3 diagonalLeft = {
        forward.x * 0.8f + left.x * 0.6f,
        0.0f,
        forward.z * 0.8f + left.z * 0.6f
    };
    const cg2Engine::Vector3 diagonalRight = {
        forward.x * 0.8f + right.x * 0.6f,
        0.0f,
        forward.z * 0.8f + right.z * 0.6f
    };

    // 正面が無理なときに、斜めや横へ逃げる候補を試す
    const cg2Engine::Vector3 candidates[] = {
        forward,
        cg2Engine::Normalize(diagonalLeft),
        cg2Engine::Normalize(diagonalRight),
        left,
        right
    };

    cg2Engine::Vector3 bestDirection = { 0.0f, 0.0f, 0.0f };
    float bestScore = FLT_MAX;

    for (const cg2Engine::Vector3& candidate : candidates) {
        cg2Engine::Vector3 nextPos = position_;
        nextPos.x += candidate.x * moveSpeed_;
        nextPos.z += candidate.z * moveSpeed_;

        // 次の一歩で壁に入る方向は選ばない
        if (IsPositionBlockedByWall(nextPos)) {
            continue;
        }

        // 回り込み先に近づく候補を優先する
        const float score = GetDistanceSqXZ(nextPos, routeTarget);
        if (score < bestScore) {
            bestScore = score;
            bestDirection = candidate;
        }
    }

    return bestDirection;
}

bool Enemy::CheckTargetInSight() const {
    // 敵の目の位置を、視野角と壁による遮断の両方で使う
    const cg2Engine::Vector3 sightOrigin = {
        position_.x,
        position_.y + sightHeight_,
        position_.z
    };

    // 敵の目からプレイヤーの中心へのベクトルを求める
    cg2Engine::Vector3 toTarget = {
        targetPosition_.x - sightOrigin.x,
        targetPosition_.y - sightOrigin.y,
        targetPosition_.z - sightOrigin.z
    };

    const float distance3D = std::sqrt(
        toTarget.x * toTarget.x +
        toTarget.y * toTarget.y +
        toTarget.z * toTarget.z
    );

    const float distanceXZ = std::sqrt(
        toTarget.x * toTarget.x +
        toTarget.z * toTarget.z
    );

    // 距離が短すぎるか射程外なら見えていない
    if (distance3D <= kDetectDistanceEpsilon || distanceXZ > detectRange_) {
        return false;
    }

    // 敵の向きから前方ベクトルを求める
    cg2Engine::Vector3 forward = {
        std::sin(rotation_.y),
        0.0f,
        std::cos(rotation_.y)
    };

    cg2Engine::Vector3 directionXZSource = {
        toTarget.x,
        0.0f,
        toTarget.z
    };
    cg2Engine::Vector3 directionXZ = cg2Engine::Normalize(directionXZSource);
    float dot = DotVector3(forward, directionXZ);
    if (dot > 1.0f) {
        dot = 1.0f;
    }
    if (dot < -1.0f) {
        dot = -1.0f;
    }

    // 水平方向の視野角を超えたら見えていない
    const float horizontalAngle = std::acos(dot);
    if (horizontalAngle > sightHalfAngleRad_) {
        return false;
    }

    // 垂直方向の視野角も判定する
    const float verticalAngle = std::atan2(std::fabs(toTarget.y), distanceXZ);
    if (verticalAngle > sightVerticalHalfAngleRad_) {
        return false;
    }

    // 視野内にいる場合だけ、目からプレイヤーまでの線分と壁の交差を調べる
    if (wallColliders_) {
        for (const LevelColliderData& collider : *wallColliders_) {
            // 有効なBOX型の壁だけが視線を遮る
            if (!collider.hasCollider || collider.type != "BOX") {
                continue;
            }

            // 壁の高さも含めて判定し、低い壁の上を通る視線は遮らない
            if (IntersectSightSegmentAabb(
                sightOrigin, targetPosition_, collider.center, collider.size)) {
                return false;
            }
        }
    }

    // 距離・視野角を満たし、途中に壁がなければプレイヤーが見えている
    return true;
}

float Enemy::GetSightRange() const {
    // 周りを見ない練習用の敵には、視界を表示しない。
    return isPassive_ ? 0.0f : detectRange_;
}

bool Enemy::IsChasing() const {
    return IsInState<ChaseState>();
}
void Enemy::ResolveLeftCollisionWithMap(cg2Engine::Vector3& pos) {
    const float halfSize = tileSize_ * 0.5f;

    // 左へ動いていないときは判定しない
    if (pos.x >= prevPosition_.x) {
        return;
    }

    std::int32_t mapWidth = mapField_->GetWidth();
    std::int32_t mapHeight = mapField_->GetHeight();

    float enemyLeft = pos.x - halfSize;
    float enemyRight = pos.x + halfSize;
    float enemyBack = pos.z - halfSize;
    float enemyFront = pos.z + halfSize;
    float prevLeft = prevPosition_.x - halfSize;

    std::int32_t tileX = static_cast<std::int32_t>(std::floor(enemyLeft / tileSize_));
    if (tileX < 0 || tileX >= mapWidth) {
        return;
    }

    float bestBlockRight = -FLT_MAX;
    bool hit = false;

    for (std::int32_t tileY = 0; tileY < mapHeight; ++tileY) {
        if (mapField_->GetChip(tileX, tileY) != MapChipType::kBlock) {
            continue;
        }

        float centerZ = static_cast<float>(mapHeight - 1 - tileY) * tileSize_;
        float blockBack = centerZ - halfSize;
        float blockFront = centerZ + halfSize;

        if (blockFront <= enemyBack || blockBack >= enemyFront) {
            continue;
        }

        float centerX = static_cast<float>(tileX) * tileSize_;
        float blockLeft = centerX - halfSize;
        float blockRight = centerX + halfSize;

        if (prevLeft >= blockRight && enemyLeft <= blockRight && enemyRight > blockLeft) {
            if (blockRight > bestBlockRight) {
                bestBlockRight = blockRight;
                hit = true;
            }
        }
    }

    if (hit) {
        pos.x = bestBlockRight + halfSize;
    }
}

void Enemy::ResolveRightCollisionWithMap(cg2Engine::Vector3& pos) {
    if (!mapField_) { return; }

    const float halfSize = tileSize_ * 0.5f;

    // 右へ動いていないときは判定しない
    if (pos.x <= prevPosition_.x) {
        return;
    }

    std::int32_t mapWidth = mapField_->GetWidth();
    std::int32_t mapHeight = mapField_->GetHeight();

    float enemyLeft = pos.x - halfSize;
    float enemyRight = pos.x + halfSize;
    float enemyBack = pos.z - halfSize;
    float enemyFront = pos.z + halfSize;
    float prevRight = prevPosition_.x + halfSize;

    std::int32_t tileX = static_cast<std::int32_t>(std::floor((enemyRight + halfSize) / tileSize_));
    if (tileX < 0 || tileX >= mapWidth) {
        return;
    }

    float bestBlockLeft = FLT_MAX;
    bool hit = false;

    for (std::int32_t tileY = 0; tileY < mapHeight; ++tileY) {
        if (mapField_->GetChip(tileX, tileY) != MapChipType::kBlock) {
            continue;
        }

        float centerZ = static_cast<float>(mapHeight - 1 - tileY) * tileSize_;
        float blockBack = centerZ - halfSize;
        float blockFront = centerZ + halfSize;

        if (blockFront <= enemyBack || blockBack >= enemyFront) {
            continue;
        }

        float centerX = static_cast<float>(tileX) * tileSize_;
        float blockLeft = centerX - halfSize;
        float blockRight = centerX + halfSize;

        if (prevRight <= blockLeft && enemyRight >= blockLeft && enemyLeft < blockRight) {
            if (blockLeft < bestBlockLeft) {
                bestBlockLeft = blockLeft;
                hit = true;
            }
        }
    }

    if (hit) {
        pos.x = bestBlockLeft - halfSize;
    }
}

void Enemy::ResolveTopCollisionWithMap(cg2Engine::Vector3& pos) {
    if (!mapField_) { return; }

    // 前へ動いていないときは判定しない
    if (pos.z <= prevPosition_.z) {
        return;
    }

    const float halfSize = tileSize_ * 0.5f;

    float enemyFront = pos.z + halfSize;
    float prevFront = prevPosition_.z + halfSize;

    std::int32_t tileX = static_cast<std::int32_t>(std::floor(pos.x / tileSize_ + 0.5f));
    std::int32_t mapWidth = mapField_->GetWidth();
    std::int32_t mapHeight = mapField_->GetHeight();

    if (tileX < 0 || tileX >= mapWidth) {
        return;
    }

    float bestBlockBack = FLT_MAX;
    bool hit = false;

    for (std::int32_t tileY = 0; tileY < mapHeight; ++tileY) {
        if (mapField_->GetChip(tileX, tileY) != MapChipType::kBlock) {
            continue;
        }

        float centerZ = static_cast<float>(mapHeight - 1 - tileY) * tileSize_;
        float blockBack = centerZ - halfSize;

        if (prevFront <= blockBack && enemyFront >= blockBack) {
            if (blockBack < bestBlockBack) {
                bestBlockBack = blockBack;
                hit = true;
            }
        }
    }

    if (hit) {
        pos.z = bestBlockBack - halfSize;
    }
}

void Enemy::ResolveBottomCollisionWithMap(cg2Engine::Vector3& pos) {
    if (!mapField_) {
        return;
    }

    // 後ろへ動いていないときは判定しない
    if (pos.z >= prevPosition_.z) {
        return;
    }

    const float halfSize = tileSize_ * 0.5f;

    float enemyBack = pos.z - halfSize;
    float prevBack = prevPosition_.z - halfSize;

    std::int32_t tileX = static_cast<std::int32_t>(std::floor(pos.x / tileSize_ + 0.5f));
    std::int32_t mapHeight = mapField_->GetHeight();

    float bestBlockFront = -FLT_MAX;
    bool hit = false;

    for (std::int32_t tileY = 0; tileY < mapHeight; ++tileY) {
        if (mapField_->GetChip(tileX, tileY) != MapChipType::kBlock) {
            continue;
        }

        float centerZ = static_cast<float>(mapHeight - 1 - tileY) * tileSize_;
        float blockFront = centerZ + halfSize;

        if (prevBack >= blockFront && enemyBack <= blockFront) {
            if (blockFront > bestBlockFront) {
                bestBlockFront = blockFront;
                hit = true;
            }
        }
    }

    if (hit) {
        pos.z = bestBlockFront + halfSize;
    }
}

void Enemy::ResolveGroundHeight(cg2Engine::Vector3& pos) {
    // 床が見つかったときだけ、敵の中心を半径分上に置く。
    float groundY = 0.0f;
    if (GetGroundHeight(pos.x, pos.z, groundY)) {
        pos.y = groundY + colliderRadius_;
    }
}

void Enemy::ResolveWallCollision(cg2Engine::Vector3& pos) {
    // 壁コライダーがなければ何もしない
    if (!wallColliders_) {
        return;
    }

    float halfSize = colliderRadius_;

    float enemyLeft = pos.x - halfSize;
    float enemyRight = pos.x + halfSize;
    float enemyBack = pos.z - halfSize;
    float enemyFront = pos.z + halfSize;

    float prevLeft = prevPosition_.x - halfSize;
    float prevRight = prevPosition_.x + halfSize;
    float prevBack = prevPosition_.z - halfSize;
    float prevFront = prevPosition_.z + halfSize;

    for (const LevelColliderData& collider : *wallColliders_) {
        if (!collider.hasCollider || collider.type != "BOX") {
            continue;
        }

        float halfX = collider.size.x * 0.5f;
        float halfZ = collider.size.z * 0.5f;

        float wallLeft = collider.center.x - halfX;
        float wallRight = collider.center.x + halfX;
        float wallBack = collider.center.z - halfZ;
        float wallFront = collider.center.z + halfZ;

        bool overlapX = (enemyRight > wallLeft && enemyLeft < wallRight);
        bool overlapZ = (enemyFront > wallBack && enemyBack < wallFront);
        if (!overlapX || !overlapZ) {
            continue;
        }

        if (prevRight <= wallLeft) {
            pos.x = wallLeft - halfSize;
        } else if (prevLeft >= wallRight) {
            pos.x = wallRight + halfSize;
        } else if (prevFront <= wallBack) {
            pos.z = wallBack - halfSize;
        } else if (prevBack >= wallFront) {
            pos.z = wallFront + halfSize;
        }
    }
}

void Enemy::UpdateRenderOnly() {
    if (waypointMover_.IsInitialized() && !isDead_) {
        // 巡回処理が使う座標と向きを、補正後の値に合わせる。
        waypointMover_.SetScale(scale_);
        waypointMover_.SetRotation(rotation_);
        waypointMover_.SetPosition(position_);

        if (!zombie_) {
            waypointMover_.UpdateTransform();
        }
    }

    if (zombie_ && !isReadyToRemove_) {
        // 骨の姿勢や死亡時の沈み込みを保ち、描画行列だけを更新する。
        zombie_->UpdateTransform();
    }
}

// 移動する箱の判定は敵自身が担当し、シーンに形状の違いを持ち込まない。
bool Enemy::CheckBulletHit(const PlayerBullet& bullet, float& hitTime) const {
    return bullet.CheckHit(GetBulletCollider(), GetPreviousPosition(), hitTime);
}

BulletHitFeedback Enemy::ApplyBulletHit(const PlayerBullet& bullet, float hitTime) {
    const BoxCollider hitBox = GetBulletCollider(hitTime);
    const cg2Engine::Vector3& velocity = bullet.GetVelocity();
    auto surface = Collision::GetBoxSurfaceContact(bullet.GetCollider().center, hitBox,
        { -velocity.x, -velocity.y, -velocity.z });
    // 命中時の面を現在の敵の位置へ移し、そのフレームのモデルに埋まらないようにする。
    surface.position.x += position_.x - hitBox.center.x;
    surface.position.y += position_.y - hitBox.center.y;
    surface.position.z += position_.z - hitBox.center.z;
    OnHit(surface, bullet.GetLaunchPosition());
    return {};
}
