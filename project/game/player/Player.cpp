#include "Player.h"
#include "PlayerMuzzle.h"
#include "ShootingBloom.h"
#include "BulletAim.h"
#include "../collision/BodyContact.h"
#include "../common/BloodSplatter.h"
#include "../../engine/3d/model/ModelManager.h" // 薬莢のモデルを読み込む。
#include <cfloat>   // FLT_MAX
#include <algorithm>
#include <cmath>
#include <random>
#include "../../engine/particle/Particle.h"

void Player::Initialize(Object3dCommon* common, Input* input, ParticleSystem* particles)
{
    // 一度で初期化する呼び出しにも、分割読み込みと同じ処理を使う。
    BeginInitialize(common, input, particles);
    while (!ContinueInitialize()) {}
}

void Player::BeginInitialize(
    Object3dCommon* object3dCommon,
    Input* input,
    ParticleSystem* particleSystem)
{
    input_ = input;

#ifdef _DEBUG
    // 初期化し直したときは無限弾薬を解除する。
    for (auto& gun : guns_) { gun->SetDebugUnlimitedAmmo(false); }
#endif

    // 新しくゲームを始めるときは、通常の所持数と設定へ戻す。
    grenadeCount_ = kInitialGrenadeCount;
    unlimitedGrenades_ = false;
    grenades_.clear();
    CancelGrenadeAim();
    pendingGrenadeExplosions_.clear();
    grenadeShakeRequested_ = false;

    // 弾の軌跡を生成する共有パーティクルを保存する
    particleSystem_ = particleSystem;
    // 3D描画の共通設定を保存する
    object3dCommon_ = object3dCommon;
    // 描画環境を作り直す初期化では、古いハンドルを返してからプールも空にする。
    bullets_.clear();
    bulletPool_.Reset();
    casings_.clear();
    casingPool_.Reset();
    bullets_.reserve(kBulletCapacity);
    casings_.reserve(kCasingCapacity);

    // 円柱と底の縁を持つ薬莢モデルを読み込み、古い演出をリセットする。
    ModelManager::GetInstance()->LoadModel("casing/casing.obj");
    // 死亡時の血だまりは、輪郭の違う2枚の板を重ねて使う。
    ModelManager::GetInstance()->LoadModel("blood/bloodPoolA.obj");
    ModelManager::GetInstance()->LoadModel("blood/bloodPoolB.obj");
    casings_.clear();
    bloodPoolLayers_.clear();
    muzzleLightFrames_ = 0; // 初期化時に発射光を消す。
    knockbackVelocity_ = {}; // 初期化前の被弾移動を残さない。

    // プレイヤーのモデルを作る
    object_ = std::make_unique<Object3d>();

    // 3D描画の共通設定を渡す
    object_->Initialize(object3dCommon);

    // 銃と骨が含まれるQuaterniusのSWATモデルを使う。
    object_->SetModel("player_modular/Swat.gltf");
    object_->SetSkeletonVisible(false);

    // 柄の原点を右手のボーンへ取り付けるため、モデルとボーン番号を先に準備する。
    constexpr char kHeldKnifeModel[] = "knife/knife.obj";
    ModelManager::GetInstance()->LoadModel(kHeldKnifeModel);
    heldKnife_ = std::make_unique<Object3d>();
    heldKnife_->Initialize(object3dCommon);
    heldKnife_->SetModel(kHeldKnifeModel);
    constexpr char kHeldRifleModel[] = "assault_rifle/assault_rifle.obj";
    ModelManager::GetInstance()->LoadModel(kHeldRifleModel);
    heldRifle_ = std::make_unique<Object3d>();
    heldRifle_->Initialize(object3dCommon);
    heldRifle_->SetModel(kHeldRifleModel);
    // ショットガンは本体と、発砲後に前後させるポンプを別々に持つ。
    constexpr char kHeldShotgunModel[] = "shotgun/shotgun.obj";
    constexpr char kHeldShotgunPumpModel[] = "shotgun/shotgun_pump.obj";
    ModelManager::GetInstance()->LoadModel(kHeldShotgunModel);
    ModelManager::GetInstance()->LoadModel(kHeldShotgunPumpModel);
    heldShotgun_ = std::make_unique<Object3d>();
    heldShotgun_->Initialize(object3dCommon);
    heldShotgun_->SetModel(kHeldShotgunModel);
    heldShotgunPump_ = std::make_unique<Object3d>();
    heldShotgunPump_->Initialize(object3dCommon);
    heldShotgunPump_->SetModel(kHeldShotgunPumpModel);
    shotgunPump_.Cancel();
    const auto& joints = object_->GetSkeleton().jointMap;
    const auto wrist = joints.find("Wrist.R");
    rightWristJoint_ = wrist == joints.end() ? -1 : wrist->second;
    knifeImpactPending_ = false;
    knifeSwing_.Cancel();
    dodgeRoll_.Cancel();
    rollCooldown_ = 0;

    // 手持ちにはUIと同じモデルを使う。投げた後の点滅用マテリアルからは独立させる。
    constexpr char kHeldGrenadeModel[] = "./grenade/grenade.obj";
    ModelManager::GetInstance()->LoadModel(kHeldGrenadeModel);
    heldGrenade_ = std::make_unique<Object3d>();
    heldGrenade_->Initialize(object3dCommon);
    heldGrenade_->SetModel(kHeldGrenadeModel);
    heldGrenade_->SetScale({ 0.16f, 0.16f, 0.16f });

    animationLoadStep_ = 0;
    loadingAnimations_ = true;
    currentMotion_ = Motion::Count;
    suppressFireUntilRelease_ = false;

    // プレイヤーの大きさを設定する
    object_->SetScale(scale_);
    // 素材の足元はY=-2/3。拡大後も当たり判定の下端へ足を合わせる。
    object_->SetModelOffset({ 0.0f, 2.0f / 3.0f - colliderRadius_ / scale_.y, 0.0f });

    // プレイヤーの回転を設定する
    object_->SetRotate(rotate_);

    // プレイヤーの位置を設定する
    object_->SetTranslate(translate_);
    

}

bool Player::IsJointInBranch(const std::string& name, std::string_view root) const
{
    const Skeleton& skeleton = object_->GetSkeleton();
    const auto found = skeleton.jointMap.find(name);
    if (found == skeleton.jointMap.end()) { return false; }
    std::optional<int32_t> joint = found->second;
    while (joint) {
        if (skeleton.joints[*joint].name == root) { return true; }
        joint = skeleton.joints[*joint].parent;
    }
    return false;
}

void Player::PrepareAimingAnimations()
{
    // 上半身の姿勢を構えモーションへ固定し、射撃反動から脚のキーを除く。
    const Animation& aiming = animations_[static_cast<size_t>(Motion::AimIdle)];
    object_->SetAnimationParentReference("Abdomen", aiming);
    std::erase_if(shootingOverlay_.nodeAnimations,
        [this](const auto& node) { return !IsJointInBranch(node.first, "Abdomen"); });
}

namespace {
    // 複数の足運びを作る際に、元のモーションの周期をまとめて伸ばす。
    void ScaleAnimationTime(Animation& animation, float timeScale)
    {
        if (timeScale == 1.0f) { return; }
        animation.duration *= timeScale;
        for (auto& [name, node] : animation.nodeAnimations) {
            for (auto& key : node.translate.keyframes) { key.time *= timeScale; }
            for (auto& key : node.rotate.keyframes) { key.time *= timeScale; }
            for (auto& key : node.scale.keyframes) { key.time *= timeScale; }
        }
    }

    // 構えの最初の姿勢を基準に、移動モーションの動きを残す量を調整する。
    template<class Value, class Interpolate>
    void BlendReadyCurve(AnimationCurve<Value>& movement, const AnimationCurve<Value>& ready,
        float movementWeight, Interpolate interpolate)
    {
        if (ready.keyframes.empty() || (movementWeight == 1.0f && !movement.keyframes.empty())) { return; }
        const auto readyValue = CalculateValue(ready.keyframes, 0.0f);
        if (movementWeight == 0.0f || movement.keyframes.empty()) {
            movement.keyframes = { { 0.0f, readyValue } };
            return;
        }
        for (auto& key : movement.keyframes) { key.value = interpolate(readyValue, key.value, movementWeight); }
    }

    void BlendReadyPose(NodeAnimation& movement, const NodeAnimation& ready, float movementWeight)
    {
        BlendReadyCurve(movement.translate, ready.translate, movementWeight, Lerp);
        BlendReadyCurve(movement.rotate, ready.rotate, movementWeight, Slerp);
        BlendReadyCurve(movement.scale, ready.scale, movementWeight, Lerp);
    }
}

void Player::CreateArmedLocomotion(size_t direction, Motion idleMotion, Motion firstMotion, float timeScale)
{
    const auto index = [](Motion motion) { return static_cast<size_t>(motion); };
    const Animation& ready = animations_[index(idleMotion)];
    Animation locomotion = animations_[index(Motion::Run) + direction];
    ScaleAnimationTime(locomotion, timeScale);
    for (const auto& [name, node] : ready.nodeAnimations) {
        if (!IsJointInBranch(name, "Abdomen")) { continue; }

        // 銃の構えは腕を固定し、ナイフ装備中は握りを保ったまま肩と腕を振る。
        float movementWeight = 0.0f;
        if (idleMotion == Motion::KnifeIdle) {
            if (IsJointInBranch(name, "Shoulder.R")) {
                const bool gripping = name.starts_with("Thumb") || name.starts_with("Index") ||
                    name.starts_with("Middle") || name.starts_with("Ring") || name.starts_with("Pinky");
                movementWeight = gripping ? 0.0f : (name == "Wrist.R" ? 0.28f : 0.57f);
            } else {
                movementWeight = IsJointInBranch(name, "Shoulder.L") ? 0.90f : 0.61f;
            }
        }
        BlendReadyPose(locomotion.nodeAnimations[name], node, movementWeight);
    }
    animations_[index(firstMotion) + direction] = std::move(locomotion);
}

void Player::CreateKnifeWalkMotion(Animation motion, size_t direction, float timeScale)
{
    ScaleAnimationTime(motion, timeScale);
    const Animation& ready = animations_[static_cast<size_t>(Motion::KnifeIdle)];
    for (const auto& [name, node] : ready.nodeAnimations) {
        if (IsJointInBranch(name, "Shoulder.R")) {
            // 斬撃が重なる前から、右手のナイフを握った姿勢にしておく。
            BlendReadyPose(motion.nodeAnimations[name], node, 0.0f);
        } else if (IsJointInBranch(name, "Abdomen")) {
            // 歩行にないキーは構えで補い、斬撃から戻るときの基準にする。
            BlendReadyPose(motion.nodeAnimations[name], node, 1.0f);
        } else if (direction != 0 && IsJointInBranch(name, "Hips")) {
            // 横と後ろの移動は既存の方向別の足運びを使い、歩幅と腰の上下動を抑える。
            BlendReadyPose(motion.nodeAnimations[name], node, 0.5f);
        }
    }
    animations_[static_cast<size_t>(Motion::KnifeWalk) + direction] = std::move(motion);
}

bool Player::ContinueInitialize()
{
    if (!loadingAnimations_) { return true; }
    // 1回の呼び出しで1クリップまたは1方向だけを作り、連続して読み込まない。
    const std::string directory = "Resources/player_modular";
    const auto loadSourceMotion = [&](const char* name) {
        const auto found = std::find(loadingAnimationNames_.begin(), loadingAnimationNames_.end(), name);
        assert(found != loadingAnimationNames_.end());
        return LoadAnimationFile(directory, "Swat.gltf", static_cast<uint32_t>(found - loadingAnimationNames_.begin()));
    };
    if (animationLoadStep_ == 0) {
        loadingAnimationNames_ = GetAnimationNames(directory, "Swat.gltf");
    } else if (animationLoadStep_ <= 5) {
        const char* names[] = { "Idle_Gun", "Run", "Run_Back", "Run_Left", "Run_Right" };
        animations_[animationLoadStep_ - 1] = loadSourceMotion(names[animationLoadStep_ - 1]);
    } else if (animationLoadStep_ == 6) {
        animations_[static_cast<size_t>(Motion::AimIdle)] = LoadAnimationFile(directory, "SwatTwoHand.gltf", 0);
    } else if (animationLoadStep_ == 7) {
        shootingOverlay_ = LoadAnimationFile(directory, "SwatTwoHand.gltf", 1);
    } else if (animationLoadStep_ == 8) {
        PrepareAimingAnimations();
    } else if (animationLoadStep_ <= 12) {
        CreateArmedLocomotion(animationLoadStep_ - 9, Motion::AimIdle, Motion::AimRun, 2.0f);
    } else if (animationLoadStep_ == 13) {
        animations_[static_cast<size_t>(Motion::Death)] = loadSourceMotion("Death");
    } else if (animationLoadStep_ == 14) {
        animations_[static_cast<size_t>(Motion::KnifeIdle)] = loadSourceMotion("Idle_Sword");
    } else if (animationLoadStep_ == 15) {
        // 斬撃は腹部より上の骨だけに重ね、腰と脚のモーションを維持する。
        knifeSwingPose_ = loadSourceMotion("Sword_Slash");
        std::erase_if(knifeSwingPose_.nodeAnimations,
            [this](const auto& node) { return !IsJointInBranch(node.first, "Abdomen"); });
        KnifeSwing::Retime(knifeSwingPose_);
    } else if (animationLoadStep_ <= 19) {
        CreateArmedLocomotion(animationLoadStep_ - 16, Motion::KnifeIdle, Motion::KnifeRun, 1.0f);
    } else if (animationLoadStep_ == 20) {
        CreateKnifeWalkMotion(loadSourceMotion("Walk"), 0, 1.0f);
    } else if (animationLoadStep_ <= 23) {
        const size_t direction = animationLoadStep_ - 20;
        const auto& source = animations_[static_cast<size_t>(Motion::Run) + direction];
        const float walkDuration = animations_[static_cast<size_t>(Motion::KnifeWalk)].duration;
        CreateKnifeWalkMotion(source, direction, walkDuration / source.duration);
    } else if (animationLoadStep_ == 24) {
        // ライフル用の両手構えを読み込む。腰の基準姿勢はハンドガンと共通。
        animations_[static_cast<size_t>(Motion::RifleAimIdle)] = LoadAnimationFile(directory, "SwatRifle.gltf", 0);
    } else if (animationLoadStep_ == 25) {
        rifleShootingOverlay_ = LoadAnimationFile(directory, "SwatRifle.gltf", 1);
        // 反動を上半身に限定し、構えながら移動しても足の動きを残す。
        std::erase_if(rifleShootingOverlay_.nodeAnimations,
            [this](const auto& node) { return !IsJointInBranch(node.first, "Abdomen"); });
    } else if (animationLoadStep_ <= 29) {
        CreateArmedLocomotion(animationLoadStep_ - 26, Motion::RifleAimIdle, Motion::RifleAimRun, 2.0f);
    } else if (animationLoadStep_ == 30) {
        // ショットガンの構えはライフルと同じ肩付けで、左手をポンプに添える。
        animations_[static_cast<size_t>(Motion::ShotgunAimIdle)] = LoadAnimationFile(directory, "SwatShotgun.gltf", 0);
    } else if (animationLoadStep_ == 31) {
        // 反動とポンプ操作も上半身に限定し、移動中の足運びを残す。
        shotgunShootingOverlay_ = LoadAnimationFile(directory, "SwatShotgun.gltf", 1);
        std::erase_if(shotgunShootingOverlay_.nodeAnimations,
            [this](const auto& node) { return !IsJointInBranch(node.first, "Abdomen"); });
    } else if (animationLoadStep_ <= 35) {
        CreateArmedLocomotion(animationLoadStep_ - 32, Motion::ShotgunAimIdle, Motion::ShotgunAimRun, 2.0f);
    } else if (animationLoadStep_ <= 39) {
        // 前・後・左・右の回避ローリングを、全身のモーションとして回避の長さへ縮めて使う。
        const uint32_t direction = static_cast<uint32_t>(animationLoadStep_ - 36);
        Animation roll = LoadAnimationFile(directory, "SwatRoll.gltf", direction);
        DodgeRoll::Retime(roll);
        animations_[static_cast<size_t>(Motion::RollForward) + direction] = std::move(roll);
    } else if (bulletPool_.GetCreatedCount() < 32) {
        // 分割読み込み中に1発ずつ準備し、通常の連射では生成済みの弾を使う。
        bulletPool_.Prewarm(bulletPool_.GetCreatedCount() + 1,
            [this](PlayerBullet& bullet) { bullet.PrepareResources(object3dCommon_); });
        return false;
    } else if (casingPool_.GetCreatedCount() < 16) {
        // 薬莢も1回の呼び出しで1個だけ準備し、読み込みを1フレームへ集中させない。
        casingPool_.Prewarm(casingPool_.GetCreatedCount() + 1,
            [this](Casing& casing) { PrepareCasing(casing); });
        return false;
    } else {
        PlayMotion(Motion::KnifeIdle, true);
        loadingAnimationNames_.clear();
        loadingAnimations_ = false;
    }
    ++animationLoadStep_;
    return !loadingAnimations_;
}

void Player::PlayMotion(Motion motion, bool restart)
{
    // 同じ足運びは継続し、新しいモーションへ移るときだけ切り替える。
    if (currentMotion_ == motion && !restart) { return; }
    const bool isRoll = motion >= Motion::RollForward && motion <= Motion::RollRight;
    object_->SetAnimationLooping(motion != Motion::Death && !isRoll);
    const auto isLocomotion = [](Motion value) {
        return (value >= Motion::Run && value <= Motion::RunRight) ||
            (value >= Motion::AimRun && value <= Motion::AimRight) ||
            (value >= Motion::KnifeRun && value <= Motion::KnifeWalkRight) ||
            (value >= Motion::RifleAimRun && value <= Motion::RifleAimRight) ||
            (value >= Motion::ShotgunAimRun && value <= Motion::ShotgunAimRight);
    };
    if (!restart && currentMotion_ != Motion::Count) {
        // 足の周期を保ち、長物を構えるときは腕を上げる時間を少し長く取る。
        const auto isRifleMotion = [](Motion value) {
            return value >= Motion::RifleAimIdle && value <= Motion::ShotgunAimRight;
        };
        // 回避は入力にすぐ応えるよう、ごく短い時間で転がり始める。
        const float blendSeconds = isRoll ? 0.05f :
            (isRifleMotion(currentMotion_) != isRifleMotion(motion) ? 0.22f : 0.15f);
        object_->TransitionToAnimation(animations_[static_cast<size_t>(motion)], blendSeconds,
            isLocomotion(currentMotion_) && isLocomotion(motion));
        currentMotion_ = motion;
        return;
    }
    currentMotion_ = motion;
    object_->ResetSkeletonPose();
    object_->SetAnimation(animations_[static_cast<size_t>(motion)]);
    object_->ResetAnimationTime();
    object_->SetIsAnimationPlaying(true);
}

void Player::UpdateAnimation(const Vector3& movement, bool isAiming)
{
    // 構え姿勢を使う間は、足運びに含まれる腰の回転で銃口を振らない。
    const bool usesAimingPose = isAiming && !IsReloading();
    const bool usesRiflePose = isAiming && IsRifleEquipped();
    const bool usesShotgunPose = isAiming && IsShotgunEquipped();
    const bool usesKnifePose = !isAiming && !grenadeEquipped_;
    object_->SetAnimationParentCorrectionEnabled(usesAimingPose || usesRiflePose || usesShotgunPose);
    const bool moving = movement.x * movement.x + movement.z * movement.z > 0.000001f;
    if (!isAiming || IsReloading()) {
        object_->StopAnimationOverlay();
        // 手が構えから離れたら、引いたままのポンプも前へ戻す。
        CancelShotgunPump();
    }
    if (!moving) {
        PlayMotion(usesShotgunPose ? Motion::ShotgunAimIdle : usesRiflePose ? Motion::RifleAimIdle :
            (usesKnifePose ? Motion::KnifeIdle : (usesAimingPose ? Motion::AimIdle : Motion::Idle)));
        return;
    }

    // マウスへの向きと実際の移動方向を比較し、後退や横移動でも足を合わせる。
    const float yaw = rotate_.y - frontAngleOffset_;
    const float forward = movement.x * std::sin(yaw) + movement.z * std::cos(yaw);
    const float right = movement.x * std::cos(yaw) - movement.z * std::sin(yaw);
    size_t direction = 0;
    if (std::abs(forward) >= std::abs(right)) {
        direction = forward >= 0.0f ? 0 : 1;
    } else {
        direction = right < 0.0f ? 2 : 3;
    }
    const Motion knifeLocomotion = IsKnifeSwinging() ? Motion::KnifeWalk : Motion::KnifeRun;
    const Motion first = usesShotgunPose ? Motion::ShotgunAimRun : usesRiflePose ? Motion::RifleAimRun :
        (usesKnifePose ? knifeLocomotion : (usesAimingPose ? Motion::AimRun : Motion::Run));
    PlayMotion(static_cast<Motion>(static_cast<size_t>(first) + direction));
}

int Player::GetCurrentAmmo() const { return GetSelectedGun().GetAmmo(); }

int Player::GetCurrentMaxAmmo() const
{
    // 現在選んでいる銃の最大弾数を返す
    return GetMaxAmmoForCurrentWeapon();
}

void Player::AddReserveAmmo(AttackMode weapon, int rounds) {
    // 識別子は補給先の選択だけに使い、弾薬の変更規則は銃に任せる。
    const size_t index = static_cast<size_t>(weapon);
    if (index < guns_.size()) { guns_[index]->AddReserveAmmo(rounds); }
}

int Player::GetCurrentReserveAmmo() const { return GetSelectedGun().GetReserveAmmo(); }

int Player::GetMaxAmmoForCurrentWeapon() const { return GetSelectedGun().GetMaxAmmo(); }



void Player::StartReload() { GetSelectedGun().StartReload(); }

void Player::UpdateReload() { GetSelectedGun().UpdateReload(); }

// 移動と射撃の共通処理を保ち、入力に応じた状態の切り替えは各状態へ任せる。
class Player::State {
public:
    virtual ~State() = default;
    virtual void Update(Player& owner, Camera* camera) const = 0;
    virtual bool IsDead() const { return false; }
    virtual bool IsAiming() const { return false; }
    virtual void OnAim(Player&, bool) const {}
    virtual void OnDeath(Player& owner) const { owner.ChangeState(GetState<DeadState>()); }
    virtual void OnRespawn(Player& owner) const { owner.ChangeState(GetState<NormalState>()); }
};

class Player::AliveState : public Player::State {
public:
    void Update(Player& owner, Camera* camera) const override {
        if (!owner.input_->HasKeyboardFocus()) {
            owner.CancelGrenadeAim();
            owner.CancelKnifeSwing();
        } else if (!owner.IsKnifeSwinging() && owner.input_->TriggerKey(DIK_G)) {
            // Gで持ち替え、再度押すと解除する。持ち替え前から押していた左クリックは使わない。
            const bool hasGrenade = owner.unlimitedGrenades_ || owner.grenadeCount_ > 0;
            owner.grenadeEquipped_ = hasGrenade && !owner.grenadeEquipped_;
            owner.SuppressFireUntilRelease();
        }

        // Spaceで回避する。構えや斬撃の途中でも打ち切って転がり始める。
        if (owner.CanStartRoll() && owner.input_->TriggerKey(DIK_SPACE)) {
            owner.StartRoll();
            owner.UpdateRoll();
            return;
        }

        // 投擲の構えや斬撃が進んでいる間は、銃への切り替えを待つ。
        OnAim(owner, !owner.grenadeEquipped_ && !owner.IsKnifeSwinging() && owner.input_->PushMouseRight());
        owner.UpdateLiving(camera, owner.state_->IsAiming());
    }
};

class Player::NormalState final : public Player::AliveState {
public:
    void OnAim(Player& owner, bool aiming) const override {
        if (aiming) { owner.ChangeState(GetState<AimingState>()); }
    }
};

class Player::AimingState final : public Player::AliveState {
public:
    bool IsAiming() const override { return true; }
    void OnAim(Player& owner, bool aiming) const override {
        if (!aiming) { owner.ChangeState(GetState<NormalState>()); }
    }
};

class Player::RollingState final : public Player::State {
public:
    // 転がり終えるまでは構え・射撃・斬撃を受け付けず、終わったら通常状態へ戻す。
    void Update(Player& owner, Camera*) const override { owner.UpdateRoll(); }
};

class Player::DeadState final : public Player::State {
public:
    bool IsDead() const override { return true; }
    void Update(Player& owner, Camera*) const override {
        // 死亡後も倒れる動作と、既に生成した弾や演出だけを進める。
        owner.object_->Update();
        owner.UpdateBullets();
        owner.UpdateGrenades();
        owner.UpdateCasings();
        owner.UpdateBloodPool();
    }
};

template<class T>
const Player::State& Player::GetState() { static const T state; return state; }
Player::Player() : state_(&GetState<NormalState>()) {}
void Player::ChangeState(const State& state) { state_ = &state; }
bool Player::IsDead() const { return state_->IsDead(); }
void Player::Update(Camera* camera)
{
    if (!object_ || !input_) {
        return;
    }

    // 発砲検知用フラグを毎フレーム下ろす
    firedThisFrame_ = false;
    // ポーズの再開に使った左クリックが離れるまでは、連射を再開しない。
    if (!input_->PushMouseLeft()) { suppressFireUntilRelease_ = false; }

    // 発射後の短い光を減衰させ、撃っていない時は消す。
    if (muzzleLightFrames_ > 0) {
        --muzzleLightFrames_;
    }
    if (rollCooldown_ > 0) { --rollCooldown_; }

    // 現在の状態の仮想関数で、通常操作または死亡後の更新を実行する。
    state_->Update(*this, camera);
}

void Player::UpdateLiving(Camera* camera, bool isAimingGun)
{
#ifdef _DEBUG
    // Pキーを押すたびに全ての銃を切り替え、Qで持ち替えても同じ設定を使う。
    if (input_->HasKeyboardFocus() && input_->TriggerKey(DIK_P)) {
        const bool enabled = !HasDebugUnlimitedAmmo();
        for (auto& gun : guns_) { gun->SetDebugUnlimitedAmmo(enabled); }
    }
#endif

    // Qキーで銃の配列を順番に切り替え、リロードと連射入力を解除する。
    if (input_->TriggerKey(DIK_Q)) {
        const size_t selectedIndex = static_cast<size_t>(selectedGunMode_);
        selectedGunMode_ = static_cast<AttackMode>((selectedIndex + 1) % guns_.size());
        for (auto& gun : guns_) { gun->CancelReload(); gun->ResetTrigger(); }
        object_->StopAnimationOverlay(); // 切り替え前の銃の反動を新しい構えへ持ち越さない。
    }

    // 右クリックで構えている間は銃、それ以外はナイフを選ぶ。
    attackMode_ = isAimingGun ? selectedGunMode_ : AttackMode::Knife;
    const bool startKnifeSwing = !IsKnifeSwinging() && IsMeleeMode() && input_->HasKeyboardFocus() &&
        input_->TriggerMouseLeft();
    knifeImpactPending_ = false;
    // 被弾後は壁と床を確認して吹き飛ばし、勢いを徐々に弱める。
    const float knockbackSpeedSq = knockbackVelocity_.x * knockbackVelocity_.x +
        knockbackVelocity_.z * knockbackVelocity_.z;
    if (knockbackSpeedSq > 0.0001f) {
        MoveWithCollision(knockbackVelocity_);
        knockbackVelocity_.x *= 0.82f;
        knockbackVelocity_.z *= 0.82f;
    } else {
        knockbackVelocity_ = {};
    }

    // 攻撃を入力したフレームから構えに戻るまでは、歩幅に合う速度で移動する。
    const bool walkWithKnife = IsKnifeSwinging() || startKnifeSwing;
    const float currentMoveSpeed = walkWithKnife ? KnifeSwing::kWalkSpeed :
        (isAimingGun ? aimingMoveSpeed_ : moveSpeed_);

    Vector3 pos = object_->GetTranslate();

    prevPos_ = pos;

    // 斬撃中は斜めへ歩いても、直進時と同じ移動速度を保つ。
    const int moveX = input_->PushKey(DIK_D) - input_->PushKey(DIK_A);
    const int moveZ = input_->PushKey(DIK_W) - input_->PushKey(DIK_S);
    const float diagonalScale = walkWithKnife && moveX != 0 && moveZ != 0 ? 0.70710678f : 1.0f;
    pos.x += static_cast<float>(moveX) * currentMoveSpeed * diagonalScale;
    pos.z += static_cast<float>(moveZ) * currentMoveSpeed * diagonalScale;

    // Blender JSON の床コライダーを使って地面の高さを合わせる
    ResolveGroundHeight(pos);

    // Blender JSON の壁コライダーを使って横移動の衝突を解決する
    ResolveWallCollision(pos);

    // 位置を反映する
    object_->SetTranslate(pos);

    // 振り始めの方向を決め、振り終えるまではマウスを動かしても向きを変えない。
    if (!IsKnifeSwinging()) { RotateToMouse(camera, startKnifeSwing); }
    if (startKnifeSwing) {
        object_->StopAnimationOverlay();
        knifeSwing_.Start();
    }

    if (!isAimingGun) {
        // 銃を構えていない間は連射状態だけ止め、リロードはそのまま進める
        GetSelectedGun().ResetTrigger();
    }

    // Rキーは構え中でなくても選択中の銃をリロードできる
    if (input_->TriggerKey(DIK_R)) {
        StartReload();
    }
    UpdateReload();

    // 足運びを更新し、その上に命中判定と同じ時刻の斬撃を重ねる。
    UpdateAnimation({ pos.x - prevPos_.x, 0.0f, pos.z - prevPos_.z }, isAimingGun);
    if (IsKnifeSwinging()) {
        knifeImpactPending_ = knifeSwing_.Advance();
        const float time = knifeSwing_.GetTime();
        object_->Update({ &knifeSwingPose_, time, KnifeSwing::GetPoseWeight(time) });
    } else {
        object_->Update();
    }

    // 骨と同じ時刻でポンプを動かし、引き切った瞬間に排莢する。持ち替えたら打ち切る。
    if (!IsShotgunEquipped()) {
        CancelShotgunPump();
    } else if (shotgunPump_.Advance()) {
        EjectShotgunShell();
    }

    // 常に現在の銃口を保存し、光の減衰中やデバッグ点灯中も位置を合わせる。
    muzzleLightPosition_ = GetEquippedMuzzlePosition();

    // 同じ入口から各銃の仮想関数を呼び、単発・連射・散弾を切り替える。
    if (isAimingGun) {
        FireSelectedGun(camera, {!suppressFireUntilRelease_ && input_->PushMouseLeft(),
            !suppressFireUntilRelease_ && input_->TriggerMouseLeft()});
    }

    // グレネードを手に持っている間の予測と投擲を処理する。
    UpdateGrenadeAim(camera);

    if (firedThisFrame_ && isAimingGun && !IsReloading()) {
        // 発射後に反動を開始する。次の骨更新で再生し、このフレームの銃口と弾を一致させる。
        if (IsShotgunEquipped()) {
            // 前のポンプ操作が途中なら、その分のシェルを出してから最初から引き直す。
            CancelShotgunPump();
            shotgunPump_.Start();
            object_->PlayAnimationOverlay(shotgunShootingOverlay_);
        } else {
            object_->PlayAnimationOverlay(IsRifleEquipped() ? rifleShootingOverlay_ : shootingOverlay_);
        }
    }

    // 弾とグレネードを更新する
    UpdateBullets();
    UpdateGrenades();

    // 発射後の薬莢を、重力と回転を使って更新する。
    UpdateCasings();

    // 無敵時間を減らす
    if (invincibleTimer_ > 0) {
        invincibleTimer_--;
    }

}

std::optional<Vector3> Player::ConsumeKnifeImpactDirection()
{
    if (!knifeImpactPending_) { return std::nullopt; }
    knifeImpactPending_ = false;
    // 振り始めに固定した正面方向で、当たり判定と斬撃エフェクトを出す。
    const float yaw = rotate_.y - frontAngleOffset_;
    return Vector3{ std::sin(yaw), 0.0f, std::cos(yaw) };
}

void Player::CancelKnifeSwing()
{
    // 中断した斬撃の命中を残さず、次の更新から通常の移動に戻す。
    knifeImpactPending_ = false;
    knifeSwing_.Cancel();
}


void Player::UpdateDemo(Camera* camera, const Vector3& movement, const Vector3* aimTarget, bool shoot)
{
    if (!object_) { return; }
    if (IsDead()) { Update(camera); return; }
    firedThisFrame_ = false;
    if (muzzleLightFrames_ > 0) { --muzzleLightFrames_; }
    prevPos_ = GetWorldPosition();
    // 自動移動でも壁を抜けず、被弾時の吹き飛ばしと無敵時間を保つ。
    MoveWithCollision({ movement.x + knockbackVelocity_.x, 0.0f,
        movement.z + knockbackVelocity_.z });
    knockbackVelocity_.x *= 0.82f;
    knockbackVelocity_.z *= 0.82f;
    const Vector3 position = GetWorldPosition();
    const Vector3 facing = aimTarget
        ? Vector3{ aimTarget->x - position.x, 0.0f, aimTarget->z - position.z } : movement;
    if (facing.x * facing.x + facing.z * facing.z > 0.000001f) {
        // 自動射撃ではボスへ、移動だけのデモでは進行方向へ滑らかに向く。
        const float targetYaw = std::atan2(facing.x, facing.z) + frontAngleOffset_;
        const float difference = std::remainder(targetYaw - rotate_.y, 6.2831853f);
        rotate_.y += difference * 0.15f;
        object_->SetRotate(rotate_);
    }
    const bool isAimingGun = aimTarget != nullptr;
    attackMode_ = isAimingGun ? AttackMode::Gun : AttackMode::Knife;
    UpdateReload();
    UpdateAnimation({ position.x - prevPos_.x, 0.0f, position.z - prevPos_.z }, isAimingGun);
    object_->Update();
    // 本編と同じ弾・発射炎・薬莢を使い、ボスへの命中は通常の当たり判定で決める。
    if (shoot && aimTarget && FireSelectedGun(camera, {true,true}, aimTarget)) {
        object_->PlayAnimationOverlay(shootingOverlay_);
    }
    UpdateBullets();
    UpdateCasings();
    if (invincibleTimer_ > 0) { --invincibleTimer_; }
}

void Player::ResetDemoShooting()
{
    // 各周回を装填済みのハンドガンと空の戦績で始める。
    selectedGunMode_ = AttackMode::Gun;
    GetSelectedGun().RefillMagazine();
    GetSelectedGun().SetUnlimitedReserve(true);
    bullets_.clear();
    pendingBulletShockwavePositions_.clear();
    shotHits_.clear();
    hitShotCount_ = 0;
}

void Player::Draw()
{
    // 死亡後も、倒れたプレイヤーを背景へ残す。
    if (!object_) {
        return;
    }

    // 無敵中は赤く点滅させる
    if (!IsDead() && invincibleTimer_ > 0) {
        // 一定フレームごとに表示色を切り替える
        if ((invincibleTimer_ / blinkInterval_) % 2 == 0) {
            object_->SetColor({ 1.0f, 0.2f, 0.2f, 1.0f });
        } else {
            object_->SetColor({ 1.0f, 1.0f, 1.0f, 1.0f });
        }
    } else {
        // 通常時は白に戻す
        object_->SetColor({ 1.0f, 1.0f, 1.0f, 1.0f });
    }

    // 別モデルを手に持つ場合は、SWATに含まれるハンドガンを描かない。
    const bool knifeEquipped = attackMode_ == AttackMode::Knife && !grenadeEquipped_ && rightWristJoint_ >= 0;
    const bool rifleEquipped = IsRifleEquipped();
    const bool shotgunEquipped = IsShotgunEquipped();
    object_->Draw((knifeEquipped || rifleEquipped || shotgunEquipped) ? "Cube.204_" : "");
    if (knifeEquipped && !IsDead()) { DrawHeldKnife(); }
    if (rifleEquipped && !IsDead()) {
        heldRifle_->UpdateTransform(GetHeldRifleWorldMatrix());
        heldRifle_->Draw();
    }
    if (shotgunEquipped && !IsDead()) { DrawHeldShotgun(); }

    // 待機や移動で左手が動いても、グレネードを同じ位置に持たせる。
    Vector3 grenadeHandPosition{};
    if (!IsDead() && grenadeEquipped_ && heldGrenade_ &&
        GetGrenadeHandPosition(grenadeHandPosition)) {
        heldGrenade_->SetTranslate(grenadeHandPosition);
        heldGrenade_->UpdateTransform();
        heldGrenade_->Draw();
    }

    // プレイヤーの弾を描画する
    for (auto& bullet : bullets_) {
        bullet->Draw();
    }

    // プレイヤーが投げたグレネードを描画する
    for (auto& grenade : grenades_) {
        grenade->Draw();
    }

    // 排出した薬莢を通常の3Dモデルとして描画する。
    for (const auto& casing : casings_) {
        casing->object->Draw();
    }
}

void Player::DrawHeldKnife()
{
    // 柄を手のひらへ入れ、刃の -Z 軸を小指側から人差し指側へ向ける。
    constexpr Matrix4x4 gripLocal{{
        { 0.19419f, -0.98096f, 0.0f, 0.0f },
        { 0.03239f, 0.00641f, 0.99945f, 0.0f },
        { -0.98043f, -0.19408f, 0.03301f, 0.0f },
        { -0.003f, 0.148f, -0.025f, 1.0f },
    }};
    const auto& wrist = object_->GetSkeleton().joints[rightWristJoint_];
    const auto wristWorld = Multiply(wrist.skeletonSpaceMatrix, object_->GetWorldMatrix());
    heldKnife_->UpdateTransform(Multiply(gripLocal, wristWorld));
    heldKnife_->Draw();
}

bool Player::IsRifleEquipped() const
{
    return attackMode_ == AttackMode::AssaultRifle && heldRifle_ && rightWristJoint_ >= 0;
}

Matrix4x4 Player::GetHeldRifleWorldMatrix() const
{
    // 構えデータに合わせ、0.70倍のモデルのグリップを右手のひらへ置く。
    constexpr Matrix4x4 gripLocal{{
        { 0.0222324f, -0.0153720f, -0.6994780f, 0.0f },
        { 0.6988902f, 0.0330265f, 0.0214880f, 0.0f },
        { 0.0325299f, -0.6990514f, 0.0163966f, 0.0f },
        { 0.0031582f, 0.0918982f, -0.0159297f, 1.0f },
    }};
    const auto& wrist = object_->GetSkeleton().joints[rightWristJoint_];
    return Multiply(gripLocal, Multiply(wrist.skeletonSpaceMatrix, object_->GetWorldMatrix()));
}

bool Player::IsShotgunEquipped() const
{
    return attackMode_ == AttackMode::Shotgun && heldShotgun_ && heldShotgunPump_ && rightWristJoint_ >= 0;
}

Matrix4x4 Player::GetHeldShotgunWorldMatrix() const
{
    // tools/blender/build_shotgun_animations.py の出力。0.66倍のモデルのグリップを右手のひらへ置く。
    constexpr Matrix4x4 gripLocal{{
        { 0.0209620f, -0.0144936f, -0.6595078f, 0.0f },
        { 0.6589537f, 0.0311392f, 0.0202601f, 0.0f },
        { 0.0306711f, -0.6591057f, 0.0154596f, 0.0f },
        { 0.0031582f, 0.0918982f, -0.0159297f, 1.0f },
    }};
    const auto& wrist = object_->GetSkeleton().joints[rightWristJoint_];
    return Multiply(gripLocal, Multiply(wrist.skeletonSpaceMatrix, object_->GetWorldMatrix()));
}

void Player::DrawHeldShotgun()
{
    const Matrix4x4 gun = GetHeldShotgunWorldMatrix();
    heldShotgun_->UpdateTransform(gun);
    heldShotgun_->Draw();
    // ゲーム内ではローカル -Z が銃口側なので、ポンプを引くと +Z へ動く。
    const float slide = ShotgunPump::kTravel * shotgunPump_.GetPumpAmount();
    heldShotgunPump_->UpdateTransform(Multiply(MakeTranslateMatrix({ 0.0f, 0.0f, slide }), gun));
    heldShotgunPump_->Draw();
}

void Player::EjectShotgunShell()
{
    if (!object_) { return; }
    // 銃の前方向から排出の向きを決め、通常の薬莢と同じ物理で落とす。
    const Matrix4x4 gun = GetHeldShotgunWorldMatrix();
    EjectCasing(GetEquippedMuzzlePosition(), { -gun.m[2][0], -gun.m[2][1], -gun.m[2][2] });
}

void Player::CancelShotgunPump()
{
    if (!shotgunPump_.IsActive()) { return; }
    const bool shellPending = shotgunPump_.GetTime() < ShotgunPump::kShellEjectTime;
    shotgunPump_.Cancel();
    if (shellPending && rightWristJoint_ >= 0) { EjectShotgunShell(); }
}

bool Player::CanStartRoll() const
{
    // モーションの読み込み中と、前の回避の直後は受け付けない。
    return object_ && input_ && input_->HasKeyboardFocus() && !loadingAnimations_ &&
        !dodgeRoll_.IsActive() && rollCooldown_ <= 0;
}

void Player::StartRoll()
{
    // 移動キーの方向へ転がる。止まっているときは今向いている正面へ転がる。
    Vector3 direction{
        static_cast<float>(input_->PushKey(DIK_D) - input_->PushKey(DIK_A)), 0.0f,
        static_cast<float>(input_->PushKey(DIK_W) - input_->PushKey(DIK_S)) };
    if (direction.x == 0.0f && direction.z == 0.0f) {
        const float yaw = rotate_.y - frontAngleOffset_;
        direction = { std::sin(yaw), 0.0f, std::cos(yaw) };
    }
    rollDirection_ = Normalize(direction);

    // 構え・反動・斬撃・ポンプ操作の途中状態を打ち切り、転がる間はナイフ持ちの姿勢として扱う。
    CancelKnifeSwing();
    CancelShotgunPump();
    CancelGrenadeAim();
    GetSelectedGun().ResetTrigger();
    object_->StopAnimationOverlay();
    object_->SetAnimationParentCorrectionEnabled(false);
    attackMode_ = AttackMode::Knife;

    // 今の体の向きに対して移動方向が前後左右のどれに近いかで、前転・後転・横転がりを選ぶ。
    // 体の向きは最大45度だけ回し、選んだ転がりの向きと移動方向をぴったり合わせる。
    const float facingYaw = rotate_.y - frontAngleOffset_;
    const float forward = rollDirection_.x * std::sin(facingYaw) + rollDirection_.z * std::cos(facingYaw);
    const float right = rollDirection_.x * std::cos(facingYaw) - rollDirection_.z * std::sin(facingYaw);
    const DodgeRoll::Direction rollType = DodgeRoll::Classify(forward, right);
    const float moveYaw = std::atan2(rollDirection_.x, rollDirection_.z);
    rotate_.y = DodgeRoll::GetBodyYaw(moveYaw, rollType) + frontAngleOffset_;
    object_->SetRotate(rotate_);
    dodgeRoll_.Start();
    PlayMotion(static_cast<Motion>(static_cast<size_t>(Motion::RollForward) + static_cast<size_t>(rollType)));
    ChangeState(GetState<RollingState>());
}

void Player::UpdateRoll()
{
    prevPos_ = GetWorldPosition();

    // 回避の速度に、被弾直後の吹き飛びが残っていれば重ねる。壁と床は通常移動と同じく判定する。
    const float step = dodgeRoll_.Advance();
    MoveWithCollision({ rollDirection_.x * step + knockbackVelocity_.x, 0.0f,
        rollDirection_.z * step + knockbackVelocity_.z });
    knockbackVelocity_.x *= 0.82f;
    knockbackVelocity_.z *= 0.82f;

    // リロードは転がっている間も進める。
    UpdateReload();
    object_->Update();
    muzzleLightPosition_ = GetEquippedMuzzlePosition();

    UpdateBullets();
    UpdateGrenades();
    UpdateCasings();
    if (invincibleTimer_ > 0) { --invincibleTimer_; }

    // 起き上がったら通常状態へ戻す。右クリックを押していれば次の更新で構え直す。
    if (!dodgeRoll_.IsActive()) {
        rollCooldown_ = DodgeRoll::kCooldownFrames;
        ChangeState(GetState<NormalState>());
    }
}

Vector3 Player::GetEquippedMuzzlePosition() const
{
    const bool shotgun = IsShotgunEquipped();
    if (!IsRifleEquipped() && !shotgun) { return GetPlayerMuzzlePosition(*object_); }

    // モデルの銃口中心と描画用の行列から求め、発射炎の分だけ前へ出す。
    const float muzzleY = shotgun ? 0.195f : 0.173f;
    const float muzzleZ = shotgun ? -0.740f : -0.731f;
    const auto rifle = shotgun ? GetHeldShotgunWorldMatrix() : GetHeldRifleWorldMatrix();
    const Vector3 forward = Normalize(Vector3{ -rifle.m[2][0], -rifle.m[2][1], -rifle.m[2][2] });
    return {
        rifle.m[3][0] + muzzleY * rifle.m[1][0] + muzzleZ * rifle.m[2][0] + forward.x * 0.03f,
        rifle.m[3][1] + muzzleY * rifle.m[1][1] + muzzleZ * rifle.m[2][1] + forward.y * 0.03f,
        rifle.m[3][2] + muzzleY * rifle.m[1][2] + muzzleZ * rifle.m[2][2] + forward.z * 0.03f,
    };
}


SphereCollider Player::GetCollider() const
{
    // プレイヤーの現在位置を球の当たり判定として返す
    return { GetWorldPosition(), colliderRadius_ };
}

void Player::MoveWithCollision(const Vector3& movement)
{
    if (!object_) { return; }
    // 描画位置と論理位置を一緒に補正し、アニメーションの時刻は維持する。
    translate_ = BodyContact::Move(GetWorldPosition(), movement, colliderRadius_,
        wallColliders_, floorColliders_);
    object_->SetTranslate(translate_);
    object_->UpdateTransform();
}

bool Player::OnHit(const Vector3& attackerPosition)
{
    // 無敵中の接触では、ダメージと被弾演出を繰り返さない。転がって床に沈んでいる間もかわす。
    if (!object_ || IsDead() || invincibleTimer_ > 0 || dodgeRoll_.IsInvincible()) { return false; }

    const Vector3 position = GetWorldPosition();
    Vector3 direction{ position.x - attackerPosition.x, 0.0f, position.z - attackerPosition.z };
    const float lengthSq = direction.x * direction.x + direction.z * direction.z;
    if (lengthSq > 0.0001f) {
        const float length = std::sqrt(lengthSq);
        direction.x /= length;
        direction.z /= length;
    } else {
        // 中心が一致していても吹き飛ぶ方向を用意する。
        direction = { 0.0f, 0.0f, -1.0f };
    }

    // 攻撃元から離れる方向へ吹き飛ばし、既存の無敵点滅を開始する。
    isHit_ = true;
    hp_ = std::max(0, hp_ - 1);
    invincibleTimer_ = invincibleDuration_;
    knockbackVelocity_ = { direction.x * 0.28f, 0.0f, direction.z * 0.28f };
    object_->StopAnimationOverlay();

    // 胴体の攻撃元側を表面として渡し、粒子をその外から発生させる。
    const SurfaceContact hitSurface{
        { position.x - direction.x * colliderRadius_, position.y + 0.5f,
            position.z - direction.z * colliderRadius_ },
        { -direction.x, 0.0f, -direction.z }
    };
    HitEffects::EmitBloodSplatter(bloodParticleSystem_, hitSurface);

    // 被弾して中断された斬撃の命中を持ち越さない。
    if (hp_ <= 0) { Die(); }
    else { CancelKnifeSwing(); }
    return true;
}

void Player::Die()
{
    if (!object_ || IsDead()) { return; }
    hp_ = 0;
    CancelKnifeSwing();
    dodgeRoll_.Cancel();
    state_->OnDeath(*this);
    GetSelectedGun().CancelReload();
    invincibleTimer_ = 0;
    muzzleLightFrames_ = 0;
    knockbackVelocity_ = {};
    // 射撃の姿勢補正を外し、今の姿勢から約0.15秒で倒れる動作へつなぐ。
    object_->StopAnimationOverlay();
    object_->SetAnimationParentCorrectionEnabled(false);
    object_->SetColor({ 1,1,1,1 });
    PlayMotion(Motion::Death);
    StartBloodPool();
}

// ----------------------------
// 下方向のマップ当たり判定
// ----------------------------
void Player::ResolveBottomCollisionWithMap(Vector3& pos)
{
    if (!mapField_) {
        return;
    }

    if (pos.z >= prevPos_.z) {
        return;
    }

    const float halfSize = tileSize_ * 0.5f;

    float playerBack = pos.z - halfSize;
    float prevBack = prevPos_.z - halfSize;

    // ★ 中心X → タイルX（＋0.5で補正）
    int tileX = static_cast<int>(std::floor(pos.x / tileSize_ + 0.5f));

    int mapH = mapField_->GetHeight();

    float bestTopY = -FLT_MAX;
    bool  hit = false;

    for (int ty = 0; ty < mapH; ++ty) {
        if (mapField_->GetChip(tileX, ty) != MapChipType::Block) {
            continue;
        }

        float centerZ = static_cast<float>(mapH - 1 - ty) * tileSize_;
        float blockFront = centerZ + halfSize;

        if (prevBack >= blockFront && playerBack <= blockFront) {
            if (blockFront > bestTopY) {
                bestTopY = blockFront;
                hit = true;
            }
        }
    }

    if (hit) {
        pos.z = bestTopY + halfSize;
    }
}


// 左方向（←）のマップ当たり判定
void Player::ResolveLeftCollisionWithMap(Vector3& pos)
{
    if (!mapField_) { return; }

    const float halfSize = tileSize_ * 0.5f;

    // 右に動いている / 静止中なら左判定はいらない
    if (pos.x >= prevPos_.x) {
        return;
    }

    int w = mapField_->GetWidth();
    int h = mapField_->GetHeight();

    // プレイヤーの AABB
    float playerLeft = pos.x - halfSize;
    float playerRight = pos.x + halfSize;
    float playerBack = pos.z - halfSize;
    float playerFront = pos.z + halfSize;

    // 前フレームの左端
    float prevLeft = prevPos_.x - halfSize;

    // 「今フレームの左端が入っているタイル列」を見る
    int tileX = static_cast<int>(std::floor(playerLeft / tileSize_));
    if (tileX < 0 || tileX >= w) {
        return;
    }

    float bestBlockRight = -FLT_MAX;
    bool  hit = false;

    for (int ty = 0; ty < h; ++ty) {
        if (mapField_->GetChip(tileX, ty) != MapChipType::Block) {
            continue;
        }

        // ブロックのY範囲（描画と同じ式）
        float centerZ = static_cast<float>(h - 1 - ty) * tileSize_;
        float blockBack = centerZ - halfSize;
        float blockFront = centerZ + halfSize;

        // 縦方向にかすってなければスキップ
        if (blockFront <= playerBack || blockBack >= playerFront) {
            continue;
        }

        // ブロックのX範囲
        float centerX = static_cast<float>(tileX) * tileSize_;
        float blockLeft = centerX - halfSize;
        float blockRight = centerX + halfSize;

        // X方向で重なっている？
        if (playerLeft < blockRight && playerRight > blockLeft) {

            // 前フレームはブロックの右側にいて、
            // 今フレームで右端を跨いで左にめり込んだ場合だけ衝突とみなす
            if (prevLeft >= blockRight && playerLeft <= blockRight) {
                if (blockRight > bestBlockRight) {
                    bestBlockRight = blockRight;
                    hit = true;
                }
            }
        }
    }

    if (hit) {
        // 左端をブロックの右端に揃える
        pos.x = bestBlockRight + halfSize;
    }
}

// 上方向（↑）のマップ当たり判定
void Player::ResolveTopCollisionWithMap(Vector3& pos)
{
    if (!mapField_) { return; }

    // 下向き or 静止のときは上判定は不要
    if (pos.z <= prevPos_.z) {
        return;
    }

    const float halfSize = tileSize_ * 0.5f;

    float playerFront = pos.z + halfSize;
    float prevFront = prevPos_.z + halfSize;

    // プレイヤーの真上のタイル列（中心Xから）を調べる
    int tileX = static_cast<int>(std::floor(pos.x / tileSize_ + 0.5f));
    int w = mapField_->GetWidth();
    int h = mapField_->GetHeight();

    if (tileX < 0 || tileX >= w) {
        return;
    }

    float bestBottomY = FLT_MAX;
    bool  hit = false;

    for (int ty = 0; ty < h; ++ty) {

        if (mapField_->GetChip(tileX, ty) != MapChipType::Block) {
            continue;
        }

        // このブロックの下端（マップ描画と同じ座標系）
        float centerZ = static_cast<float>(h - 1 - ty) * tileSize_;
        float blockBack = centerZ - halfSize;

        // 「前フレームは下にいて、今フレームで下端をまたいだ」なら頭がぶつかった
        if (prevFront <= blockBack && playerFront >= blockBack) {
            if (blockBack < bestBottomY) {
                bestBottomY = blockBack;
                hit = true;
            }
        }
    }

    if (hit) {
        // 頭をブロックの下端に揃える
        pos.z = bestBottomY - halfSize;
    }
}

// 右方向（→）のマップ当たり判定
void Player::ResolveRightCollisionWithMap(Vector3& pos)
{
    if (!mapField_) { return; }

    const float halfSize = tileSize_ * 0.5f;

    // 左に動いている / 静止中なら右判定はいらない
    float moveX = pos.x - prevPos_.x;
    if (moveX <= 0.0f) {
        return;
    }

    int w = mapField_->GetWidth();
    int h = mapField_->GetHeight();

    // プレイヤーの AABB
    float playerLeft = pos.x - halfSize;
    float playerRight = pos.x + halfSize;
    float playerBack = pos.z - halfSize;
    float playerFront = pos.z + halfSize;

    // 1フレーム前の右端
    float prevRight = prevPos_.x + halfSize;

    // ★「右端」が入っているタイル列
    //   ブロックは [centerX - halfSize, centerX + halfSize] を占めるので
    //   (x + halfSize) / tileSize で列を取るのが正解
    int tileX = static_cast<int>(std::floor((playerRight + halfSize) / tileSize_));
    if (tileX < 0 || tileX >= w) {
        return;
    }

    float bestBlockLeft = FLT_MAX;
    bool  hit = false;

    for (int ty = 0; ty < h; ++ty) {

        if (mapField_->GetChip(tileX, ty) != MapChipType::Block) {
            continue;
        }

        // ブロックのY範囲（描画と同じ式）
        float centerZ = static_cast<float>(h - 1 - ty) * tileSize_;
        float blockBack = centerZ - halfSize;
        float blockFront = centerZ + halfSize;

        // 縦方向にかすってなければスキップ
        if (blockFront <= playerBack || blockBack >= playerFront) {
            continue;
        }

        // ブロックのX範囲
        float centerX = static_cast<float>(tileX) * tileSize_;
        float blockLeft = centerX - halfSize;
        float blockRight = centerX + halfSize;

        // X方向で少しでも重なっている？
        if (playerRight > blockLeft && playerLeft < blockRight) {

            // ★ 前フレームはブロックの左側にいて、
            //    今フレームで blockLeft を跨いで「中に入った」ときだけ衝突とみなす
            if (prevRight <= blockLeft && playerRight >= blockLeft) {
                if (blockLeft < bestBlockLeft) {
                    bestBlockLeft = blockLeft;
                    hit = true;
                }
            }
        }
    }

    if (hit) {
        // 右端をブロックの左端にぴったり揃える
        pos.x = bestBlockLeft - halfSize;
    }
}

void Player::SetPosition(const Vector3& position)
{
    // 内部座標と前フレーム座標を同時に更新する
    translate_ = position;
    prevPos_ = position;

    if (!object_) {
        return;
    }

    // 近接攻撃演出の位置をモデルへ即座に反映する
    object_->SetTranslate(position);
    object_->UpdateTransform();
}

Vector3 Player::GetWorldPosition() const
{
    if (!object_) {
        return { 0.0f, 0.0f, 0.0f };
    }

    // 現在位置を返す
    return object_->GetTranslate();
}

Vector3 Player::CalcBulletDirection(Camera* camera, const Vector3& muzzle, float& flightHeight)
{
    flightHeight = object_->GetTranslate().y+bulletAimHeight_;

    // プレイヤーの回転と同じ、地面上のマウス位置を使う
    const Vector3 playerPosition = object_->GetTranslate();
    const Vector3 mousePosition = PlayerBullet::GetMousePositionOnGround(camera, input_);
    const float mouseX = mousePosition.x - playerPosition.x;
    const float mouseZ = mousePosition.z - playerPosition.z;

    // 銃口までの距離に余裕を加え、近距離として扱う範囲を決める
    const float muzzleX = muzzle.x - playerPosition.x;
    const float muzzleZ = muzzle.z - playerPosition.z;
    const float nearDistance = std::sqrt(muzzleX * muzzleX + muzzleZ * muzzleZ) + 1.0f;
    if (mouseX * mouseX + mouseZ * mouseZ <= nearDistance * nearDistance) {
        // マウスが近い場合は、プレイヤーの現在の正面へ撃つ
        const float yaw = rotate_.y - frontAngleOffset_;

        // 銃口から前方へ進みながら、通常の射撃の高さへ下げる
        constexpr float kForwardDistance = 4.0f;
        return Normalize(Vector3{
            std::sin(yaw) * kForwardDistance,
            flightHeight - muzzle.y,
            std::cos(yaw) * kForwardDistance
        });
    }

    Vector3 rayStart{}, rayEnd{}, target{}, bodyCenter{};
    float targetTime = 1.0f;
    float rayRadius = 0.0f;
    const bool hasRay = PlayerBullet::GetMouseRay(camera, input_, rayStart, rayEnd);
    bool hasTarget = hasRay && FindBulletAimTarget(rayStart, rayEnd,
        bulletAimBoxes_, bulletAimSpheres_, target, targetTime, &bodyCenter);
    if (!hasTarget && hasRay) {
        const Vector3 delta{ rayEnd.x-rayStart.x, rayEnd.y-rayStart.y, rayEnd.z-rayStart.z };
        if (std::abs(delta.y) > 0.00001f) {
            const float t = (flightHeight-rayStart.y)/delta.y;
            const Vector3 aimPoint{ rayStart.x+delta.x*t, flightHeight, rayStart.z+delta.z*t };
            // マウスが敵の奥にあっても、胴体の高さの射線上にいる手前の敵を調べる。
            // 銃口が高いまま奥を狙うと、途中の敵の上を弾が通ってしまうため。
            rayStart = { object_->GetTranslate().x, flightHeight, object_->GetTranslate().z };
            rayEnd = aimPoint;
            // 弾本体と同じ半径を使い、射線から離れた敵は選ばない。
            rayRadius = PlayerBullet::kColliderRadius;
            hasTarget = FindBulletAimTarget(rayStart, rayEnd, bulletAimBoxes_,
                bulletAimSpheres_, target, targetTime, &bodyCenter, rayRadius);
        }
    }
    if (hasTarget) {
        bool blocked = false;
        // 壁越しの敵を狙い位置として選ばない。
        if (wallColliders_) {
            for (const LevelColliderData& wall : *wallColliders_) {
                if (!wall.hasCollider || wall.type != "BOX") { continue; }
                const Vector3 minimum{ wall.center.x-wall.size.x*0.5f,
                    wall.center.y-wall.size.y*0.5f, wall.center.z-wall.size.z*0.5f };
                const Vector3 maximum{ wall.center.x+wall.size.x*0.5f,
                    wall.center.y+wall.size.y*0.5f, wall.center.z+wall.size.z*0.5f };
                float time = 0.0f;
                if (Collision::SweepSphereAabb(rayStart, rayEnd, rayRadius, minimum, maximum, time)
                    && time < targetTime) { blocked = true; break; }
            }
        }
        if (!blocked) {
            // 上面の角ではなく胴体の中心を狙い、後退しながらの連射でも上を通る弾を減らす。
            // 水平へ戻る高さも胴体に合わせ、敵の上面の高さを滑る軌道にしない。
            flightHeight = bodyCenter.y;
            return CalculateDirectBulletAimDirection(muzzle, bodyCenter);
        }
    }
    // マウスが敵に重なっていない場合は、通常の高さへの射撃を使う。
    return PlayerBullet::CalcDirectionToMouseAtHeight(muzzle, object_->GetTranslate(),
        camera, input_, flightHeight);
}

bool Player::FireBullet(Camera* camera, float spreadAngle, const Vector3* aimTarget)
{
    if (!object_ || !camera || !input_) {
        return false;
    }

    // 手に持っている銃の先端から、弾と発射炎を出す。
    const Vector3 firePosition = GetEquippedMuzzlePosition();

    // 自動射撃は指定の位置へ向け、本編はマウスと敵の位置から弾道を決める。
    float flightHeight = 0.0f;
    Vector3 direction{};
    if (aimTarget) {
        flightHeight = aimTarget->y;
        direction = Normalize(Vector3{ aimTarget->x - firePosition.x,
            aimTarget->y - firePosition.y, aimTarget->z - firePosition.z });
    } else {
        direction = CalcBulletDirection(camera, firePosition, flightHeight);
    }

    // 発射方向が取れない時は弾を減らさず撃たない
    if (direction.x == 0.0f && direction.y == 0.0f && direction.z == 0.0f) {
        return false;
    }

    // ばらけ角度がある時だけ弾の向きを少しランダムにずらす
    if (spreadAngle > 0.0f) {
        static std::random_device seedGenerator;
        static std::mt19937 randomEngine(seedGenerator());

        std::uniform_real_distribution<float> spreadDistribution(-spreadAngle, spreadAngle);
        float angle = spreadDistribution(randomEngine);

        float cosAngle = std::cos(angle);
        float sinAngle = std::sin(angle);

        Vector3 spreadDirection = {
            direction.x * cosAngle - direction.z * sinAngle,
            direction.y,
            direction.x * sinAngle + direction.z * cosAngle
        };

        direction = Normalize(spreadDirection);
    }

    // 空き枠がない場合は発射を成立させず、弾薬・発砲回数・演出を増やさない。
    auto bullet = bulletPool_.Acquire();
    if (!bullet) { return false; }

    // 銃声を発生させたことをシーンへ伝える
    firedThisFrame_ = true;

    // 発射速度を作る
    Vector3 velocity = {
        direction.x * bulletSpeed_,
        direction.y * bulletSpeed_,
        direction.z * bulletSpeed_
    };

    // 再利用する弾へ、この発砲の番号と初期値を設定する。
    shotHits_.push_back(false);

    // 弾を初期化する
    bullet->Initialize(
        object3dCommon_,
        firePosition,
        velocity,
        wallColliders_,
        particleSystem_,
        flightHeight,
        shotHits_.size());

    // 弾の発射位置をScene側へ渡して画面歪みの中心に使う
    pendingBulletShockwavePositions_.push_back(firePosition);

    // 発射成功時だけ銃口の光を開始し、空撃ちやリロード中は光らせない。
    muzzleLightPosition_ = firePosition;
    muzzleLightFrames_ = ShootingBloom::muzzleLightDurationFrames;

    if (particleSystem_) {
        // 発射口へ小さく短いオレンジ色の炎を重ねる。
        particleSystem_->Emit(
            firePosition,
            { 0.70f, 0.70f, 0.70f },
            { 0.0f, 0.0f, 0.0f },
            { 1.0f, 0.34f, 0.05f, 0.38f },
            0.05f * ShootingBloom::muzzleFlashDurationScale, ShootingBloom::GetMuzzleFlashStrength());

        // 発射口の中央へ黄色い強い光を重ねる
        particleSystem_->Emit(
            firePosition,
            { 0.40f, 0.40f, 0.40f },
            { 0.0f, 0.0f, 0.0f },
            { 1.0f, 0.72f, 0.22f, 0.9f },
            0.035f * ShootingBloom::muzzleFlashDurationScale, ShootingBloom::GetMuzzleFlashStrength());

        // 最も明るい白い中心を重ねる
        particleSystem_->Emit(
            firePosition,
            { 0.20f, 0.20f, 0.20f },
            { 0.0f, 0.0f, 0.0f },
            { 1.0f, 0.95f, 0.72f, 1.0f },
            0.025f * ShootingBloom::muzzleFlashDurationScale, ShootingBloom::GetMuzzleFlashStrength());

        // 発射方向に対して左右へ小さな火花を配置する
        Vector3 sideDirection = { -direction.z, 0.0f, direction.x };
        Vector3 leftFlashPosition = {
            firePosition.x + sideDirection.x * 0.30f,
            firePosition.y,
            firePosition.z + sideDirection.z * 0.30f
        };
        Vector3 rightFlashPosition = {
            firePosition.x - sideDirection.x * 0.30f,
            firePosition.y,
            firePosition.z - sideDirection.z * 0.30f
        };

        particleSystem_->Emit(
            leftFlashPosition,
            { 0.18f, 0.18f, 0.18f },
            { sideDirection.x * 0.6f, 0.0f, sideDirection.z * 0.6f },
            { 1.0f, 0.46f, 0.08f, 0.4f },
            0.04f * ShootingBloom::muzzleFlashDurationScale, ShootingBloom::GetMuzzleFlashStrength());

        particleSystem_->Emit(
            rightFlashPosition,
            { 0.18f, 0.18f, 0.18f },
            { -sideDirection.x * 0.6f, 0.0f, -sideDirection.z * 0.6f },
            { 1.0f, 0.46f, 0.08f, 0.4f },
            0.04f * ShootingBloom::muzzleFlashDurationScale, ShootingBloom::GetMuzzleFlashStrength());
    }

    // 弾をリストに追加する
    bullets_.push_back(std::move(bullet));

    // 通常弾とアサルトライフルは、発射した弾1発につき薬莢を1個出す。
    EjectCasing(firePosition, direction);
    return true;
}

bool Player::FireShotgun(Camera* camera, const ScatterShot& pattern)
{
    if (!object_ || !camera || !input_) {
        return false;
    }

    // 全ての散弾と発射炎を、同じ銃口の実頂点の位置から出す。
    const Vector3 firePosition = GetEquippedMuzzlePosition();

    // 散弾も、マウスが重なる敵の胴体へ中心の弾を向ける。
    float flightHeight = 0.0f;
    Vector3 baseDirection = CalcBulletDirection(camera, firePosition, flightHeight);

    // マウス方向が取れない場合は弾を消費しない
    if (baseDirection.x == 0.0f && baseDirection.y == 0.0f && baseDirection.z == 0.0f) {
        return false;
    }

    // 散弾の途中で空き枠が尽きないよう、全弾を収容できる場合だけ発射する。
    const int pelletCount = std::max(1, pattern.pelletCount);
    if (bulletPool_.GetAvailableCount() < static_cast<size_t>(pelletCount)) { return false; }

    // 1回のショットなので、弾薬はここで1つだけ減らす
    firedThisFrame_ = true;
    // 散弾すべてに同じ番号を使い、発砲回数は1回だけ増やす。
    shotHits_.push_back(false);
    const size_t shotNumber = shotHits_.size();

    const float centerIndex = static_cast<float>(pelletCount - 1) * 0.5f;
    const float angleStep = (pelletCount > 1)
        ? pattern.spreadAngle / static_cast<float>(pelletCount - 1)
        : 0.0f;

    static std::random_device seedGenerator;
    static std::mt19937 randomEngine(seedGenerator());
    std::uniform_real_distribution<float> randomAngleDistribution(
        -pattern.randomSpreadAngle,
        pattern.randomSpreadAngle);
    std::uniform_real_distribution<float> randomSpeedDistribution(
        pattern.minSpeedScale,
        pattern.maxSpeedScale);

    for (int index = 0; index < pelletCount; ++index) {
        // 均等な散弾角度にランダムなブレを足して自然に散らす
        const float angle =
            (static_cast<float>(index) - centerIndex) * angleStep +
            randomAngleDistribution(randomEngine);
        const float cosAngle = std::cos(angle);
        const float sinAngle = std::sin(angle);

        Vector3 pelletDirection = Normalize(Vector3{
            baseDirection.x * cosAngle - baseDirection.z * sinAngle,
            baseDirection.y,
            baseDirection.x * sinAngle + baseDirection.z * cosAngle
        });

        // 発射位置を散らさず、進行方向と速度だけで散弾の広がりを表現する。
        const Vector3 pelletPosition = firePosition;

        const float speedScale = randomSpeedDistribution(randomEngine);
        Vector3 velocity = {
            pelletDirection.x * bulletSpeed_ * speedScale,
            pelletDirection.y * bulletSpeed_ * speedScale,
            pelletDirection.z * bulletSpeed_ * speedScale
        };

        auto bullet = bulletPool_.Acquire();
        assert(bullet); // 同じスレッドで事前に全弾分の空きを確認している。
        bullet->Initialize(
            object3dCommon_,
            pelletPosition,
            velocity,
            wallColliders_,
            particleSystem_,
            flightHeight,
            shotNumber);

        bullets_.push_back(std::move(bullet));
    }

    // ショットガン全体で、銃口の位置から1つの衝撃波だけ出す。
    pendingBulletShockwavePositions_.push_back(firePosition);

    // ショットガンも1回の発射で1つの短い発射光を作る。
    muzzleLightPosition_ = firePosition;
    muzzleLightFrames_ = ShootingBloom::muzzleLightDurationFrames;

    // 散弾の生成ループの外で排出し、1回の発射で薬莢を1個だけ出す。
    // 手にショットガンのモデルを持つ場合は、ポンプを引いたときに排出する。
    if (!IsShotgunEquipped()) { EjectCasing(firePosition, baseDirection); }

    if (particleSystem_) {
        // 通常弾より大きい発射炎でショットガンらしさを出す
        particleSystem_->Emit(
            firePosition,
            { 1.0f, 1.0f, 1.0f },
            { 0.0f, 0.0f, 0.0f },
            { 1.0f, 0.38f, 0.06f, 0.48f },
            0.05f * ShootingBloom::muzzleFlashDurationScale, ShootingBloom::GetMuzzleFlashStrength());

        // 中心に短い白い閃光を重ねる
        particleSystem_->Emit(
            firePosition,
            { 0.50f, 0.50f, 0.50f },
            { 0.0f, 0.0f, 0.0f },
            { 1.0f, 0.92f, 0.58f, 0.9f },
            0.035f * ShootingBloom::muzzleFlashDurationScale, ShootingBloom::GetMuzzleFlashStrength());
    }

    return true;
}

float Player::GetMuzzleLightIntensity() const
{
    if (IsDead()) {
        return 0.0f;
    }
    // 点灯プレビューでは寿命を無視し、銃口から光が当たる位置を確認する。
    if (ShootingBloom::IsMuzzleLightPreviewEnabled()) {
        return ShootingBloom::GetMuzzleLightIntensity();
    }
    // 最初の数フレームは明るさを保ち、その後急速に減衰させる。
    const float fadeFrames = static_cast<float>(ShootingBloom::muzzleLightDurationFrames - 2);
    const float fade = std::clamp(static_cast<float>(muzzleLightFrames_) / fadeFrames, 0.0f, 1.0f);
    return ShootingBloom::GetMuzzleLightIntensity() * fade * fade;
}

void Player::EjectCasing(const Vector3& muzzlePosition, const Vector3& direction)
{
    if (!object_ || !object3dCommon_) {
        return;
    }

    // 発射方向から銃の右方向を求める。銃口より手前を排出口として近似する。
    const Vector3 forward = Normalize(Vector3{ direction.x, 0.0f, direction.z });
    const Vector3 right{ forward.z, 0.0f, -forward.x };
    static std::mt19937 randomEngine{ std::random_device{}() };
    std::uniform_real_distribution<float> variation(0.8f, 1.2f);
    std::uniform_real_distribution<float> spin(-0.20f, 0.20f);

    // 最大80個に制限し、連射中も描画用リソースが増え続けないようにする。
    if (casings_.size() >= kCasingCapacity) {
        casings_.erase(casings_.begin());
    }

    auto handle = casingPool_.Acquire([this](Casing& casing) { PrepareCasing(casing); });
    if (!handle) { return; }
    Casing& casing = *handle;
    // 位置・速度・寿命・床への静止状態を戻し、描画リソースだけを引き継ぐ。
    auto object = std::move(casing.object);
    casing = Casing{};
    casing.object = std::move(object);
    casing.position = {
        muzzlePosition.x - forward.x * 0.35f + right.x * 0.12f,
        muzzlePosition.y - 0.05f,
        muzzlePosition.z - forward.z * 0.35f + right.z * 0.12f
    };

    // 排出速度を抑え、右上へ少し飛ばして銃の近くへ落とす。
    const float sideSpeed = 0.045f * variation(randomEngine);
    casing.velocity = {
        right.x * sideSpeed - forward.x * 0.008f,
        0.055f * variation(randomEngine),
        right.z * sideSpeed - forward.z * 0.008f
    };
    casing.rotation = { 0.4f, std::atan2(forward.x, forward.z), 0.8f };
    casing.angularVelocity = { spin(randomEngine), spin(randomEngine), spin(randomEngine) };
    casing.floorY = object_->GetTranslate().y - colliderRadius_;

    // 再利用する薬莢の色と姿勢を戻し、前の寿命末期の透明度を残さない。
    casing.object->SetScale({ 0.065f, 0.18f, 0.065f });
    casing.object->SetColor({ 0.90f, 0.65f, 0.23f, 1.0f });
    casing.object->SetLightingType(LightingType::HalfLambert);
    casing.object->SetTranslate(casing.position);
    casing.object->SetRotate(casing.rotation);
    casing.object->Update();
    casings_.push_back(std::move(handle));
}

void Player::PrepareCasing(Casing& casing)
{
    // 新しい枠を追加するときだけ、GPUリソースとモデルを用意する。
    casing.object = std::make_unique<Object3d>();
    casing.object->Initialize(object3dCommon_);
    casing.object->SetModel("casing/casing.obj");
}

bool Player::GetJointWorldPosition(const std::string& name, Vector3& position) const
{
    if (!object_ || !object_->HasSkeleton()) { return false; }
    const Skeleton& skeleton = object_->GetSkeleton();
    const auto found = skeleton.jointMap.find(name);
    if (found == skeleton.jointMap.end()) { return false; }
    // 骨の原点を、足元補正込みの描画用ワールド行列で変換する。
    const Matrix4x4& joint = skeleton.joints[found->second].skeletonSpaceMatrix;
    const Matrix4x4& world = object_->GetWorldMatrix();
    const Vector3 local{ joint.m[3][0], joint.m[3][1], joint.m[3][2] };
    position = {
        local.x * world.m[0][0] + local.y * world.m[1][0] + local.z * world.m[2][0] + world.m[3][0],
        local.x * world.m[0][1] + local.y * world.m[1][1] + local.z * world.m[2][1] + world.m[3][1],
        local.x * world.m[0][2] + local.y * world.m[1][2] + local.z * world.m[2][2] + world.m[3][2]
    };
    return true;
}

bool Player::GetGrenadeHandPosition(Vector3& position) const
{
    Vector3 wrist{}, knuckle{};
    if (!GetJointWorldPosition("Wrist.L", wrist) ||
        !GetJointWorldPosition("Middle1.L", knuckle)) {
        return false;
    }

    // 手首から中指の付け根までの中間を、手のひら側へ少し下げる。
    position = {
        (wrist.x + knuckle.x) * 0.5f,
        (wrist.y + knuckle.y) * 0.5f - 0.08f,
        (wrist.z + knuckle.z) * 0.5f
    };
    return true;
}

void Player::StartBloodPool()
{
    bloodPoolLayers_.clear();
    bloodPoolTime_ = 0.0f;
    if (!object_ || !object3dCommon_) { return; }

    // 体の下にある床の上面を探す。見つからなければ足元の高さを使う。
    const Vector3 position = GetWorldPosition();
    bloodPoolFloorY_ = position.y - colliderRadius_;
    if (floorColliders_) {
        float floorY = -FLT_MAX;
        for (const LevelColliderData& floor : *floorColliders_) {
            if (!floor.hasCollider || floor.type != "BOX") { continue; }
            if (std::abs(position.x - floor.center.x) > floor.size.x * 0.5f ||
                std::abs(position.z - floor.center.z) > floor.size.z * 0.5f) {
                continue;
            }
            const float topY = floor.center.y + floor.size.y * 0.5f;
            if (topY <= position.y + 0.01f) { floorY = (std::max)(floorY, topY); }
        }
        if (floorY != -FLT_MAX) { bloodPoolFloorY_ = floorY; }
    }

    // 倒れ始める前は、プレイヤーの向いている方向を体の向きとして使う。
    const float facing = rotate_.y - frontAngleOffset_;
    bloodPoolForward_ = { std::sin(facing), 0.0f, std::cos(facing) };
    bloodPoolCenter_ = { position.x, 0.0f, position.z };
    TrackBloodPoolAnchor();

    static std::mt19937 randomEngine{ std::random_device{}() };
    std::uniform_real_distribution<float> angle(0.0f, 6.2831853f);
    std::uniform_real_distribution<float> variation(0.88f, 1.12f);
    const float sideSign = (randomEngine() & 1u) ? 1.0f : -1.0f;

    // 胴体の下の大きな溜まりに、胸側と腰側へ流れ出た小さな溜まりを重ねる。
    // 広がる速さを変えることで、時間とともに輪郭の形も変わっていく。
    // 死亡演出は約2.5秒で画面を保存するため、それまでにほぼ広がり切る長さにする。
    struct LayerSetting {
        const char* model;
        float side, forward, scale, delay, duration;
    };
    const LayerSetting settings[] = {
        // 体は高さ約4.4なので、胴体の幅を十分に超える大きさにする。
        { "blood/bloodPoolA.obj", 0.0f, 0.5f, 3.2f, 0.3f, 2.4f },
        { "blood/bloodPoolB.obj", 0.8f * sideSign, 1.6f, 2.2f, 0.6f, 2.8f },
        { "blood/bloodPoolB.obj", -1.0f * sideSign, -0.8f, 1.6f, 0.9f, 3.0f },
    };
    float heightOffset = 0.012f;
    for (const LayerSetting& setting : settings) {
        BloodPoolLayer layer{};
        layer.object = std::make_unique<Object3d>();
        layer.object->Initialize(object3dCommon_);
        layer.object->SetModel(setting.model);
        layer.object->SetLightingType(LightingType::HalfLambert);
        layer.side = setting.side;
        layer.forward = setting.forward;
        layer.yaw = angle(randomEngine);
        layer.maxScale = setting.scale * variation(randomEngine);
        layer.delay = setting.delay;
        layer.duration = setting.duration * variation(randomEngine);
        layer.heightOffset = heightOffset;
        // 重なった板が同じ高さで奥行きを奪い合わないよう、少しずつ浮かせる。
        heightOffset += 0.004f;
        bloodPoolLayers_.push_back(std::move(layer));
    }
    UpdateBloodPool();
}

void Player::TrackBloodPoolAnchor()
{
    Vector3 hips{};
    if (!GetJointWorldPosition("Hips", hips)) { return; }
    bloodPoolCenter_ = { hips.x, 0.0f, hips.z };

    // 倒れて頭が腰から水平に離れたら、その方向を体の向きにする。
    Vector3 head{};
    if (GetJointWorldPosition("Head", head)) {
        const float dx = head.x - hips.x;
        const float dz = head.z - hips.z;
        const float length = std::sqrt(dx * dx + dz * dz);
        if (length > 0.3f) { bloodPoolForward_ = { dx / length, 0.0f, dz / length }; }
    }
}

void Player::UpdateBloodPool()
{
    if (bloodPoolLayers_.empty()) { return; }
    constexpr float kDeltaTime = 1.0f / 60.0f;
    bloodPoolTime_ += kDeltaTime;

    // 倒れ終わるまでは体の位置を追い、その後は床に固定する。
    const float settleTime = std::clamp(
        animations_[static_cast<size_t>(Motion::Death)].duration, 0.5f, 2.0f);
    if (bloodPoolTime_ <= settleTime + kDeltaTime) { TrackBloodPoolAnchor(); }

    const Vector3 right{ bloodPoolForward_.z, 0.0f, -bloodPoolForward_.x };
    for (BloodPoolLayer& layer : bloodPoolLayers_) {
        const float elapsed = bloodPoolTime_ - layer.delay;
        if (elapsed < 0.0f) { continue; }

        // 最初は勢いよく、だんだんゆっくり広がる。
        const float progress = std::clamp(elapsed / layer.duration, 0.0f, 1.0f);
        const float inverse = 1.0f - progress;
        const float grow = 1.0f - inverse * inverse * inverse;
        const float scale = layer.maxScale * (0.12f + 0.88f * grow);
        // 出始めは薄く、時間がたつと乾いたように少し暗くする。
        // 床と同じ光で暗くなる分を補い、黒ではなく赤黒く見える明るさにする。
        const float alpha = std::clamp(elapsed / 0.3f, 0.0f, 1.0f);
        const float darken = 2.4f - 0.5f * std::clamp(elapsed / 10.0f, 0.0f, 1.0f);

        layer.object->SetTranslate({
            bloodPoolCenter_.x + right.x * layer.side + bloodPoolForward_.x * layer.forward,
            bloodPoolFloorY_ + layer.heightOffset,
            bloodPoolCenter_.z + right.z * layer.side + bloodPoolForward_.z * layer.forward });
        layer.object->SetRotate({ 0.0f, layer.yaw, 0.0f });
        layer.object->SetScale({ scale, 1.0f, scale });
        layer.object->SetColor({ darken, darken, darken, alpha });
        layer.object->Update();
    }
}

void Player::DrawBloodPool()
{
    for (const BloodPoolLayer& layer : bloodPoolLayers_) {
        // 広がり始める前の板は、透明でも奥行きを書き込まないよう描画しない。
        if (bloodPoolTime_ >= layer.delay) { layer.object->Draw(); }
    }
}

void Player::UpdateCasings()
{
    constexpr float kRadius = 0.0715f;
    constexpr float kHalfLength = 0.18f;

    for (auto& handle : casings_) {
        Casing& casing = *handle;
        if (!casing.resting) {
            const float previousY = casing.position.y;

            // 重力を少し強めて、遠くへ流れる前に回転しながら落下させる。
            casing.velocity.y -= 0.014f;
            casing.position = Add(casing.position, casing.velocity);
            casing.rotation = Add(casing.rotation, casing.angularVelocity);

            // 排出先の床コライダーを調べ、段差のある床でも上面に着地させる。
            float floorY = -FLT_MAX;
            if (floorColliders_) {
                for (const LevelColliderData& floor : *floorColliders_) {
                    if (!floor.hasCollider || floor.type != "BOX") {
                        continue;
                    }
                    if (std::abs(casing.position.x - floor.center.x) > floor.size.x * 0.5f ||
                        std::abs(casing.position.z - floor.center.z) > floor.size.z * 0.5f) {
                        continue;
                    }
                    const float topY = floor.center.y + floor.size.y * 0.5f;
                    // 薬莢より上にある床へ飛び上がらないようにする。
                    if (topY <= previousY + 0.01f) {
                        floorY = (std::max)(floorY, topY);
                    }
                }
            }
            if (floorY != -FLT_MAX) {
                casing.floorY = floorY;
            }

            // 筒の傾きから下端までの高さを求め、回転中も床へ埋まらないようにする。
            const Matrix4x4 rotation = MakeAffineMatrix(
                Vector3{ 1.0f, 1.0f, 1.0f }, casing.rotation, Vector3{});
            const float axisY = std::clamp(std::abs(rotation.m[1][1]), 0.0f, 1.0f);
            const float supportHeight = kHalfLength * axisY +
                kRadius * std::sqrt((std::max)(0.0f, 1.0f - axisY * axisY));

            if (casing.position.y <= casing.floorY + supportHeight) {
                casing.position.y = casing.floorY + supportHeight;
                if (casing.velocity.y < -0.04f) {
                    // 床に当たるたびに跳ねる力、横移動、回転を弱める。
                    casing.velocity.y *= -0.30f;
                    casing.velocity.x *= 0.60f;
                    casing.velocity.z *= 0.60f;
                    casing.angularVelocity.x *= 0.55f;
                    casing.angularVelocity.y *= 0.55f;
                    casing.angularVelocity.z *= 0.55f;
                } else {
                    // 小さな跳ね返りになったら横倒しにして床へ残す。
                    casing.resting = true;
                    casing.velocity = {};
                    casing.angularVelocity = {};
                    casing.rotation.x = 1.5707963f;
                    casing.rotation.z = 0.0f;
                    casing.position.y = casing.floorY + kRadius;
                }
            }
        }

        // 最後の30フレームで薄くし、約3秒経過したら削除する。
        --casing.lifeFrames;
        const float alpha = std::clamp(static_cast<float>(casing.lifeFrames) / 30.0f, 0.0f, 1.0f);
        casing.object->SetColor({ 0.90f, 0.65f, 0.23f, alpha });
        casing.object->SetTranslate(casing.position);
        casing.object->SetRotate(casing.rotation);
        casing.object->Update();
    }

    // 寿命切れの薬莢をプールへ返し、描画リソースを次の排出へ回す。
    casings_.erase(
        std::remove_if(casings_.begin(), casings_.end(),
            [](const auto& casing) { return casing->lifeFrames <= 0; }),
        casings_.end());
}

// マウスで決めた位置を目標にして着地を予測し、手持ちのときだけ投げる。
void Player::UpdateGrenadeAim(Camera* camera)
{
    grenadeLandingPreview_.reset();
    grenadeTrajectoryPreview_.clear();
    if (!grenadeEquipped_) { return; }
    if (!camera || !input_->HasKeyboardFocus() || (!unlimitedGrenades_ && grenadeCount_ <= 0)) {
        CancelGrenadeAim();
        return;
    }

    heldGrenade_->SetCamera(camera);

    // マウスから伸ばした線を、プレイヤーの足元と同じ高さの平面に交差させる。
    const Vector3 playerPosition = object_->GetTranslate();
    const float floorY = playerPosition.y - colliderRadius_;
    Vector3 rayStart{}, rayEnd{};
    if (!PlayerBullet::GetMouseRay(camera, input_, rayStart, rayEnd)) {
        return;
    }
    const float rayDy = rayEnd.y - rayStart.y;
    if (std::abs(rayDy) <= 0.00001f) {
        return;
    }

    const float t = (floorY - rayStart.y) / rayDy;
    if (t < 0.0f || t > 1.0f) {
        return;
    }
    const float dx = rayStart.x + (rayEnd.x - rayStart.x) * t - playerPosition.x;
    const float dz = rayStart.z + (rayEnd.z - rayStart.z) * t - playerPosition.z;
    const float mouseDistance = std::hypot(dx, dz);
    if (mouseDistance <= 0.001f) {
        return;
    }

    // プレイヤーから指定した位置までの距離を、最短・最長距離に収める。
    constexpr float kMinThrowDistance = 3.0f;
    constexpr float kMaxThrowDistance = 12.0f;
    const float distance = std::clamp(mouseDistance, kMinThrowDistance, kMaxThrowDistance);
    const float directionX = dx / mouseDistance;
    const float directionZ = dz / mouseDistance;
    const Vector3 target{
        playerPosition.x + directionX * distance,
        floorY,
        playerPosition.z + directionZ * distance
    };
    Vector3 throwPosition{
        playerPosition.x + directionX * grenadeMuzzleDistance_,
        playerPosition.y + grenadeSpawnHeight_,
        playerPosition.z + directionZ * grenadeMuzzleDistance_
    };
    // 骨の位置が取れないときは、プレイヤーの少し上かつ前方から投げる。
    GetGrenadeHandPosition(throwPosition);
    const Vector3 throwVelocity = PlayerGrenade::CalculateThrowVelocity(throwPosition, target);

    Vector3 landing{};
    if (PlayerGrenade::TryPredictFirstLanding(
            throwPosition, throwVelocity, floorColliders_, wallColliders_,
            landing, grenadeTrajectoryPreview_)) {
        grenadeLandingPreview_ = landing;
    }

    if (suppressFireUntilRelease_ || !input_->TriggerMouseLeft()) {
        return;
    }

    // 予測と同じ開始位置・初速で、実際のグレネードを生成する。
    auto grenade = std::make_unique<PlayerGrenade>();
    grenade->Initialize(
        object3dCommon_,
        camera,
        throwPosition,
        throwVelocity,
        floorColliders_,
        wallColliders_);

    grenades_.push_back(std::move(grenade));

    // 投げた瞬間に予測表示を消し、同じクリックでナイフや銃が出るのを防ぐ。
    CancelGrenadeAim();
    SuppressFireUntilRelease();
    // チュートリアルでは練習を続けられるよう、残数を維持する。
    if (!unlimitedGrenades_) {
        --grenadeCount_;
    }
}

void Player::UpdateGrenades()
{
    // 投げた全グレネードの物理挙動と爆発タイマーを更新する
    for (auto& grenade : grenades_) {
        grenade->Update();

        Vector3 explosionPosition{};
        if (grenade->ConsumeExplosion(explosionPosition)) {
            // 爆発位置へパーティクルを出し、Sceneへシェイク開始を要求する
            EmitGrenadeExplosion(explosionPosition);
            grenadeShakeRequested_ = true;

            // Scene側で敵への即死判定に使う爆発位置を保存する
            pendingGrenadeExplosions_.push_back(explosionPosition);
        }
    }

    // Explodeが終わったグレネードを一覧から削除する
    grenades_.erase(
        std::remove_if(
            grenades_.begin(),
            grenades_.end(),
            [](const std::unique_ptr<PlayerGrenade>& grenade) {
                return grenade->IsDead();
            }),
        grenades_.end());
}

bool Player::ConsumeGrenadeShakeRequest()
{
    // 要求が無ければカメラを揺らさない
    if (!grenadeShakeRequested_) {
        return false;
    }

    // 同じ爆発で何度も揺れないよう、返すと同時に要求を下ろす
    grenadeShakeRequested_ = false;
    return true;
}

std::vector<Vector3> Player::ConsumeGrenadeExplosions()
{
    // 保存中の爆発位置を呼び出し側へ移し、Player側を空にする
    std::vector<Vector3> explosions;
    explosions.swap(pendingGrenadeExplosions_);
    return explosions;
}

std::vector<Vector3> Player::ConsumeBulletShockwavePositions()
{
    // 保存中の発射位置を呼び出し側へ移し、Player側を空にする
    std::vector<Vector3> positions;
    positions.swap(pendingBulletShockwavePositions_);
    return positions;
}

void Player::EmitGrenadeExplosion(const Vector3& explosionPosition)
{
    if (!particleSystem_) {
        return;
    }

    // 爆発ごとに飛ぶ方向と大きさを変える乱数を用意する
    static std::mt19937 randomEngine(std::random_device{}());
    std::uniform_real_distribution<float> horizontalDistribution(-1.0f, 1.0f);
    std::uniform_real_distribution<float> upwardDistribution(0.25f, 1.0f);
    std::uniform_real_distribution<float> speedDistribution(3.0f, 6.5f);
    std::uniform_real_distribution<float> sizeDistribution(0.90f, 1.80f);
    std::uniform_real_distribution<float> lifeDistribution(0.30f, 0.65f);

    // 中心から全方向へ火球の粒子を飛ばす
    constexpr int kExplosionParticleCount = 80;
    for (int index = 0; index < kExplosionParticleCount; ++index) {
        Vector3 direction = {
            horizontalDistribution(randomEngine),
            upwardDistribution(randomEngine),
            horizontalDistribution(randomEngine)
        };
        direction = Normalize(direction);

        const float speed = speedDistribution(randomEngine);
        const float size = sizeDistribution(randomEngine);

        Vector3 velocity = {
            direction.x * speed,
            direction.y * speed,
            direction.z * speed
        };

        // 中心は黄色、外へ飛ぶ粒子は赤橙色を混ぜる
        Vector4 color = (index % 3 == 0)
            ? Vector4{ 1.0f, 0.20f, 0.015f, 0.70f }
            : Vector4{ 1.0f, 0.58f, 0.045f, 0.78f };

        particleSystem_->Emit(
            explosionPosition,
            { size, size, size },
            velocity,
            color,
            lifeDistribution(randomEngine));
    }

    // 爆発中心へ短時間だけ大きな白黄色の閃光を重ねる
    particleSystem_->Emit(
        explosionPosition,
        { 6.5f, 6.5f, 6.5f },
        { 0.0f, 0.0f, 0.0f },
        { 1.0f, 0.90f, 0.42f, 0.85f },
        0.16f);

    // 少し遅れて残る赤い火球を中心へ追加する
    particleSystem_->Emit(
        explosionPosition,
        { 4.2f, 4.2f, 4.2f },
        { 0.0f, 0.35f, 0.0f },
        { 0.95f, 0.12f, 0.015f, 0.62f },
        0.48f);

    if (grenadeSmokeParticleSystem_) {
        // 小さい粒子を多数重ね、上へ漂いながら長く残る細かな煙を作る
        std::uniform_real_distribution<float> smokeSideDistribution(-1.05f, 1.05f);
        std::uniform_real_distribution<float> smokeUpDistribution(0.30f, 1.15f);
        std::uniform_real_distribution<float> smokeSizeDistribution(0.55f, 1.20f);
        std::uniform_real_distribution<float> smokeLifeDistribution(1.3f, 2.3f);

        constexpr int kSmokeParticleCount = 64;
        for (int index = 0; index < kSmokeParticleCount; ++index) {
            const float smokeSize = smokeSizeDistribution(randomEngine);
            Vector3 smokePosition = {
                explosionPosition.x + smokeSideDistribution(randomEngine) * 0.55f,
                explosionPosition.y + 0.25f,
                explosionPosition.z + smokeSideDistribution(randomEngine) * 0.55f
            };
            Vector3 smokeVelocity = {
                smokeSideDistribution(randomEngine),
                smokeUpDistribution(randomEngine),
                smokeSideDistribution(randomEngine)
            };

            // 濃い灰色と焦げ茶色を混ぜ、火球とは別の煙に見せる
            Vector4 smokeColor = (index % 3 == 0)
                ? Vector4{ 0.16f, 0.11f, 0.08f, 0.27f }
                : Vector4{ 0.12f, 0.12f, 0.12f, 0.22f };

            grenadeSmokeParticleSystem_->Emit(
                smokePosition,
                { smokeSize, smokeSize, smokeSize },
                smokeVelocity,
                smokeColor,
                smokeLifeDistribution(randomEngine));
        }
    }
}

void Player::UpdateBullets()
{
    // プレイヤー弾を更新する
    for (auto& bullet : bullets_) {
        // 敵・ボスへの判定後に、命中位置までの軌跡を生成する。
        bullet->Update(true);
    }

    // 消えたプレイヤー弾のハンドルを外し、描画リソースごとプールへ返す。
    bullets_.erase(
        std::remove_if(
            bullets_.begin(),
            bullets_.end(),
            [](const auto& bullet) {
                return bullet->IsDead();
            }),
        bullets_.end());
}

void Player::RotateToMouse(Camera* camera, bool snap)
{
    if (!object_ || !input_ || !camera) {
        return;
    }

    // プレイヤーの位置を取る
    Vector3 playerPosition = object_->GetTranslate();

    // マウス方向への向きを計算する
    Vector3 direction = PlayerBullet::CalcDirectionToMouseGround(
        playerPosition,
        camera,
        input_);

    // 方向がない場合は回転しない
    if (direction.x == 0.0f && direction.z == 0.0f) {
        return;
    }

    // 角度の境界をまたいでも最短方向へ回し、構え中は素早く狙いへ追従する。
    const float targetYaw = std::atan2(direction.x, direction.z) + frontAngleOffset_;
    const float difference = std::atan2(std::sin(targetYaw - rotate_.y), std::cos(targetYaw - rotate_.y));
    const float followRate = input_->PushMouseRight() ? 0.55f : 0.32f;
    rotate_.y = snap ? targetYaw : rotate_.y + difference * followRate;

    // 回転を反映する
    object_->SetRotate(rotate_);
}

void Player::ResolveBulletHit(size_t index, float hitTime, bool countAsShotHit)
{
    // 無効な番号や処理済みの弾は受け付けず、所有する弾だけを変更する。
    if (index >= bullets_.size() || !bullets_[index] || bullets_[index]->IsDead() ||
        !std::isfinite(hitTime)) { return; }
    PlayerBullet& bullet = *bullets_[index];
    if (countAsShotHit) { RecordShotHit(bullet); }
    bullet.OnHit(std::clamp(hitTime, 0.0f, 1.0f));
}

void Player::FinishBulletUpdate(size_t index)
{
    // 命中した弾も含め、保留されている演出を一度だけ確定する。
    if (index < bullets_.size() && bullets_[index]) { bullets_[index]->FinishUpdate(); }
}

void Player::RecordShotHit(const PlayerBullet& bullet)
{
    // 既に別の散弾で命中している発砲は、もう一度数えない。
    const size_t number = bullet.GetShotNumber();
    if (number == 0 || number > shotHits_.size() || shotHits_[number - 1]) { return; }
    shotHits_[number - 1] = true;
    ++hitShotCount_;
}

void Player::Respawn()
{
    CancelKnifeSwing();
    // 復活時は3個へ補充し、復活前の投擲や爆発を持ち越さない。
    grenadeCount_ = kInitialGrenadeCount;
    grenades_.clear();
    CancelGrenadeAim();
    pendingGrenadeExplosions_.clear();
    grenadeShakeRequested_ = false;

    // 復活前の薬莢や血だまりを残さず、演出も初期状態へ戻す。
    casings_.clear();
    bloodPoolLayers_.clear();
    muzzleLightFrames_ = 0; // 復活前の発射光も消す。

    // HPを最大まで戻す
    hp_ = maxHp_;

    // 死亡状態を解除する
    state_->OnRespawn(*this);

    // 被弾状態を解除する
    isHit_ = false;
    knockbackVelocity_ = {}; // 復活時に被弾前の勢いを持ち越さない。
    dodgeRoll_.Cancel();
    rollCooldown_ = 0;

    // 無敵時間をリセットする
    invincibleTimer_ = 0;

    // BlenderのJSONから読み込んだ開始位置へ戻す
    translate_ = spawnPosition_;

    // 前フレーム位置も開始位置へそろえる
    prevPos_ = spawnPosition_;

    // 落下速度をリセットする
    velocityY_ = 0.0f;

    // 接地状態をリセットして次の更新で再判定する
    onGround_ = false;

    // プレイヤーの向きを初期状態へ戻す
    rotate_ = { 0.0f, 0.0f, 0.0f };

    // 3Dオブジェクトにも座標と回転を反映する
    if (object_) {
        object_->SetTranslate(translate_);
        object_->SetRotate(rotate_);
        object_->SetColor({ 1.0f, 1.0f, 1.0f, 1.0f });
        // 復活時に直前の射撃や走行モーションを引き継がない。
        object_->StopAnimationOverlay();
        object_->SetAnimationParentCorrectionEnabled(false);
        attackMode_ = AttackMode::Knife;
        PlayMotion(Motion::KnifeIdle, true);
        object_->Update();
    }
}


void Player::ResolveGroundHeight(Vector3& pos)
{
    // 床コライダーが無ければ何もしない
    if (!floorColliders_) {
        return;
    }

    bool foundGround = false;
    float bestGroundY = -FLT_MAX;

    // プレイヤーの今の XZ 座標が乗っている床を探す
    for (const LevelColliderData& collider : *floorColliders_) {
        // BOX collider 以外は今は使わない
        if (!collider.hasCollider || collider.type != "BOX") {
            continue;
        }

        float halfX = collider.size.x * 0.5f;
        float halfY = collider.size.y * 0.5f;
        float halfZ = collider.size.z * 0.5f;

        float minX = collider.center.x - halfX;
        float maxX = collider.center.x + halfX;
        float minZ = collider.center.z - halfZ;
        float maxZ = collider.center.z + halfZ;

        // プレイヤーがこの床の上にいるかを XZ で判定する
        if (pos.x < minX || pos.x > maxX || pos.z < minZ || pos.z > maxZ) {
            continue;
        }

        // 床の上面 Y を求める
        float groundY = collider.center.y + halfY;

        // いちばん高い床を採用する
        if (!foundGround || groundY > bestGroundY) {
            bestGroundY = groundY;
            foundGround = true;
        }
    }

    // 見つかった床の上にプレイヤーを乗せる
    if (foundGround) {
        pos.y = bestGroundY + colliderRadius_ ;
    }
}

void Player::ResolveWallCollision(Vector3& pos)
{
    if (!wallColliders_) {
        return;
    }

    const float radius = colliderRadius_;

    for (const LevelColliderData& collider : *wallColliders_) {
        if (!collider.hasCollider || collider.type != "BOX") {
            continue;
        }

        // 壁をプレイヤーの半径ぶん広げ、プレイヤーの中心が入れる範囲を判定する。
        const float minX = collider.center.x - collider.size.x * 0.5f - radius;
        const float maxX = collider.center.x + collider.size.x * 0.5f + radius;
        const float minZ = collider.center.z - collider.size.z * 0.5f - radius;
        const float maxZ = collider.center.z + collider.size.z * 0.5f + radius;

        // 境界に触れているだけなら、壁に沿って移動できる。
        if (pos.x <= minX || pos.x >= maxX ||
            pos.z <= minZ || pos.z >= maxZ) {
            continue;
        }

        // 前の位置があった側へ、判定に使った境界値で押し戻す。
        if (prevPos_.x <= minX) {
            pos.x = minX;
        } else if (prevPos_.x >= maxX) {
            pos.x = maxX;
        } else if (prevPos_.z <= minZ) {
            pos.z = minZ;
        } else if (prevPos_.z >= maxZ) {
            pos.z = maxZ;
        }
    }
}

void Player::UpdateRenderOnly()
{
    // デバッグカメラへ切り替えた直後も、発射光だけは時間で消す。
    if (muzzleLightFrames_ > 0) {
        --muzzleLightFrames_;
    }

    // // 本体オブジェクトがあればカメラ反映用に更新する
    if (object_) {
        object_->Update();
        // デバッグカメラ中の点灯プレビューも現在の銃口へ合わせる。
        muzzleLightPosition_ = GetEquippedMuzzlePosition();
    }

    // // 弾も見た目だけ更新する
    for (auto& bullet : bullets_) {
        if (!bullet->IsDead()) {
            bullet->Update();
        }
    }
}

// 銃は描画資源を持たず、弾の生成が成功した結果だけを受け取る。
bool Player::FireSelectedGun(Camera* camera, const GunTrigger& trigger, const Vector3* aimTarget) {
    GunFireContext context;
    context.emitBullet = [this,camera,aimTarget](float spread) { return FireBullet(camera,spread,aimTarget); };
    context.emitScatter = [this,camera](const ScatterShot& pattern) { return FireShotgun(camera,pattern); };
    return GetSelectedGun().TryFire(trigger,context);
}
