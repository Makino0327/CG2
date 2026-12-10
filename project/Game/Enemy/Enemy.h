#pragma once
#include "../collision/IBulletTarget.h"

#include <array>
#include <memory>
#include <optional>
#include <vector>

#include "../../engine/3d/obj3d/DebugLine3D.h"
#include "../../engine/3d/obj3d/Object3d.h"
#include "../../engine/math/Math.h"
#include "../collision/Collision.h"
#include "../common/HitStagger.h"
#include "../common/WaypointMover.h"
#include "../map/MapChipField.h"
#include "../../scene/LevelLoader.h"
#include "../../engine/utils/ObjectPool.h"

namespace CG2Engine {
class Object3dCommon;
class ParticleSystem;
} // CG2Engine 名前空間の終わり
class BloodPool;

class Enemy : public IBulletTarget
{
public:
    // 同じシーンの敵やボスで、死亡演出の描画リソースを使い回す。
    void SetFragmentPool(std::shared_ptr<CG2Engine::ObjectPool<CG2Engine::Object3d>> pool) { fragmentPool_ = std::move(pool); }
    // 描画の初期化前から巡回状態を持たせ、音の通知も受け取れるようにする。
    Enemy();

    // 弾との判定と被弾処理を、共通の対象インターフェースから実行する。
    bool CheckBulletHit(const PlayerBullet& bullet, float& hitTime) const override;
    BulletHitFeedback ApplyBulletHit(const PlayerBullet& bullet, float hitTime) override;

    // 敵を初期化する
    void Initialize(CG2Engine::Object3dCommon* object3dCommon, CG2Engine::Camera* camera, const CG2Engine::Vector3& position);

    // 敵を更新する
    void Update();

    // 敵を描画する
    void Draw();

    // 位置を設定する
    void SetPosition(const CG2Engine::Vector3& position);

    // 現在位置を取得する
    CG2Engine::Vector3 GetWorldPosition() const;

    // 当たり判定を取得する
    SphereCollider GetCollider() const;

    // 弾には、球からはみ出す立方体の角も含めた箱の判定を使う。
    BoxCollider GetBulletCollider(float frameTime = 1.0f) const;
    // 弾と敵が同時に動く場合の判定へ、移動前の位置を渡す。
    const CG2Engine::Vector3& GetPreviousPosition() const { return prevPosition_; }

    // 銃弾とナイフのダメージを受け、命中面から血しぶきを出して攻撃元を向く。
    void OnHit(const SurfaceContact& hitSurface, const CG2Engine::Vector3& attackOrigin);
    bool IsStaggering() const { return hitStagger_.IsActive(); }

    // グレネードの爆発範囲へ入った敵を即死させる
    void OnExplosionHit();

    // シーンが所有する血しぶき用パーティクルを設定する
    void SetBloodParticleSystem(CG2Engine::ParticleSystem* particleSystem) {
        bloodParticleSystem_ = particleSystem;
    }

    // 現在HPを返す
    int GetHp() const { return hp_; }

    // 撃破済みかを返す
    bool IsDead() const override { return isDead_; }

    // チュートリアルの練習用の敵は、その場に立ったまま見たり聞いたり攻撃したりしない。
    void SetPassive(bool passive) { isPassive_ = passive; }
    bool IsPassive() const { return isPassive_; }
    // チュートリアルで、どのステップの敵かを覚えておく。通常の敵は-1。
    void SetTutorialStep(int step) { tutorialStep_ = step; }
    int GetTutorialStep() const { return tutorialStep_; }

    // 撃破後の最初の呼び出しだけドロップを許可する。
    bool ConsumeDeathDrop();

    // タイトルの固定カメラでは、倒れた後に床へ沈む演出を選ぶ。
    enum class CorpseMode { LeaveOnFloor, Sink };
    void SetCorpseMode(CorpseMode mode) { corpseMode_ = mode; }
    bool IsReadyToRemove() const;
    // 床に残す血だまりを、一度だけ作ってシーンへ渡す。
    std::unique_ptr<BloodPool> TakeCorpseBloodPool();

    // 銃声などの音を聞いたときに音のした方向へ振り向き、その位置まで調べに行かせる
    void OnHearSound(const CG2Engine::Vector3& soundPosition);

    // 発電機の音を聞き、本体の周囲にある歩ける位置へ向かう
    void OnHearGenerator(const CG2Engine::Vector3& center, const CG2Engine::Vector3& size,
        const std::vector<CG2Engine::Vector3>& reservedPositions);

    // 他の敵と停止地点を共有しないため、現在の目的地を返す
    bool GetGeneratorDestination(CG2Engine::Vector3& destination) const;

    // 追跡対象の位置を設定する
    void SetTargetPosition(const CG2Engine::Vector3& targetPosition);
    void SetWaypoints(const std::vector<CG2Engine::Vector3>& waypoints);

    // 重なり解消用の半径を返す
    float GetBodyRadius() const { return bodyRadius_; }

    // マップ情報を設定する
    void SetMap(const MapChipField* mapField, float tileSize);
    bool IsTargetInSight() const { return isTargetInSight_; }

    // ミニマップに視界の扇形を描くための向き・距離・追跡中か。
    float GetFacingYaw() const { return rotation_.y; }
    float GetSightRange() const;
    bool IsChasing() const;

    // 床コライダーを設定する
    void SetFloorColliders(const std::vector<LevelColliderData>* floorColliders) {
        floorColliders_ = floorColliders;
    }
    // 壁コライダーを設定する
    void SetWallColliders(const std::vector<LevelColliderData>* wallColliders) {
        wallColliders_ = wallColliders;
    }

    // シーン側で接続情報まで構築したNavMeshを、読み取り専用で共有する。
    void SetNavMesh(const LevelNavMeshData* navMesh);

    // 配置用Emptyの足元から、床・壁・NavMeshを確認して敵の中心座標を求める。
    bool TryGetReinforcementPosition(const CG2Engine::Vector3& marker, CG2Engine::Vector3& position) const;

    // デバッグカメラ用に描画だけ更新する
    void UpdateRenderOnly();
private:
    // 状態クラスを非公開にし、遷移の判断と処理をEnemyの内部へ閉じ込める。
    class State;
    class ChaseState;
    class GeneratorState;
    class LookAroundState;
    class HearTurnState;
    class InvestigateState;
    class ReturnToPatrolState;
    class PatrolState;

    // 状態は共有し、敵ごとのタイマーや目的地はEnemy側に保持する。
    template<class T> static const State& GetState();
    template<class T> bool IsInState() const;
    void ChangeState(const State& nextState);
    void ResetNavigation();
    // 到達できる発電機の停止地点を探す。遷移するかどうかは状態側が決める。
    bool TryFindGeneratorDestination(const CG2Engine::Vector3& center, const CG2Engine::Vector3& size,
        const std::vector<CG2Engine::Vector3>& reservedPositions);
    const State* state_ = nullptr; // 現在の状態の仮想関数を通して行動する。

    // 左方向のマップ衝突を解決する
    void ResolveLeftCollisionWithMap(CG2Engine::Vector3& pos);

    // 右方向のマップ衝突を解決する
    void ResolveRightCollisionWithMap(CG2Engine::Vector3& pos);

    // 前方向のマップ衝突を解決する
    void ResolveTopCollisionWithMap(CG2Engine::Vector3& pos);

    // 後方向のマップ衝突を解決する
    void ResolveBottomCollisionWithMap(CG2Engine::Vector3& pos);

    // 床コライダーから接地高さを求める
    void ResolveGroundHeight(CG2Engine::Vector3& pos);

    // 壁コライダーとの衝突を解決する
    void ResolveWallCollision(CG2Engine::Vector3& pos);
    bool CheckTargetInSight() const;

    // 指定位置に移動したとき壁と重なるか調べる
    bool IsPositionBlockedByWall(const CG2Engine::Vector3& pos) const;

    // 始点から終点までの直線が壁に遮られるかを調べる
    bool IsSegmentBlockedByWall(
        const CG2Engine::Vector3& start,
        const CG2Engine::Vector3& end,
        const LevelColliderData** hitWall,
        const LevelColliderData* ignoredWall = nullptr) const;

    // 壁の角を一時目標にして追跡方向を決める
    CG2Engine::Vector3 CalculateChaseDirection(const CG2Engine::Vector3& chaseTarget) const;

    // NavMesh上の経路から追跡方向を決める
    CG2Engine::Vector3 CalculateNavMeshChaseDirection(const CG2Engine::Vector3& chaseTarget);

    // 指定位置が乗っているNavMesh三角形を探す
    int FindNavMeshTriangle(const CG2Engine::Vector3& position) const;

    // NavMesh上で開始三角形から目標三角形までの経路を探す
    bool FindNavMeshPath(int startTriangle, int goalTriangle, std::vector<int>& outPath) const;

    // NavMesh三角形の中心位置を返す
    CG2Engine::Vector3 GetNavMeshTriangleCenter(int triangleIndex) const;

    // 死亡時の大きな血しぶきと破片を開始する
    void StartDeathEffect();

    // 死亡時の大きな血しぶきを敵の中心から発生させる
    void EmitDeathBurst();

    // 飛んでいる敵の破片を更新する
    void UpdateDeathFragments();

    // 指定したXZ座標にある床の高さを取得する
    bool GetGroundHeight(float x, float z, float& groundY) const;
private:
    HitStagger hitStagger_;
    // 敵の移動と描画を管理する
    WaypointMover waypointMover_;

    // 現在位置
    CG2Engine::Vector3 position_ = { 0.0f, 0.5f, 0.0f };

    // 回転
    CG2Engine::Vector3 rotation_ = { 0.0f, 0.0f, 0.0f };

    // 拡大率
    CG2Engine::Vector3 scale_ = { 1.0f, 1.0f, 1.0f };

    // 球コライダーの半径
    float colliderRadius_ = 1.0f;

    // 撃破フラグ
    bool isDead_ = false;
    bool isPassive_ = false;
    int tutorialStep_ = -1;
    bool deathDropConsumed_ = false; // 死亡演出中に同じ敵から二重に落とさない。

    // 敵の現在HP
    int hp_ = 3;

    // 敵の最大HP
    int maxHp_ = 3;

    // シーンで共有する血しぶき用パーティクル
    CG2Engine::ParticleSystem* bloodParticleSystem_ = nullptr;

    // 追跡対象の位置
    CG2Engine::Vector3 targetPosition_ = { 0.0f, 0.0f, 0.0f };

    // 移動速度
    float moveSpeed_ = 0.1f;

    // 敵同士の重なり解消に使う半径
    float bodyRadius_ = 1.0f;

    // 前フレームの位置
    CG2Engine::Vector3 prevPosition_ = { 0.0f, 0.5f, 0.0f };

    // マップデータへの参照
    const MapChipField* mapField_ = nullptr;

    // 1マスの大きさ
    float tileSize_ = 2.0f;

    // 床コライダー一覧
    const std::vector<LevelColliderData>* floorColliders_ = nullptr;

    // 壁コライダー一覧
    const std::vector<LevelColliderData>* wallColliders_ = nullptr;

    // 敵AIが使うNavMesh
    const LevelNavMeshData* navMesh_ = nullptr;

    // 現在使っているNavMesh経路
    std::vector<int> navMeshPath_;

    // NavMesh経路を再計算するまでの残りフレーム
    int navMeshPathRefreshTimer_ = 0;

    // NavMesh追跡中の進行方向をなめらかにするために保存する
    CG2Engine::Vector3 navMeshSmoothedDirection_ = { 0.0f, 0.0f, 0.0f };

    // 視認できる距離
    float detectRange_ = 12.0f;
    float sightHalfAngleRad_ = 0.785398163f;
    // 上下の半角は45度にして、tan()の暴走を防ぐ
    float sightVerticalHalfAngleRad_ = 0.785398163f;
    float sightHeight_ = 1.0f;

    // 視認の結果は状態とは分けて保存し、発見・見失いの通知に使う。
    bool isTargetInSight_ = false;

    // 視認できたフレームだけ更新する、最後に見たプレイヤーの位置
    CG2Engine::Vector3 lastSeenPosition_ = { 0.0f, 0.0f, 0.0f };

    // 見失ってから、最後に見た位置へ向かっている経過フレーム
    int lostSightSearchTimer_ = 0;

    // 到達できない場所を追い続けないための移動上限時間（60FPSで10秒）
    int lostSightSearchMaxFrames_ = 600;

    // 最後に見た位置へ到着したとみなすXZ平面上の距離
    float lastSeenReachDistance_ = 0.4f;

    // 見失ったあと、その場で周囲を見る残りフレーム
    int lostSightLookTimer_ = 0;

    // 到着後に周囲を探す時間（60FPSで2秒）
    int lostSightLookDuration_ = 120;

    // 周囲を探し始めた瞬間の向き
    float lostSightLookStartYaw_ = 0.0f;

    // 聞こえた音の位置
    CG2Engine::Vector3 heardSoundPosition_ = { 0.0f, 0.0f, 0.0f };

    // 音の方向を向いて警戒している残りフレーム(0なら通常状態)
    int hearingTimer_ = 0;

    // 音の方向へ振り向くときの旋回速度(ラジアン/フレーム)
    float hearingTurnSpeed_ = 0.12f;

    // 音のした位置へ向かっている経過フレーム
    int soundSearchTimer_ = 0;
    // 振り向いてから歩き出すまでのフレーム
    int hearingTurnFrames_ = 20;
    // 到達できない音の位置を追い続けないための上限（60FPSで10秒）
    int soundSearchMaxFrames_ = 600;
    // 音のした位置へ到着したとみなす距離
    float soundReachDistance_ = 1.2f;

    // 発電機の周囲へ移動し、到着後はその場で停止する
    bool hasReachedGenerator_ = false;
    CG2Engine::Vector3 generatorSoundPosition_{};
    CG2Engine::Vector3 generatorApproachPosition_{};
    int generatorApproachRetryTimer_ = 0; // 到達可能な場所がない場合の再検索間隔

    // 敵OBJを再利用した破片1個分の情報
    struct DeathFragment {
        // 破片として描画する3Dオブジェクト
        CG2Engine::ObjectPool<CG2Engine::Object3d>::Handle object;

        // 現在位置
        CG2Engine::Vector3 position = { 0.0f, 0.0f, 0.0f };

        // 現在の回転
        CG2Engine::Vector3 rotation = { 0.0f, 0.0f, 0.0f };

        // 移動速度
        CG2Engine::Vector3 velocity = { 0.0f, 0.0f, 0.0f };

        // 回転速度
        CG2Engine::Vector3 angularVelocity = { 0.0f, 0.0f, 0.0f };

        // 破片の大きさ
        CG2Engine::Vector3 scale = { 0.25f, 0.25f, 0.25f };

        // 床に落ちて停止したか
        bool isLanded = false;
    };

    // 死亡時に飛ばす破片
    std::array<DeathFragment, 7> deathFragments_;
    std::shared_ptr<CG2Engine::ObjectPool<CG2Engine::Object3d>> fragmentPool_;

    // 破片生成に使用する描画共通情報
    CG2Engine::Object3dCommon* object3dCommon_ = nullptr;

    // 破片へ設定するカメラ
    CG2Engine::Camera* camera_ = nullptr;

    // 死亡演出の経過時間
    float deathEffectTimer_ = 0.0f;
    CorpseMode corpseMode_ = CorpseMode::LeaveOnFloor;
    std::optional<CG2Engine::Vector3> pendingCorpseBloodPosition_;

    // 死亡演出終了後、削除可能になったか
    bool isReadyToRemove_ = false;

    // ---- ゾンビの見た目 ----
    // SWATと同じ骨のゾンビを描き、移動・待機・攻撃・被弾・死亡の動きを再生する。
    enum class ZombieMotion { None, Idle, Walk, Death };
    void UpdateZombieBody(bool advanceAnimation);
    void PlayZombieMotion(ZombieMotion motion);
    std::unique_ptr<CG2Engine::Object3d> zombie_;
    ZombieMotion zombieMotion_ = ZombieMotion::None;
    int zombieAttackCooldown_ = 0; // つかみかかりを連続で出さないための待ちフレーム。

public:
    // ゾンビのモデルと動きを、読み込み画面で先に読み込んでおく。
    static void PreloadZombieAssets();
};
