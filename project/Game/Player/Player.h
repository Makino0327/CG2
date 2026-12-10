#pragma once
#include <cstdint>
#include "KnifeSwing.h"
#include "ShotgunPump.h"
#include "DodgeRoll.h"
#define NOMINMAX
// Windowsのヘッダーを読み込むため、NOMINMAXの後に置く。
#include "HeldWeapon.h"

#include <memory>
#include <array>
#include <optional>
#include <string_view>
#include <vector>

#include "../../Engine/Graphics3D/Object3d/Object3d.h"
#include "../../Engine/Input/Input.h"
#include "../Common/BloodPool.h"
#include "../Map/MapChipField.h"
#include "../Camera/Camera.h"
#include "../Collision/Collision.h"
#include "PlayerBullet.h"
#include "PlayerGrenade.h"
#include "Gun.h"
#include "../../Engine/Utils/ObjectPool.h"

#include "../../Scene/LevelLoader.h"

namespace cg2Engine {
class ParticleSystem;
} // cg2Engine 名前空間の終わり

class Player {
public:
    // 生成時は通常状態から始め、操作と死亡の振る舞いを状態へ委譲する。
    Player();
    // プレイヤーが使う攻撃方法
    enum class AttackMode {
        kGun,
        kAssaultRifle,
        kShotgun,
        kKnife,
    };
    void Initialize(
        cg2Engine::Object3dCommon* object3dCommon,
        cg2Engine::Input* input,
        cg2Engine::ParticleSystem* particleSystem);
    // 本編の読み込みでは、アニメーションを1段階ずつ準備して描画へ戻る。
    void BeginInitialize(cg2Engine::Object3dCommon* common, cg2Engine::Input* input, cg2Engine::ParticleSystem* particles);
    bool ContinueInitialize();

    void Update(cg2Engine::Camera* camera);
    // 展示中は操作入力を使わず、通常と同じ移動・被弾・アニメーションを進める。
    void UpdateDemo(cg2Engine::Camera* camera, const cg2Engine::Vector3& movement, const cg2Engine::Vector3* aimTarget = nullptr, bool shoot = false);
    // クリアデモの次の周回に、弾薬や命中率を持ち越さない。
    void ResetDemoShooting();
    // 再開のクリックを射撃へ持ち越さず、ボタンを離してから次の発砲を受け付ける。
    void SuppressFireUntilRelease() { suppressFireUntilRelease_ = input_ && input_->PushMouseLeft(); }

    void Draw();
    // 床の後に描き、半透明の縁を床の色と混ぜる。
    void DrawBloodPool();

    // マップ情報とタイルサイズを設定する
    void SetMap(MapChipField* mapField, float tileSize) {
        mapField_ = mapField;
        tileSize_ = tileSize;
    }

    // Blender JSON から読んだ床コライダー一覧を受け取る
    void SetFloorColliders(const std::vector<LevelColliderData>* floorColliders) {
        floorColliders_ = floorColliders;
    }

    // プレイヤーの座標を返す
    cg2Engine::Vector3 GetWorldPosition() const;

    // 近接攻撃演出などでプレイヤーの座標を直接設定する
    void SetPosition(const cg2Engine::Vector3& position);

    // プレイヤーの当たり判定を返す
    SphereCollider GetCollider() const;

    // 攻撃元から離れる方向へ吹き飛ばし、実際に被弾した場合だけ真を返す。
    bool OnHit(const cg2Engine::Vector3& attackerPosition);

    // 床と壁を確認しながらノックバックで移動する。
    void MoveWithCollision(const cg2Engine::Vector3& movement);

    // 弾の所有コンテナは公開せず、判定に必要な情報だけを読み取らせる。
    size_t GetBulletCount() const { return bullets_.size(); }
    const PlayerBullet* GetBullet(size_t index) const {
        return index < bullets_.size() ? bullets_[index].get() : nullptr;
    }
    // 命中記録と弾の停止をまとめる。木箱への命中は命中率に数えない。
    void ResolveBulletHit(size_t index, float hitTime, bool countAsShotHit);
    // 判定後の壁への命中確定と軌跡生成を、弾の所有者から実行する。
    void FinishBulletUpdate(size_t index);

    // マウスが重なる敵を調べるため、発射直前の当たり判定を受け取る。
    void SetBulletAimTargets(const std::vector<BoxCollider>& boxes,
        const std::vector<SphereCollider>& spheres) {
        bulletAimBoxes_ = boxes;
        bulletAimSpheres_ = spheres;
    }

    // グレネード爆発によるカメラシェイク要求を一度だけ返す
    bool ConsumeGrenadeShakeRequest();

    // 未処理のグレネード爆発位置をSceneへまとめて渡す
    std::vector<cg2Engine::Vector3> ConsumeGrenadeExplosions();

    // 弾を撃った位置をSceneへまとめて渡す
    std::vector<cg2Engine::Vector3> ConsumeBulletShockwavePositions();

    // Sceneが所有する煙用の通常アルファパーティクルを設定する
    void SetGrenadeSmokeParticleSystem(cg2Engine::ParticleSystem* particleSystem) {
        grenadeSmokeParticleSystem_ = particleSystem;
    }

    // 敵と共有する、発光しない血しぶき用パーティクルを受け取る。
    void SetBloodParticleSystem(cg2Engine::ParticleSystem* particleSystem) {
        bloodParticleSystem_ = particleSystem;
    }

    // プレイヤーの現在HPを返す
    std::int32_t GetHp() const { return hp_; }
    // 体力の減り具合に応じた画面演出で使う最大HPを返す。
    std::int32_t GetMaxHp() const { return maxHp_; }

    // プレイヤーが消えたかを返す
    bool IsDead() const;

    // 回避ローリングの最中かを返す。
    bool IsRolling() const { return dodgeRoll_.IsActive(); }

    // その場で倒れる動作を開始し、最後の姿勢を保持する。
    void Die();

    // 現在の攻撃方法を返す
    AttackMode GetAttackMode() const { return attackMode_; }

    // 弾UIとリロードで使う選択中の銃を返す
    AttackMode GetSelectedGunMode() const { return selectedGunMode_; }

    // 手持ち中や投擲直後に、同じ左クリックで斬撃が出るのを防ぐ。
    bool IsMeleeMode() const {
        return attackMode_ == AttackMode::kKnife &&
            !grenadeEquipped_ && !suppressFireUntilRelease_;
    }

    // 刃が正面を横切ったフレームにだけ、命中判定の向きをシーンへ渡す。
    std::optional<cg2Engine::Vector3> ConsumeKnifeImpactDirection();

    // 現在の武器に残っている弾数を返す
    std::int32_t GetCurrentAmmo() const;

    // UIへ、まだ投げていないグレネードの残数を渡す。
    std::int32_t GetGrenadeCount() const { return grenadeCount_; }
    // グレネードを手に持ち、左クリックで投げられる状態か。
    bool IsGrenadeEquipped() const { return grenadeEquipped_; }

    // 着地予想を描く位置。床に到達しない場合は空になる。
    const std::optional<cg2Engine::Vector3>& GetGrenadeLandingPreview() const { return grenadeLandingPreview_; }
    // 手元から着地までに通る座標を描画へ渡す。
    const std::vector<cg2Engine::Vector3>& GetGrenadeTrajectoryPreview() const { return grenadeTrajectoryPreview_; }

    // ポーズやリスポーンに入るときは、手持ちと着地予想を解除する。
    void CancelGrenadeAim() {
        grenadeEquipped_ = false;
        grenadeLandingPreview_.reset();
        grenadeTrajectoryPreview_.clear();
    }
    // チュートリアルでは残数を減らさず、何度でも投げられるようにする。
    void SetUnlimitedGrenades(bool unlimited) { unlimitedGrenades_ = unlimited; }
    bool HasUnlimitedGrenades() const { return unlimitedGrenades_; }

    // 現在の武器の最大弾数を返す
    std::int32_t GetCurrentMaxAmmo() const;

    // 拾った弾を種類ごとの予備弾に追加する。
    void AddReserveAmmo(AttackMode weapon, std::int32_t rounds);
    // 選択中の銃が管理する予備弾数を返す。
    std::int32_t GetCurrentReserveAmmo() const;
    // チュートリアル用。ハンドガンは予備弾を減らさず、何度でもリロードできる。
    void SetUnlimitedHandgunReserve(bool unlimited) { guns_[0]->SetUnlimitedReserve(unlimited); }
#ifdef _DEBUG
    bool HasDebugUnlimitedAmmo() const { return GetSelectedGun().HasDebugUnlimitedAmmo(); }
#endif

    // このフレームに発砲したかを返す(銃声の発生検知用)
    bool HasFiredThisFrame() const { return firedThisFrame_; }
    size_t GetShotCount() const { return shotHits_.size(); }
    size_t GetHitShotCount() const { return hitShotCount_; }

    // Sceneへ銃口の短い発射光の位置と強度を渡す。
    const cg2Engine::Vector3& GetMuzzleLightPosition() const { return muzzleLightPosition_; }
    float GetMuzzleLightIntensity() const;

    // 銃声が敵に届く範囲の半径を返す
    float GetGunshotSoundRange() const { return gunshotSoundRange_; }

    // 現在リロード中かどうかを返す
    bool IsReloading() const { return GetSelectedGun().IsReloading(); }

    // リロードの残りフレームを返す
    std::int32_t GetReloadTimer() const { return GetSelectedGun().GetReloadTimer(); }

    // プレイヤーを復活させる
    void Respawn();

    // Blender JSON から読んだ壁コライダー一覧を受け取る
    void SetWallColliders(const std::vector<LevelColliderData>* wallColliders) {
        wallColliders_ = wallColliders;
    }

    // デバッグカメラ確認用に描画行列だけ更新する。
    void UpdateRenderOnly();

    // Blenderから読んだプレイヤー開始位置を保存する
    void SetSpawnPosition(const cg2Engine::Vector3& spawnPosition) {
        spawnPosition_ = spawnPosition;
        translate_ = spawnPosition;
    }

private:
    // 命中記録は弾の命中処理からだけ更新し、散弾の二重計上を防ぐ。
    void RecordShotHit(const PlayerBullet& bullet);

    // 公式モデルのモーションを操作状態に合わせて選ぶ。
    enum class Motion : size_t {
        kIdle, kRun, kRunBack, kRunLeft, kRunRight,
        kAimIdle, kAimRun, kAimBack, kAimLeft, kAimRight,
        kKnifeIdle, kKnifeRun, kKnifeBack, kKnifeLeft, kKnifeRight,
        kKnifeWalk, kKnifeWalkBack, kKnifeWalkLeft, kKnifeWalkRight,
        kRifleAimIdle, kRifleAimRun, kRifleAimBack, kRifleAimLeft, kRifleAimRight,
        kShotgunAimIdle, kShotgunAimRun, kShotgunAimBack, kShotgunAimLeft, kShotgunAimRight,
        kRollForward, kRollBack, kRollLeft, kRollRight,
        kDeath,
        kCount
    };

    // モーションは初期化時に読み込み、毎フレームのファイルアクセスを避ける。
    void PrepareAimingAnimations();
    void CreateArmedLocomotion(size_t direction, Motion idleMotion, Motion firstMotion, float timeScale);
    void CreateKnifeWalkMotion(cg2Engine::Animation motion, size_t direction, float timeScale);
    // 指定した骨から親をたどり、基準となる骨があるかを調べる。
    bool IsJointInBranch(const std::string& name, const std::string_view& root) const;
    size_t animationLoadStep_ = 0;
    std::vector<std::string> loadingAnimationNames_;
    bool loadingAnimations_ = false;
    void UpdateAnimation(const cg2Engine::Vector3& movement, bool isAiming);
    void PlayMotion(Motion motion, bool restart = false);
    bool IsKnifeSwinging() const { return knifeSwing_.IsActive(); }
    void CancelKnifeSwing();
    void DrawHeldKnife();
    bool IsRifleEquipped() const;
    cg2Engine::Matrix4x4 GetHeldRifleWorldMatrix() const;
    bool IsShotgunEquipped() const;
    cg2Engine::Matrix4x4 GetHeldShotgunWorldMatrix() const;
    void DrawHeldShotgun();
    // 引き切ったポンプから空のシェルを右へ排出する。
    void EjectShotgunShell();
    // ポンプ操作を打ち切る。まだ排莢していなければ、その場で1個だけ出す。
    void CancelShotgunPump();

    // Spaceで入力方向（止まっていれば正面）へ転がり、途中は攻撃を受けない。
    bool CanStartRoll() const;
    void StartRoll();
    void UpdateRoll();
    dodgeRoll::Playback dodgeRoll_;
    cg2Engine::Vector3 rollDirection_{ 0.0f, 0.0f, 1.0f };
    std::int32_t rollCooldown_ = 0; // 転がり終えてから次の回避を受け付けるまでのフレーム数。
    cg2Engine::Vector3 GetEquippedMuzzlePosition() const;

    std::array<cg2Engine::Animation, static_cast<size_t>(Motion::kCount)> animations_{};
    Motion currentMotion_ = Motion::kCount;
    cg2Engine::Animation shootingOverlay_; // 両手・肩・胸の反動だけを重ねるモーション
    cg2Engine::Animation rifleShootingOverlay_; // ライフルを支えたまま反動を重ねる。
    cg2Engine::Animation knifeSwingPose_; // 足運びに重ねる、上半身だけの斬撃モーション。
    knifeSwing::Playback knifeSwing_;
    std::unique_ptr<cg2Engine::Object3d> heldKnife_;
    std::unique_ptr<cg2Engine::Object3d> heldRifle_; // SWAT内蔵の銃と切り替えて表示する。
    cg2Engine::Animation shotgunShootingOverlay_; // 反動の後に左手でポンプを引くモーション。
    std::unique_ptr<cg2Engine::Object3d> heldShotgun_;
    std::unique_ptr<cg2Engine::Object3d> heldShotgunPump_; // 左手と一緒に前後させるポンプ。
    shotgunPump::Playback shotgunPump_;
    int32_t rightWristJoint_ = -1; // 手に持つ武器の取り付けに使う右手首。
    bool knifeImpactPending_ = false;

    // 下方向のマップ当たり判定を処理する
    void ResolveBottomCollisionWithMap(cg2Engine::Vector3& pos);

    // 左方向のマップ当たり判定を処理する
    void ResolveLeftCollisionWithMap(cg2Engine::Vector3& pos);

    // 上方向のマップ当たり判定を処理する
    void ResolveTopCollisionWithMap(cg2Engine::Vector3& pos);

    // 右方向のマップ当たり判定を処理する
    void ResolveRightCollisionWithMap(cg2Engine::Vector3& pos);

    // 弾を発射する
    bool FireBullet(cg2Engine::Camera* camera, float spreadAngle = 0.0f, const cg2Engine::Vector3* aimTarget = nullptr);

    // ショットガンの弾をまとめて発射する
    bool FireShotgun(cg2Engine::Camera* camera, const ScatterShot& pattern);

    // マウスの位置か射線上に敵がいれば胴体を狙い、それ以外は高さの平面を狙う。
    cg2Engine::Vector3 CalcBulletDirection(cg2Engine::Camera* camera, const cg2Engine::Vector3& muzzle, float& flightHeight);

    // 現在の銃をリロード状態にする
    void StartReload();

    // リロードの残り時間を進める
    void UpdateReload();

    // 現在の武器の最大弾数を返す
    std::int32_t GetMaxAmmoForCurrentWeapon() const;


    // 弾を更新する
    void UpdateBullets();

    // 薬莢の移動、回転、寿命を管理する。床で止まった後も少しだけ残す。
    struct Casing {
        std::unique_ptr<cg2Engine::Object3d> object;
        cg2Engine::Vector3 position{};
        cg2Engine::Vector3 velocity{};
        cg2Engine::Vector3 rotation{};
        cg2Engine::Vector3 angularVelocity{};
        float floorY = 0.0f;
        std::int32_t lifeFrames = 180;
        bool resting = false;
    };

    // 発射成功時に銃の右側へ薬莢を1個排出する。
    void EjectCasing(const cg2Engine::Vector3& muzzlePosition, const cg2Engine::Vector3& direction);

    // 薬莢を落下させ、床で跳ねさせてから寿命切れでプールへ返す。
    void UpdateCasings();
    void PrepareCasing(Casing& casing); // 薬莢の描画リソースはプールへの新規登録時だけ作る。

    // 弾の当たり判定とは分けて、演出用の薬莢を保持する。
    static constexpr size_t kCasingCapacity = 80;
    cg2Engine::ObjectPool<Casing> casingPool_{kCasingCapacity};
    std::vector<cg2Engine::ObjectPool<Casing>::Handle> casings_;

    // 倒れた位置に血だまりを用意し、少し遅れて広げ始める。
    void StartBloodPool();
    // 倒れる途中は体を追い、その後は床の上で広げて暗くしていく。
    void UpdateBloodPool();
    // 倒れている体の腰の位置と向きを、血だまりの基準にする。
    void TrackBloodPoolAnchor();
    // 骨の原点を、描画と同じワールド座標で返す。
    bool GetJointWorldPosition(const std::string& name, cg2Engine::Vector3& position) const;
    // 左手に描くモデルと実際の投擲に、同じ開始位置を使う。
    bool GetGrenadeHandPosition(cg2Engine::Vector3& position) const;

    BloodPool bloodPool_;
    float bloodPoolFloorY_ = 0.0f;
    cg2Engine::Vector3 bloodPoolCenter_{};
    cg2Engine::Vector3 bloodPoolForward_{ 0.0f, 0.0f, 1.0f };

    // グレネードの着地と軌道を予測し、手持ち中の左クリックで投げる。
    void UpdateGrenadeAim(cg2Engine::Camera* camera);

    // 投げたグレネードを更新して、爆発後に削除する
    void UpdateGrenades();

    // 指定位置へ爆発パーティクルを発生させる
    void EmitGrenadeExplosion(const cg2Engine::Vector3& explosionPosition);

    // マウスの方向へプレイヤーを向ける
    void RotateToMouse(cg2Engine::Camera* camera, bool snap = false);

    // 床コライダーから現在位置の地面高さを合わせる
    void ResolveGroundHeight(cg2Engine::Vector3& pos);

    // 壁コライダーとの横移動衝突を解決する
    void ResolveWallCollision(cg2Engine::Vector3& pos);

    

    // モデルの正面方向補正に使う角度
    float frontAngleOffset_ = 0.0f;

private:
    std::unique_ptr<cg2Engine::Object3d> object_;
    cg2Engine::Input* input_ = nullptr;

    // 3Dオブジェクト共通設定を保持する
    cg2Engine::Object3dCommon* object3dCommon_ = nullptr;

    // プレイヤー弾が共有する軌跡用パーティクルシステム
    cg2Engine::ParticleSystem* particleSystem_ = nullptr;

    // 被弾演出は射撃の発光粒子と分け、通常のアルファ合成で描画する。
    cg2Engine::ParticleSystem* bloodParticleSystem_ = nullptr;

    // 現在選んでいる攻撃方法
    AttackMode attackMode_ = AttackMode::kKnife;
    AttackMode selectedGunMode_ = AttackMode::kGun; // 右クリック中に使う銃の種類を保存する

    // 武器は基底型で所有し、個別の弾薬や連射状態は銃の内部に隠す。
    std::array<std::unique_ptr<Gun>,3> guns_{
        std::make_unique<Handgun>(), std::make_unique<AssaultRifle>(), std::make_unique<Shotgun>() };
    Gun& GetSelectedGun() { return *guns_.at(static_cast<size_t>(selectedGunMode_)); }
    const Gun& GetSelectedGun() const { return *guns_.at(static_cast<size_t>(selectedGunMode_)); }
    bool FireSelectedGun(cg2Engine::Camera* camera, const GunTrigger& trigger, const cg2Engine::Vector3* aimTarget = nullptr);

    // このフレームに発砲したか
    bool firedThisFrame_ = false;
    // 発砲順に命中済みかを保持する。ステージをまたいでも番号は継続する。
    std::vector<bool> shotHits_;
    size_t hitShotCount_ = 0;

    // 発射後の短い時間だけ光らせ、減衰中も実際の銃口へ追従させる。
    cg2Engine::Vector3 muzzleLightPosition_{};
    std::int32_t muzzleLightFrames_ = 0;

    // 銃声が敵に届く範囲の半径
    float gunshotSoundRange_ = 18.0f;

    // グレネード爆発後に残す煙用パーティクルシステム
    cg2Engine::ParticleSystem* grenadeSmokeParticleSystem_ = nullptr;

    // 移動関係のパラメータ
    float moveSpeed_ = 0.2f;
    float aimingMoveSpeed_ = 0.10f; // 銃を構えている間のゆっくり歩く速度
    float velocityY_ = 0.0f;
    float jumpPower_ = 0.6f;
    float gravity_ = -0.03f;
    bool onGround_ = false;

    // マップ情報
    MapChipField* mapField_ = nullptr;
    float tileSize_ = 2.0f;

    cg2Engine::Vector3 prevPos_{};



    // 死亡後に戻るプレイヤーの初期位置
    cg2Engine::Vector3 spawnPosition_ = {
        2.0f,
        0.5f,
        2.0f
    };

    // プレイヤーの現在座標
    cg2Engine::Vector3 translate_ = {
        2.0f,
        0.5f,
        2.0f
    };

    // プレイヤーの回転
    cg2Engine::Vector3 rotate_ = { 0.0f, 0.0f, 0.0f };

    // プレイヤーの大きさ
    cg2Engine::Vector3 scale_ = { 2.4f, 2.4f, 2.4f }; // 直前の2.1から約14%大きくし、構えを見やすくする

    // プレイヤーの当たり判定半径
    float colliderRadius_ = 1.0f;

    // 被弾状態を保持する
    bool isHit_ = false;

    // 被弾後に毎フレーム加える水平移動量。時間とともに減衰させる。
    cg2Engine::Vector3 knockbackVelocity_{};

    // プレイヤーの現在HP
    std::int32_t hp_ = 3;

    // プレイヤーの最大HP
    std::int32_t maxHp_ = 3;

    // 無敵時間の残りフレーム
    std::int32_t invincibleTimer_ = 0;

    // 無敵時間の長さ
    std::int32_t invincibleDuration_ = 60;

    // 点滅の切り替え間隔
    std::int32_t blinkInterval_ = 5;

    // 消えたかどうか
    // 装備の種類やアニメーション素材とは分けて、プレイヤーの行動状態を保持する。
    class State;
    class AliveState;
    class NormalState;
    class AimingState;
    class RollingState;
    class DeadState;
    template<class T> static const State& GetState();
    void ChangeState(const State& state);
    void UpdateLiving(cg2Engine::Camera* camera, bool isAimingGun);
    const State* state_ = nullptr;

    // プレイヤーが撃った弾
    // 有効な弾だけを配列へ入れ、取り除いたハンドルは自動でプールへ返る。
    static constexpr size_t kBulletCapacity = 128;
    cg2Engine::ObjectPool<PlayerBullet> bulletPool_{kBulletCapacity};
    std::vector<cg2Engine::ObjectPool<PlayerBullet>::Handle> bullets_;
    // 狙い位置の選択だけに使う、シーンから受け取った敵の判定。
    std::vector<BoxCollider> bulletAimBoxes_;
    std::vector<SphereCollider> bulletAimSpheres_;

    // プレイヤーが投げたグレネード
    // 通常プレイは3個から始め、投げた分だけ残数を減らす。
    static constexpr std::int32_t kInitialGrenadeCount = 3;
    std::int32_t grenadeCount_ = kInitialGrenadeCount;
    // 手持ちの間だけ予測を更新し、左クリックで投げる。
    bool grenadeEquipped_ = false;
    std::optional<cg2Engine::Vector3> grenadeLandingPreview_;
    std::vector<cg2Engine::Vector3> grenadeTrajectoryPreview_;
    std::unique_ptr<cg2Engine::Object3d> heldGrenade_;
    // 無限設定は復活しても維持し、練習を続けられるようにする。
    bool unlimitedGrenades_ = false;
    std::vector<std::unique_ptr<PlayerGrenade>> grenades_;

    // GamePlaySceneへまだ渡していないカメラシェイク要求
    bool grenadeShakeRequested_ = false;

    // 敵との爆発判定をまだ処理していない爆発位置
    std::vector<cg2Engine::Vector3> pendingGrenadeExplosions_;

    // 衝撃波の中心に使う弾の発射位置
    std::vector<cg2Engine::Vector3> pendingBulletShockwavePositions_;

    // 弾の速度
    float bulletSpeed_ = 1.4f;
    bool suppressFireUntilRelease_ = false;

    // マウスの地面座標に対する狙いの高さ。発射位置は銃口の実頂点から求める。
    float bulletAimHeight_ = 0.7f;


    // グレネードの投擲開始位置の高さ
    float grenadeSpawnHeight_ = 0.8f;

    // プレイヤー中心からグレネードを出す前方向距離
    float grenadeMuzzleDistance_ = 0.8f;

    // Blender JSON から読んだ床コライダー一覧
    const std::vector<LevelColliderData>* floorColliders_ = nullptr;

    // Blender JSON から読んだ壁コライダー一覧
    const std::vector<LevelColliderData>* wallColliders_ = nullptr;
};
