#pragma once
#include <cstdint>
#include "../../Engine/Utils/ObjectPool.h"
#include "../Collision/IBulletTarget.h"

#include <memory>
#include <vector>

#include "../../Engine/Math/Math.h"
#include "../Collision/Collision.h"
#include "../Common/HitStagger.h"
#include "BossCharge.h"

namespace cg2Engine {
class Camera;
class Object3d;
class Object3dCommon;
class ParticleSystem;
} // cg2Engine 名前空間の終わり
struct LevelColliderData;

class Boss : public IBulletTarget {
public:
    // 通常の敵と同じ保管領域へ、演出を終えた破片の描画オブジェクトを返す。
    void SetFragmentPool(std::shared_ptr<cg2Engine::ObjectPool<cg2Engine::Object3d>> pool) { fragmentPool_ = std::move(pool); }
    // Object3dの解放をcpp側で行えるようにする
    ~Boss() override;

    // ボスを初期化して、Blenderで置いた位置と大きさを反映する
    void Initialize(
        cg2Engine::Object3dCommon* object3dCommon,
        cg2Engine::Camera* camera,
        const cg2Engine::Vector3& position,
        const cg2Engine::Vector3& rotation,
        const cg2Engine::Vector3& scale);

    // プレイヤーを追跡し、予備動作・攻撃・硬直・撃破演出を更新する
    void Update(const cg2Engine::Vector3& targetPosition, bool canAttack);

    // デバッグ中は行動時間を進めず、描画用の行列だけ更新する
    void UpdateRenderOnly();

    // ステージの壁を参照して、追跡中の壁抜けを防ぐ
    void SetWallColliders(const std::vector<LevelColliderData>* walls) { wallColliders_ = walls; }
    // 飛び散った破片が、実際の床に着地するよう当たり判定を共有する。
    void SetFloorColliders(const std::vector<LevelColliderData>* floors) { floorColliders_ = floors; }
    // 飛んでいる破片から血を垂らすため、シーンの血しぶき用パーティクルを共有する。
    void SetBloodParticleSystem(cg2Engine::ParticleSystem* particleSystem) { bloodParticleSystem_ = particleSystem; }

    // 予告円と着地エフェクトに使う攻撃範囲を返す
    bool IsWindingUp() const { return !isDead_ && action_ == Action::kWindup; }
    bool IsImpactFrame() const { return !isDead_ && impactThisFrame_; }
    const cg2Engine::Vector3& GetAttackCenter() const { return attackCenter_; }
    float GetAttackRadius() const { return attackRadius_; }

    // 着地と突進の命中を調べ、突進は1回につき一度だけ当てる。
    bool IsAttackHit(const SphereCollider& target);

    // 溜めている1秒間だけ、床へ突進経路の予告を描く。
    void DrawAttackWarning();

    // 弾との判定と被弾の結果を、通常の敵と同じ入口から扱う。
    bool CheckBulletHit(const PlayerBullet& bullet, float& hitTime) const override;
    BulletHitFeedback ApplyBulletHit(const PlayerBullet& bullet, float hitTime) override;

    // ボスモデルを描画する
    void Draw();

    // ボスの当たり判定を返す
    SphereCollider GetCollider() const;

    // 弾が当たった時にHPを減らす
    void OnHit();

    // 現在HPを返す
    std::int32_t GetHp() const { return hp_; }

    // 最大HPを返す
    std::int32_t GetMaxHp() const { return maxHp_; }

    // 撃破済みかを返す
    bool IsDead() const override { return isDead_; }
    // 膨張しきったフレームだけ、外側の血しぶきやカメラ揺れを発生させる。
    bool IsDeathBurstFrame() const { return isDead_ && deathTimer_ == kDeathBurstFrame; }

    // 撃破演出が終わり、削除してよいかを返す
    bool IsReadyToRemove() const { return isReadyToRemove_; }

private:
    // 状態クラスへは計算用の姿勢だけを渡し、内部データは非公開のままにする。
    struct DrawPose { cg2Engine::Vector3 position; cg2Engine::Vector3 rotation; cg2Engine::Vector3 scale; };
    class ActionBehavior;
    class ChaseBehavior;
    class ChargeBehavior;
    class WindupBehavior;
    class RecoveryBehavior;
    const ActionBehavior& SelectActionBehavior() const;

    static constexpr std::int32_t kDeathBurstFrame = 70;
    // 爆発後は通常の敵と同じく、1.2秒で縮み始めて2.2秒で破片が消える。
    static constexpr std::int32_t kFragmentShrinkStartFrames = 72;
    static constexpr std::int32_t kFragmentLifeFrames = 132;
    static constexpr std::int32_t kDeathDuration = kDeathBurstFrame + kFragmentLifeFrames;
    void UpdateDeathEffect();
    void SpawnDeathFragments();
    bool FindFragmentFloor(const cg2Engine::Vector3& position, float previousHeight, float& floorY) const;
    // 破片の位置から血の粒を出す。着地時は横へ広がるしぶきにする。
    void EmitFragmentBlood(const cg2Engine::Vector3& position, float size, std::int32_t count, bool splash);

    // 巨大ゾンビは追跡、溜め、攻撃後の隙を順に繰り返す
    enum class Action { kChase, kWindup, kCharge, kRecovery };

    // 壁の手前で移動を止め、壁に沿って進めるようにする
    void MoveTowards(const cg2Engine::Vector3& targetPosition);

    // 攻撃を開始した時点で狙う場所を固定し、回避できるようにする
    void BeginAttack(const cg2Engine::Vector3& targetPosition);

    // 遠距離では経路を固定し、予告後に高速で直進する。
    bool BeginCharge(const cg2Engine::Vector3& targetPosition);
    BossCharge charge_;
    std::int32_t chargeCooldown_ = 0; // 突進を連続して繰り返さないための待ち時間。
    bool chargeRecovery_ = false; // 突進後は反撃できる隙を少し長くする。
    std::unique_ptr<cg2Engine::Object3d> chargeWarning_;

    Action action_ = Action::kChase; // 現在の行動
    std::int32_t actionTimer_ = 0; // 現在の行動の経過フレーム
    HitStagger hitStagger_;
    std::int32_t attackCount_ = 0; // 3回に1回、周囲への踏みつけを行う
    bool stompAttack_ = false; // 周囲への踏みつけか
    bool impactThisFrame_ = false; // 着地した1フレームだけ有効
    cg2Engine::Vector3 attackCenter_{}; // 予告と命中判定で共有する中心
    float attackRadius_ = 0.0f; // 予告と命中判定で共有する半径
    float walkPhase_ = 0.0f; // 重い歩行の揺れに使う位相
    float moveSpeed_ = 0.085f; // 追跡を少し速くして、距離を取り続けにくくする。
    const std::vector<LevelColliderData>* wallColliders_ = nullptr; // シーン所有の壁
    const std::vector<LevelColliderData>* floorColliders_ = nullptr;

    // ボスの3Dモデル本体
    std::unique_ptr<cg2Engine::Object3d> object_;
    cg2Engine::Object3dCommon* object3dCommon_ = nullptr;
    cg2Engine::Camera* camera_ = nullptr;

    // 現在位置
    cg2Engine::Vector3 position_ = { 0.0f, 0.0f, 0.0f };

    // 回転
    cg2Engine::Vector3 rotation_ = { 0.0f, 0.0f, 0.0f };

    // Blenderから読み込んだ元の拡大率
    cg2Engine::Vector3 baseScale_ = { 1.0f, 1.0f, 1.0f };

    // ボスの現在HP。初期化時に最大HPと同じ値へ戻す。
    std::int32_t hp_ = 60;

    // 最大HPを60にして、攻撃に耐えられる回数を増やす。
    std::int32_t maxHp_ = 60;

    // 球コライダーの半径
    float colliderRadius_ = 3.0f;

    // 撃破済みか
    bool isDead_ = false;

    // 撃破演出が終わったか
    bool isReadyToRemove_ = false;

    // 撃破演出の経過フレーム
    std::int32_t deathTimer_ = 0;

    // 通常の敵と同じく、ボスのOBJを小さくした破片を飛ばし、跳ねてから縮めて消す。
    struct DeathFragment {
        cg2Engine::ObjectPool<cg2Engine::Object3d>::Handle object;
        cg2Engine::Vector3 position{};
        cg2Engine::Vector3 velocity{};
        cg2Engine::Vector3 rotation{};
        cg2Engine::Vector3 spin{};
        cg2Engine::Vector3 scale{};
        float bloodSize = 0.0f; // 0なら血を垂らさない細かい欠片
        std::int32_t trailTimer = 0;     // 次に血の粒を出すまでのフレーム
        bool hasSplashed = false;
        bool landed = false;
    };
    cg2Engine::ParticleSystem* bloodParticleSystem_ = nullptr;
    std::vector<DeathFragment> deathFragments_;
    std::shared_ptr<cg2Engine::ObjectPool<cg2Engine::Object3d>> fragmentPool_;
};
