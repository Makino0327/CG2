#include <cstdint>
#include "TitleScene.h"
#include <numbers>
#include "../../Engine/Utils/FrameTiming.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <thread>
#include "../../Engine/Graphics3D/Object3d/Object3d.h"
#include "../../Engine/Graphics3D/Object3d/Object3dCommon.h"
#include "../../Engine/Graphics3D/Model/ModelManager.h"
#include "../../Engine/Graphics2D/Sprite/Sprite.h"
#include "../../Engine/Graphics2D/Sprite/SpriteCommon.h"
#include "../../Engine/Particle/Particle.h"
#include "../../Engine/Input/Input.h"
#include "../../Engine/Base/Offscreen/OffscreenRenderer.h"
#include "../../Engine/Base/WinApp/WinApp.h"
#include "../../Game/Camera/Camera.h"
#include "../../Game/Enemy/Enemy.h"
#include "../../Game/Player/PlayerBullet.h"
#include "../../Game/Player/PlayerMuzzle.h"
#include "../../Game/Player/HeldWeapon.h"
#include "../../Game/Common/AnimationBranch.h"
#include "../../Game/Player/ShootingBloom.h"
#include "../SceneManager.h"
#include "../GamePlay/GamePlayScene.h"

namespace {
    // デモの旋回・追跡で方向がゼロに近い場合の判定。
    const float kTitleDirectionEpsilonSquared = 0.0001f;
    const float kTitleDirectionEpsilon = 0.0001f;

    // タイトルで敵に射撃を始める距離。
    const float kTitleShotgunRange = 10.0f;
    const float kTitleRifleRange = 14.0f;

    // タイトルのデモで使うプールの最大数と事前生成数。
    constexpr size_t kTitleBulletCapacity = 128;
    constexpr size_t kTitleFragmentCapacity = 256;
    constexpr size_t kTitleBulletPrewarmCount = 32;
    constexpr size_t kTitleFragmentPrewarmCount = 28;
    constexpr std::int32_t kTitleShotgunIntervalFrames = 46;

    static_assert(kTitleBulletPrewarmCount <= kTitleBulletCapacity);
    static_assert(kTitleFragmentPrewarmCount <= kTitleFragmentCapacity);

    // タイトル画面の色と文字の出入り、選択表示の時間。
    const float kTitleLogoDelayFrames = 8.0f;
    const float kTitleMenuDelayFrames = 22.0f;
    const float kTitleRevealFrames = 48.0f;
    const float kTitleLogoSettleFrames = 72.0f;
    const float kTitleLogoInitialScaleGain = 0.018f;
    const std::int32_t kTitlePowerCycleFrames = 480;
    const float kTitleDipOpacity = 0.84f;
    const float kTitleBaseOpacity = 0.97f;
    const float kTitleOpacityVariation = 0.03f;
    const float kTitleOpacityFrequency = 0.018f;
    const float kMenuSelectionSpeed = 0.16f;
    const float kMenuIdleLabelOpacity = 0.42f;
    const float kMenuSelectedOpacityGain = 0.58f;
    const float kMenuUnderlineBaseWidth = 26.0f;
    const float kMenuUnderlineSelectedGain = 50.0f;
    const float kMenuUnderlineOpacity = 0.65f;
    const float kTitleEnemyOrbitDepthScale = 0.75f;
    const float kTitleAimBlendSeconds = 0.22f;
    const float kTitleMinShotSpeedScale = 0.85f;
    const float kTitleMaxShotSpeedScale = 1.08f;

    // ロゴは中央位置を基準に、拡大中も中央からずれないようにする。
    const cg2Engine::Vector2 kTitleLogoCenter{ 640.0f, 236.0f };
    const cg2Engine::Vector2 kTitleLogoSize{ 900.0f, 132.0f };
    const cg2Engine::Vector2 kTitleLogoPosition{
        kTitleLogoCenter.x - kTitleLogoSize.x * 0.5f,
        kTitleLogoCenter.y - kTitleLogoSize.y * 0.5f
    };
    constexpr std::int32_t kTitlePowerDipFrames[] = { 401, 402, 409 };
    const cg2Engine::Vector2 kTitleMistFrontPosition{ -120.0f, 350.0f };
    const cg2Engine::Vector2 kTitleMistBackPosition{ -180.0f, 80.0f };
    const cg2Engine::Vector2 kTitleButtonLabelSize{ 240.0f, 36.0f };
    const float kTitleButtonLabelX = 520.0f;
    const float kTitleButtonLabelYOffset = 2.0f;
    const float kTitleUnderlineYOffset = 40.0f;
    const cg2Engine::Vector3 kTitleMenuIndicatorRgb{ 0.61f, 0.14f, 0.14f };
    const cg2Engine::Vector3 kTitleMenuUnderlineRgb{ 0.70f, 0.63f, 0.61f };

    // プレイヤーの位置と、武器を切り替える時間（60FPSで6秒）
    constexpr cg2Engine::Vector3 kPlayerPosition{ 0.0f, 1.0f, 0.0f };
    // 描画と銃口の座標変換で、同じ大きさと足元補正を使う。
    constexpr cg2Engine::Vector3 kPlayerScale{ 2.4f, 2.4f, 2.4f };
    constexpr cg2Engine::Vector3 kPlayerModelOffset{ 0.0f, 2.0f / 3.0f - 1.0f / kPlayerScale.y, 0.0f };
    constexpr std::int32_t kWeaponDuration = 360;
    constexpr float kPi = 3.14159265f;
    // 横長のロゴの下へ、余白を取って文字だけのメニューを並べる
    constexpr float kButtonX = 500.0f;
    constexpr float kButtonWidth = 280.0f;
    constexpr float kButtonHeight = 44.0f;
    constexpr float kButtonY[] = { 460.0f, 514.0f, 568.0f };
    // メニューの並び。表示順と選択番号をそろえる
    enum MenuButton { kMenuStart, kMenuTutorial, kMenuQuit, kMenuCount };
    // 読み込み完了後、約1.5秒かけて黒画面からタイトル全体を浮かび上がらせる。
    constexpr std::int32_t kTitleFadeFrames = 90;

    // 演出の始まりと終わりを滑らかにする補間曲線
    float SmoothStep01(float value) {
        const float t = std::clamp(value,0.0f,1.0f);
        return t*t*(3.0f-2.0f*t);
    }

    // 敵の数は少し増やしつつ、1体ずつの撃破演出は見せる
    constexpr std::int32_t kMaxEnemies = 9;
    constexpr std::int32_t kInitialEnemies = 5;
    constexpr std::int32_t kSpawnInterval = 65;
    // 出現位置は画面に映る床の範囲より外側にして、歩いて入ってくるようにする
    constexpr float kEnemySpawnRadiusMin = 34.0f;
    constexpr float kEnemySpawnRadiusMax = 42.0f;
    // 本編の床の上面(0.0) + 敵コライダー半径(1.0)
    constexpr float kEnemyHeight = 1.0f;
    // プレイヤーが敵の方へ向き直る速さ(1フレームで残り角度の何割回るか)と最大回転量
    constexpr float kTurnRate = 0.18f;
    constexpr float kMaxTurnSpeed = 0.20f;
    // この角度まで向き直ったら撃つ
    constexpr float kFireAngleTolerance = 0.15f;

    // 角度を -PI ～ PI に収める
    float WrapAngle(float angle) {
        while (angle > std::numbers::pi_v<float>) { angle -= (2.0f * std::numbers::pi_v<float>); }
        while (angle < -std::numbers::pi_v<float>) { angle += (2.0f * std::numbers::pi_v<float>); }
        return angle;
    }
    constexpr float kEnemyStopDistance = 2.3f;

    // 本編Playerと同じ射撃パラメータ
    constexpr float kBulletSpeed = 1.4f;
    constexpr std::int32_t kAssaultFireInterval = 6;
    constexpr float kAssaultSpreadIncrease = 0.008f;
    constexpr float kAssaultMaxSpreadAngle = 0.08f;
    constexpr std::int32_t kShotgunPelletCount = 5;
    constexpr float kShotgunSpreadAngle = 0.34f;
    constexpr float kShotgunRandomSpreadAngle = 0.08f;

    // 本編と同じ、ワールド座標から衝撃波用の画面UVへの変換
    bool TryConvertWorldToScreenUV(const cg2Engine::Vector3& p, const cg2Engine::Matrix4x4& m, cg2Engine::Vector2& outUV) {
        const float clipX = p.x*m.m[0][0]+p.y*m.m[1][0]+p.z*m.m[2][0]+m.m[3][0];
        const float clipY = p.x*m.m[0][1]+p.y*m.m[1][1]+p.z*m.m[2][1]+m.m[3][1];
        const float clipW = p.x*m.m[0][3]+p.y*m.m[1][3]+p.z*m.m[2][3]+m.m[3][3];
        if (clipW <= 0.0f) { return false; }
        outUV.x = (clipX/clipW+1.0f)*0.5f;
        outUV.y = (1.0f-clipY/clipW)*0.5f;
        return outUV.x >= 0.0f && outUV.x <= 1.0f && outUV.y >= 0.0f && outUV.y <= 1.0f;
    }
}

// タイトル自身を状態の持ち主とし、画面の進行は現在の状態へ委譲する。
class TitleScene::State {
public:
    virtual ~State() = default;
    virtual void Update(TitleScene& owner) const = 0;
    virtual bool CanSelect() const { return false; }
    virtual bool IsStarting() const { return false; }
    virtual bool CanLeave(const TitleScene&) const { return true; }
    virtual void OnStart(TitleScene&, bool) const {}
};

class TitleScene::AppearingState final : public TitleScene::State {
public:
    void Update(TitleScene& owner) const override {
        ++owner.frame_;
        owner.UpdateDemo();
        if (owner.frame_ > kTitleFadeFrames + 1) { owner.ChangeState(GetState<MenuState>()); }
        owner.UpdateMenu();
    }
};

class TitleScene::MenuState final : public TitleScene::State {
public:
    bool CanSelect() const override { return true; }
    void Update(TitleScene& owner) const override {
        ++owner.frame_;
        owner.UpdateDemo();
        owner.UpdateMenu();
    }
    void OnStart(TitleScene& owner, bool tutorial) const override {
        owner.ChangeState(GetState<StartingState>());
        owner.transitionFrame_ = 0;
        assert(owner.preparedGamePlay_);
        if (tutorial) { owner.preparedGamePlay_->EnableTutorial(); }
        // 準備済みの本編へ遷移を要求し、画面破壊の完了まではこの状態で待つ。
        owner.GetSceneManager()->SetNextInitializedScene(std::move(owner.preparedGamePlay_));
        if (owner.GetContext().offscreenRenderer) {
            owner.GetContext().offscreenRenderer->StopShockwave();
            owner.GetContext().offscreenRenderer->StartScreenShatter({ 0.5f, 0.5f });
        }
    }
};

class TitleScene::StartingState final : public TitleScene::State {
public:
    bool IsStarting() const override { return true; }
    bool CanLeave(const TitleScene& owner) const override {
        return !owner.GetContext().offscreenRenderer || !owner.GetContext().offscreenRenderer->IsScreenShatterPlaying();
    }
    void Update(TitleScene& owner) const override {
        ++owner.transitionFrame_;
        const std::int32_t breakFrame = static_cast<std::int32_t>(std::ceil((cg2Engine::ScreenShatter::kBulletFlightTime + cg2Engine::ScreenShatter::kBreakDelay)  * cg2Engine::frameTiming::kFramesPerSecond));
        const float scanFrame = static_cast<float>(std::max(0, owner.transitionFrame_ - breakFrame));
        owner.transitionScan_.Update(scanFrame, static_cast<float>(owner.transitionFrame_ >= breakFrame));
    }
};

template<class T>
const TitleScene::State& TitleScene::GetState() { static const T sTate; return sTate; }
void TitleScene::ChangeState(const State& state) { state_ = &state; }
bool TitleScene::IsStarting() const { return state_->IsStarting(); }
TitleScene::TitleScene() : state_(&GetState<AppearingState>()), bulletPool_(kTitleBulletCapacity),
    fragmentPool_(std::make_shared<cg2Engine::ObjectPool<cg2Engine::Object3d>>(kTitleFragmentCapacity)) {}
TitleScene::~TitleScene() = default;

std::unique_ptr<cg2Engine::Object3d> TitleScene::CreateObject(const char* model, const cg2Engine::Vector3& position,
    const cg2Engine::Vector3& scale, const cg2Engine::Vector4& color) {
    // タイトル用オブジェクトの共通設定をまとめる
    auto object = std::make_unique<cg2Engine::Object3d>();
    object->Initialize(GetContext().object3dCommon);
    object->SetCamera(GetContext().camera);
    object->SetModel(model);
    object->SetTranslate(position);
    object->SetScale(scale);
    object->SetColor(color);
    object->SetLightingType(cg2Engine::LightingType::kNone);
    object->Update();
    return object;
}

cg2Engine::Sprite* TitleScene::CreateUiRect(const cg2Engine::Vector2& position, const cg2Engine::Vector2& size, const cg2Engine::Vector4& color) {
    // 白いテクスチャへ色を付け、背景と枠線を作る
    cg2Engine::Sprite* sprite = CreateUiTexture("Resources/white1x1.png",position,size);
    sprite->SetColor(color);
    return sprite;
}

cg2Engine::Sprite* TitleScene::CreateUiTexture(const char* path, const cg2Engine::Vector2& position, const cg2Engine::Vector2& size) {
    // 実行時のフォント読み込みを避け、生成済みの画像をそのまま配置する
    auto sprite = std::make_unique<cg2Engine::Sprite>();
    sprite->Initialize(GetContext().spriteCommon, directionalLightResource_.Get(), path);
    sprite->SetPosition(position);
    sprite->SetSize(size);
    sprite->Update();
    cg2Engine::Sprite* result = sprite.get();
    uiSprites_.push_back(std::move(sprite));
    return result;
}

cg2Engine::Sprite* TitleScene::CreateUiLabel(std::int32_t row, const cg2Engine::Vector2& position, const cg2Engine::Vector2& size) {
    // 文字画像の指定行を切り出す。日本語フォントの実行時読み込みは不要
    auto sprite = std::make_unique<cg2Engine::Sprite>();
    sprite->Initialize(GetContext().spriteCommon, directionalLightResource_.Get(), "Resources/title/menu_labels.png");
    sprite->SetTextureLeftTop({ row == 2 ? 0.0f : 256.0f, static_cast<float>(row * 64) });
    sprite->SetTextureSize({ row == 2 ? 1024.0f : 512.0f, 64.0f });
    sprite->SetPosition(position);
    sprite->SetSize(size);
    sprite->Update();
    cg2Engine::Sprite* result = sprite.get();
    uiSprites_.push_back(std::move(sprite));
    return result;
}

void TitleScene::Initialize() {
    // 即時初期化でも、本編を準備してからタイトルを作る順序を守る。
    BeginInitialize();
    while (!ContinueInitialize()) { std::this_thread::yield(); }
}

void TitleScene::BeginInitialize() {
    if (initialized_ || preparedGamePlay_) { return; }
    // 本編のモデル・モーション・UI・配置物を、タイトル表示前に作っておく。
    preparedGamePlay_ = std::make_unique<GamePlayScene>();
    preparedGamePlay_->SetSceneManager(GetSceneManager());
    preparedGamePlay_->SetContext(GetContext());
    preparedGamePlay_->BeginInitialize();
}

bool TitleScene::ContinueInitialize() {
    if (initialized_) { return true; }
    if (!preparedGamePlay_) { BeginInitialize(); }
    // 準備中は待機で止めず、Loading画面の描画とウィンドウの操作へ戻る。
    if (!preparedGamePlay_->ContinueInitialize()) { return false; }
    // 本編の準備で使ったカメラ設定などは、この後のタイトル初期化で設定し直す。
    InitializeTitle();
    return true;
}

void TitleScene::InitializeTitle() {
    if (initialized_) { return; }
    initialized_ = true;
    assert(GetContext().camera && GetContext().input && GetContext().dxCommon);
    frame_ = spawnTimer_ = fireTimer_ = weaponTimer_ = 0;
    muzzleLightFrames_ = 0; // タイトルへ戻った時に前の発射光を残さない。
    selectedButton_ = 0;
    buttonSelection_.fill(0.0f);
    ChangeState(GetState<AppearingState>());
    weapon_ = DemoWeapon::kAssaultRifle;
    playerYaw_ = 0.0f;
    assaultContinuousShotCount_ = 0;

    // カメラを中央へ寄せ、プレイヤーと敵の戦闘を大きく見せる
    // 高さに合わせて奥行きも調整し、中央を見下ろす構図を保つ
    GetContext().camera->SetTranslate({ 0.0f, 50.0f, -4.6f });
    GetContext().camera->SetRotate({ 1.48f, 0.0f, 0.0f });
    GetContext().camera->Update();
    if (GetContext().isDebugMode) { *GetContext().isDebugMode = false; }
    if (GetContext().offscreenRenderer) {
        // 前のシーンの死亡・構え演出をタイトルへ持ち越さない
        GetContext().offscreenRenderer->ResetDamageFeedback();
        GetContext().offscreenRenderer->SetPostEffectType(cg2Engine::PostEffectType::kCopy);
        for (std::int32_t effect = 0; effect < static_cast<std::int32_t>(cg2Engine::PostEffectType::kCount); ++effect) {
            GetContext().offscreenRenderer->SetPostEffectEnabled(static_cast<cg2Engine::PostEffectType>(effect), false);
        }
        // 背景の弾と発射炎を光らせる。ロゴやメニューはこの処理の後に描画する。
        GetContext().offscreenRenderer->SetPostEffectEnabled(cg2Engine::PostEffectType::kBloom, true);
        // 本編と同じ銃の衝撃波サイズにする
        GetContext().offscreenRenderer->SetShockwaveMaxRadius(0.10f);
    }

    // 本編と同じモデルを使い、見た目の雰囲気をつなげる
    auto models = cg2Engine::ModelManager::GetInstance();
    // plane.obj はパーティクルの板ポリに使うので必ず読み込む(無いとエフェクトが描画されない)
    for (const char* model : { "cube.obj", "plane.obj", "player_modular/Swat.gltf", "enemy/enemy.obj", "bullet/bullet.obj" }) {
        models->LoadModel(model);
    }
    Enemy::PreloadZombieAssets();
    // マーカーだけは別のモデルとして保持し、共有マテリアルの赤が床へ反映されるのを防ぐ。
    models->LoadModel("./cube.obj");
    originalCubeTextureIndex_ = models->FindModel("cube.obj")->GetModelData().material.textureIndex;
    directionalLightResource_ = GetContext().dxCommon->CreateBufferResource(sizeof(cg2Engine::DirectionalLight));
    cg2Engine::DirectionalLight* light = nullptr;
    directionalLightResource_->Map(0, nullptr, reinterpret_cast<void**>(&light));
    light->color = { 1, 1, 1, 1 };
    light->direction = { 0, -1, 0 };
    light->intensity = 1.0f;

    // 本編(testScene.json の Floor)と同じ床: cube.obj を (0,-1,0) に 50x1x50 で置く。上面は y=0
    scenery_.push_back(CreateObject("cube.obj", { 0.0f,-1.0f,0.0f }, { 50.0f,1.0f,50.0f }, { 1,1,1,1 }));
    scenery_.back()->SetLightingType(cg2Engine::LightingType::kHalfLambert);
    // 本編と同じプレイヤーモデルを、同じ大きさ・色・ライティングで表示する。
    playerObject_ = CreateObject("player_modular/Swat.gltf", kPlayerPosition, kPlayerScale, { 1,1,1,1 });
    playerObject_->SetLightingType(cg2Engine::LightingType::kHalfLambert);
    // 骨のデバッグ表示を非表示にする。
    playerObject_->SetSkeletonVisible(false);
    // 本編と同じ補正を使い、足元を床の高さに合わせる。
    playerObject_->SetModelOffset(kPlayerModelOffset);
    // 本編と同じライフル・ショットガンのモデルを読み込み、右手首の骨に取り付ける。
    auto* weaponModels = cg2Engine::ModelManager::GetInstance();
    for (const char* model : { heldWeapon::kAssaultRifle.model, heldWeapon::kShotgun.model, heldWeapon::kShotgunPumpModel }) {
        weaponModels->LoadModel(model);
    }
    const auto createWeapon = [this](const char* model) {
        auto weapon = CreateObject(model, kPlayerPosition, { 1,1,1 }, { 1,1,1,1 });
        weapon->SetLightingType(cg2Engine::LightingType::kHalfLambert);
        return weapon;
    };
    heldRifle_ = createWeapon(heldWeapon::kAssaultRifle.model);
    heldShotgun_ = createWeapon(heldWeapon::kShotgun.model);
    heldShotgunPump_ = createWeapon(heldWeapon::kShotgunPumpModel);
    const auto& joints = playerObject_->GetSkeleton().jointMap;
    const auto wrist = joints.find("Wrist.R");
    rightWristJoint_ = wrist == joints.end() ? -1 : wrist->second;
    shotgunPump_.Cancel();

    // 本編の武器ごとの構えと反動を読み込む。反動は上半身だけに重ねる。
    const std::string animationDirectory = "Resources/player_modular";
    rifleAim_ = cg2Engine::LoadAnimationFile(animationDirectory, "SwatRifle.gltf", 0);
    rifleShoot_ = cg2Engine::LoadAnimationFile(animationDirectory, "SwatRifle.gltf", 1);
    shotgunAim_ = cg2Engine::LoadAnimationFile(animationDirectory, "SwatShotgun.gltf", 0);
    shotgunShoot_ = cg2Engine::LoadAnimationFile(animationDirectory, "SwatShotgun.gltf", 1);
    KeepAnimationBranch(rifleShoot_, playerObject_->GetSkeleton(), "Abdomen");
    KeepAnimationBranch(shotgunShoot_, playerObject_->GetSkeleton(), "Abdomen");
    SetDemoWeaponPose(false);
    playerObject_->Update();
    UpdateHeldWeapons();
    // 弾と同じ位置に小さな赤い印を置き、銃口との一致を確認できるようにする。
    showMuzzleMarker_ = true;
    muzzleMarker_ = CreateObject("./cube.obj", GetMuzzlePosition(), { 0.025f,0.025f,0.025f }, { 1,0,0,1 });

    // 本編の Floor と同じ床コライダー。敵の接地と破片の着地に使う
    floorColliders_.clear();
    floorColliders_.push_back({ "BOX", { 0.0f,-1.0f,0.0f }, { 100.0f,2.0f,100.0f }, true });

    // 本編と同じ構成のパーティクル。弾の軌跡・発射炎は加算、血しぶきは通常アルファ
    particleSystem_ = std::make_unique<cg2Engine::ParticleSystem>();
    particleSystem_->Initialize(GetContext().dxCommon, GetContext().particleCommon, GetContext().camera, GetContext().srvManager, cg2Engine::ParticleType::kCircleBurst);
    bloodParticleSystem_ = std::make_unique<cg2Engine::ParticleSystem>();
    bloodParticleSystem_->Initialize(GetContext().dxCommon, GetContext().particleCommon, GetContext().camera, GetContext().srvManager, cg2Engine::ParticleType::kCircleBurst);
    bloodParticleSystem_->SetBlendMode(cg2Engine::ParticleBlendMode::kAlpha);
    enemies_.clear();
    bullets_.clear();
    bulletPool_.Reset();
    bullets_.reserve(bulletPool_.GetCapacity());
    // 表示前に弾を準備し、背景の連射で生成と解放を繰り返さないようにする。
    bulletPool_.Prewarm(kTitleBulletPrewarmCount, [this](PlayerBullet& bullet) { bullet.PrepareResources(GetContext().object3dCommon); });
    fragmentPool_->Prewarm(kTitleFragmentPrewarmCount, [this](cg2Engine::Object3d& object) { object.Initialize(GetContext().object3dCommon); });
    for (std::int32_t i = 0; i < kInitialEnemies; ++i) { SpawnEnemy(kEnemySpawnRadiusMin + static_cast<float>(i) * 2.0f); }
    spawnTimer_ = kSpawnInterval;
    CreateMenu();
    // 読み込み中の黒画面とつながるよう、初期状態ではタイトルを完全に覆う。
    titleFade_ = std::make_unique<cg2Engine::Sprite>();
    titleFade_->Initialize(GetContext().spriteCommon, directionalLightResource_.Get(), "Resources/white2x2.png");
    titleFade_->SetPosition({ 0.0f, 0.0f });
    titleFade_->SetSize({ static_cast<float>(cg2Engine::WinApp::kClientWidth), static_cast<float>(cg2Engine::WinApp::kClientHeight) });
    titleFade_->SetColor({ 0.0f, 0.0f, 0.0f, 1.0f });
    titleFade_->Update();
    transitionScan_.Initialize(GetContext().spriteCommon, directionalLightResource_.Get());
    transitionFrame_ = 0;
    UpdateMenu();
}

void TitleScene::CreateMenu() {
    // 背景の四辺を暗く落とし、赤白のロゴと中央の戦闘へ視線を集める
    titleShade_ = CreateUiTexture("Resources/title/title_shade.png", { 0,0 }, { cg2Engine::WinApp::kClientWidth, cg2Engine::WinApp::kClientHeight });
    titleMist_[0] = CreateUiTexture("Resources/title/title_haze.png", kTitleMistFrontPosition, { 1520,300 });
    titleMist_[1] = CreateUiTexture("Resources/title/title_haze.png", kTitleMistBackPosition, { 1520,250 });
    titleMist_[0]->SetColor({ 0.70f,0.78f,0.80f,0.22f });
    titleMist_[1]->SetColor({ 0.60f,0.67f,0.70f,0.10f });
    titleLogo_ = CreateUiTexture("Resources/title/title_logo.png", kTitleLogoPosition, kTitleLogoSize);

    // 箱や金属枠は描かず、文字・細い下線・小さな赤い印だけで選択を表す
    for (std::int32_t i = 0; i < kMenuCount; ++i) {
        const float y = kButtonY[i];
        buttonHitAreas_[i] = CreateUiRect({ kButtonX,y }, { kButtonWidth,kButtonHeight }, { 0,0,0,0 });
        // チュートリアルの文字だけ別の画像。スタートと終了は menu_labels.png の0行目と1行目
        buttonLabels_[i] = i == kMenuTutorial
            ? CreateUiTexture("Resources/title/tutorial_label.png", { kTitleButtonLabelX, y + kTitleButtonLabelYOffset }, kTitleButtonLabelSize)
            : CreateUiLabel(i == kMenuStart ? 0 : 1, { kTitleButtonLabelX, y + kTitleButtonLabelYOffset }, kTitleButtonLabelSize);
        // 長いチュートリアルの文字にも、スタートと同じ左余白を確保する。
        const float indicatorX = i == kMenuTutorial ? 542.0f : 576.0f;
        // 別画像の文字は中心が少し低いため、赤い印も同じ高さへ合わせる。
        const float indicatorY = y + (i == kMenuTutorial ? 18.5f : 17.0f);
        buttonIndicators_[i] = CreateUiRect({ indicatorX,indicatorY }, { 3,3 }, { kTitleMenuIndicatorRgb.x, kTitleMenuIndicatorRgb.y, kTitleMenuIndicatorRgb.z,0 });
        buttonUnderlines_[i] = CreateUiRect({ 602.0f, y + kTitleUnderlineYOffset }, { 76,1 }, { kTitleMenuUnderlineRgb.x, kTitleMenuUnderlineRgb.y, kTitleMenuUnderlineRgb.z,0 });
    }

    // 元の色と座標を保存し、フェードを毎フレーム重ね掛けしないようにする
    menuVisuals_.clear();
    for (const auto& sprite : uiSprites_) {
        float delay = sprite.get() == titleLogo_ ? kTitleLogoDelayFrames : 0.0f;
        if (sprite->GetPosition().y >= kButtonY[0]) { delay = kTitleMenuDelayFrames; }
        menuVisuals_.push_back({ sprite.get(),sprite->GetPosition(),sprite->GetColor(),delay });
    }
}

void TitleScene::UpdateMenu() {
    // マウスを動かしたときだけ選択を変え、キーボード操作と競合させない
    const cg2Engine::Vector2 mouse = GetContext().input->GetMousePosition();
    const cg2Engine::Vector2 delta = GetContext().input->GetMouseDelta();
    std::int32_t hovered = -1;
    for (std::int32_t i = 0; i < kMenuCount; ++i) {
        // 文字の周囲に透明な入力範囲を設け、クリックしやすくする
        const cg2Engine::Vector2 position = buttonHitAreas_[i]->GetPosition();
        if (mouse.x >= position.x && mouse.x <= position.x+kButtonWidth &&
            mouse.y >= position.y && mouse.y <= position.y+kButtonHeight) { hovered = i; }
    }
    // 黒画面の下で開始されないよう、タイトルが完全に見えてから入力を受け付ける。
    if (state_->CanSelect()) {
        if (hovered >= 0 && (delta.x != 0.0f || delta.y != 0.0f)) { selectedButton_ = hovered; }
        // 上下キーとW/Sで3項目を順に選ぶ。端まで来たら反対側へ回る。
        if (GetContext().input->TriggerKey(DIK_UP) || GetContext().input->TriggerKey(DIK_W)) {
            selectedButton_ = (selectedButton_ + kMenuCount - 1) % kMenuCount;
        } else if (GetContext().input->TriggerKey(DIK_DOWN) || GetContext().input->TriggerKey(DIK_S)) {
            selectedButton_ = (selectedButton_ + 1) % kMenuCount;
        }
        const bool clicked = hovered >= 0 && GetContext().input->TriggerMouseLeft();
        if (clicked) { selectedButton_ = hovered; }
        if (clicked || GetContext().input->TriggerKey(DIK_RETURN) || GetContext().input->TriggerKey(DIK_SPACE)) {
            if (selectedButton_ == kMenuStart || selectedButton_ == kMenuTutorial) {
                // 選択を通知し、遷移先と演出開始はメニュー状態が決める。
                state_->OnStart(*this, selectedButton_ == kMenuTutorial);
            } else {
                // 強制終了せず、通常の終了メッセージで後片付けを行う
                PostQuitMessage(0);
            }
        }
    }
    UpdateMenuAnimation();
}

void TitleScene::UpdateMenuAnimation() {
    // 暗がりからゆっくり浮かび上がる。メニューはロゴの少し後に表示する
    const float age = static_cast<float>(frame_);
    for (const auto& visual : menuVisuals_) {
        const float fade = visual.sprite == titleShade_ ? 1.0f : SmoothStep01((age-visual.delay)/kTitleRevealFrames);
        visual.sprite->SetPosition(visual.position);
        cg2Engine::Vector4 color = visual.color;
        color.w *= fade;
        visual.sprite->SetColor(color);
    }

    // ロゴをわずかに縮めて静止させ、待機中は電圧低下のような弱い明滅を入れる
    const float settle = 1.0f-SmoothStep01(age/kTitleLogoSettleFrames);
    const float scale = 1.0f+settle*kTitleLogoInitialScaleGain;
    titleLogo_->SetSize({ kTitleLogoSize.x * scale, kTitleLogoSize.y * scale });
    titleLogo_->SetPosition({ kTitleLogoCenter.x - kTitleLogoSize.x * 0.5f * scale,
        kTitleLogoCenter.y - kTitleLogoSize.y * 0.5f * scale });
    const std::int32_t powerCycle = frame_%kTitlePowerCycleFrames;
    const bool voltageDip = std::find(std::begin(kTitlePowerDipFrames), std::end(kTitlePowerDipFrames), powerCycle) != std::end(kTitlePowerDipFrames);
    cg2Engine::Vector4 logoColor = titleLogo_->GetColor();
    logoColor.w *= voltageDip ? kTitleDipOpacity : kTitleBaseOpacity+kTitleOpacityVariation*std::sin(age*kTitleOpacityFrequency);
    titleLogo_->SetColor(logoColor);

    // 薄い霧を異なる周期で流し、背景の戦闘が見える濃さを保つ
    titleMist_[0]->SetPosition({ kTitleMistFrontPosition.x + std::sin(age*0.003f)*70.0f,kTitleMistFrontPosition.y + std::sin(age*0.002f)*12.0f });
    titleMist_[1]->SetPosition({ kTitleMistBackPosition.x - std::sin(age*0.0022f)*90.0f,kTitleMistBackPosition.y + std::sin(age*0.0018f)*10.0f });
    for (auto* mist : titleMist_) {
        cg2Engine::Vector4 color = mist->GetColor();
        color.w *= 0.85f+0.15f*std::sin(age*0.008f);
        mist->SetColor(color);
    }

    // 選択文字を滑らかに明るくし、下線だけを中央から短く伸ばす
    const float menuFade = SmoothStep01((age-kTitleMenuDelayFrames)/kTitleRevealFrames);
    for (std::int32_t i = 0; i < kMenuCount; ++i) {
        const float target = i == selectedButton_ ? 1.0f : 0.0f;
        buttonSelection_[i] += (target-buttonSelection_[i])*kMenuSelectionSpeed;
        const float selected = buttonSelection_[i];
        buttonLabels_[i]->SetColor({ 1,1,1,menuFade*(kMenuIdleLabelOpacity+kMenuSelectedOpacityGain*selected) });
        buttonIndicators_[i]->SetColor({ kTitleMenuIndicatorRgb.x, kTitleMenuIndicatorRgb.y, kTitleMenuIndicatorRgb.z,menuFade*selected });
        const float width = kMenuUnderlineBaseWidth+kMenuUnderlineSelectedGain*selected;
        buttonUnderlines_[i]->SetPosition({ kTitleLogoCenter.x - width * 0.5f, kButtonY[i] + kTitleUnderlineYOffset });
        buttonUnderlines_[i]->SetSize({ width,1 });
        buttonUnderlines_[i]->SetColor({ kTitleMenuUnderlineRgb.x, kTitleMenuUnderlineRgb.y, kTitleMenuUnderlineRgb.z,menuFade*selected*kMenuUnderlineOpacity });
    }
    for (auto& sprite : uiSprites_) { sprite->Update(); }
    // 最初の表示フレームは黒のままにし、準備が終わってからだけ明るさを進める。
    const float reveal = SmoothStep01(std::max(0.0f, age - 1.0f) / static_cast<float>(kTitleFadeFrames));
    titleFade_->SetColor({ 0.0f, 0.0f, 0.0f, 1.0f - reveal });
    titleFade_->Update();
}

void TitleScene::SpawnEnemy(float radius) {
    // 画面に出す敵の数を絞り、1体ずつの撃破演出を見やすくする
    if (static_cast<std::int32_t>(enemies_.size()) >= kMaxEnemies) { return; }
    const float angle = std::uniform_real_distribution<float>(-kPi,kPi)(randomEngine_);
    const cg2Engine::Vector3 position{ std::sin(angle)*radius,kEnemyHeight,std::cos(angle)*radius*kTitleEnemyOrbitDepthScale };

    // 本編と同じEnemyを使う。中央への巡回点を与え、視界に入ったら本編AIで追跡させる
    auto enemy = std::make_unique<Enemy>();
    enemy->Initialize(GetContext().object3dCommon, GetContext().camera, position);
    enemy->SetCorpseMode(Enemy::CorpseMode::kSink);
    enemy->SetFloorColliders(&floorColliders_);
    enemy->SetBloodParticleSystem(bloodParticleSystem_.get());
    enemy->SetFragmentPool(fragmentPool_);
    enemy->SetTargetPosition(kPlayerPosition);
    enemy->SetWaypoints({ cg2Engine::Vector3{ 0.0f,kEnemyHeight,0.0f } });
    enemies_.push_back(std::move(enemy));
}

cg2Engine::Vector3 TitleScene::GetMuzzlePosition() const {
    // 本編のプレイヤーと同じく、手に持った銃のモデルの銃口から撃つ。
    if (rightWristJoint_ < 0) { return GetPlayerMuzzlePosition(*playerObject_); }
    const heldWeapon::Spec& spec = weapon_ == DemoWeapon::kShotgun ? heldWeapon::kShotgun : heldWeapon::kAssaultRifle;
    return heldWeapon::GetMuzzlePosition(heldWeapon::GetWorldMatrix(*playerObject_, rightWristJoint_, spec), spec);
}

void TitleScene::SetDemoWeaponPose(bool blend) {
    // 武器を持ち替えたら、その武器の構えへ移る。前の武器の反動とポンプ操作は持ち越さない。
    const cg2Engine::Animation& aim = weapon_ == DemoWeapon::kShotgun ? shotgunAim_ : rifleAim_;
    playerObject_->StopAnimationOverlay();
    shotgunPump_.Cancel();
    if (blend) {
        playerObject_->TransitionToAnimation(aim, kTitleAimBlendSeconds, false);
        return;
    }
    playerObject_->ResetSkeletonPose();
    playerObject_->SetAnimation(aim);
    playerObject_->ResetAnimationTime();
    playerObject_->SetIsAnimationPlaying(true);
}

void TitleScene::UpdateHeldWeapons() {
    // 骨を更新した後の右手首に、選んでいる銃を合わせる。
    if (rightWristJoint_ < 0) { return; }
    if (weapon_ == DemoWeapon::kShotgun) {
        const cg2Engine::Matrix4x4 shotgun = heldWeapon::GetWorldMatrix(*playerObject_, rightWristJoint_, heldWeapon::kShotgun);
        heldShotgun_->UpdateTransform(shotgun);
        heldShotgunPump_->UpdateTransform(
            heldWeapon::GetPumpMatrix(shotgun, shotgunPump::kTravel * shotgunPump_.GetPumpAmount()));
    } else {
        heldRifle_->UpdateTransform(
            heldWeapon::GetWorldMatrix(*playerObject_, rightWristJoint_, heldWeapon::kAssaultRifle));
    }
}

void TitleScene::DrawPlayerAndWeapon() {
    if (!playerObject_) { return; }
    // 手に持つ銃を描く場合は、SWATに含まれるハンドガン（Cube.204）を描かない。
    if (rightWristJoint_ < 0) {
        playerObject_->Draw();
        return;
    }
    playerObject_->Draw("Cube.204_");
    if (weapon_ == DemoWeapon::kShotgun) {
        heldShotgun_->Draw();
        heldShotgunPump_->Draw();
    } else {
        heldRifle_->Draw();
    }
}

void TitleScene::FireWeapon(const cg2Engine::Vector3& direction) {
    // 本編と同じ発射処理を武器ごとに呼び分ける
    if (weapon_ == DemoWeapon::kShotgun) {
        FireShotgun(direction);
        fireTimer_ = kTitleShotgunIntervalFrames;
        // 本編と同じく、反動の後に左手でポンプを引く。
        playerObject_->PlayAnimationOverlay(shotgunShoot_);
        shotgunPump_.Start();
    } else {
        // 本編と同じく、連射するほど少しずつ弾をばらけさせる
        const float spread = std::min(kAssaultMaxSpreadAngle,
            static_cast<float>(assaultContinuousShotCount_)*kAssaultSpreadIncrease);
        FireBullet(direction, spread);
        ++assaultContinuousShotCount_;
        fireTimer_ = kAssaultFireInterval;
        playerObject_->PlayAnimationOverlay(rifleShoot_);
    }
}

void TitleScene::FireBullet(const cg2Engine::Vector3& baseDirection, float spreadAngle) {
    // 本編と同じ弾速・ばらけ方で、描画中の銃口から1発撃つ。
    cg2Engine::Vector3 direction = baseDirection;
    if (spreadAngle > 0.0f) {
        const float angle = std::uniform_real_distribution<float>(-spreadAngle,spreadAngle)(randomEngine_);
        const float c = std::cos(angle);
        const float s = std::sin(angle);
        direction = cg2Engine::Normalize(cg2Engine::Vector3{ direction.x*c-direction.z*s,direction.y,direction.x*s+direction.z*c });
    }
    // 散らばりは方向だけに付け、発射位置を銃口からずらさない。
    const cg2Engine::Vector3 firePosition = GetMuzzlePosition();

    auto bullet = bulletPool_.Acquire();
    if (!bullet) { return; } // 使用中の弾を上書きせず、空きが戻るまで発射を待つ。
    bullet->Initialize(GetContext().object3dCommon, firePosition,
        { direction.x*kBulletSpeed,direction.y*kBulletSpeed,direction.z*kBulletSpeed },
        nullptr, particleSystem_.get(), kEnemyHeight);
    bullets_.push_back(std::move(bullet));

    StartShockwave(firePosition);
    EmitMuzzleFlash(firePosition, direction, false);
}

void TitleScene::FireShotgun(const cg2Engine::Vector3& baseDirection) {
    // 散弾は必要な枠がすべて空いている場合だけ、まとめて生成する。
    if (bulletPool_.GetAvailableCount() < static_cast<size_t>(kShotgunPelletCount)) { return; }
    // Player::FireShotgunと同じ5発の扇状散弾
    // 散弾も発射炎も、同じ銃口の位置を使う。
    const cg2Engine::Vector3 firePosition = GetMuzzlePosition();
    const float centerIndex = static_cast<float>(kShotgunPelletCount-1)*0.5f;
    const float angleStep = kShotgunSpreadAngle/static_cast<float>(kShotgunPelletCount-1);
    std::uniform_real_distribution<float> randomAngle(-kShotgunRandomSpreadAngle,kShotgunRandomSpreadAngle);
    std::uniform_real_distribution<float> randomSpeed(kTitleMinShotSpeedScale,kTitleMaxShotSpeedScale);

    for (std::int32_t index = 0; index < kShotgunPelletCount; ++index) {
        const float angle = (static_cast<float>(index)-centerIndex)*angleStep+randomAngle(randomEngine_);
        const float c = std::cos(angle);
        const float s = std::sin(angle);
        const cg2Engine::Vector3 dir = cg2Engine::Normalize(cg2Engine::Vector3{
            baseDirection.x*c-baseDirection.z*s,baseDirection.y,baseDirection.x*s+baseDirection.z*c });
        // 全ての散弾を銃口から出し、扇状の広がりは進行方向だけで表現する。
        const cg2Engine::Vector3 pelletPosition = firePosition;
        const float speed = kBulletSpeed*randomSpeed(randomEngine_);

        auto bullet = bulletPool_.Acquire();
        assert(bullet);
        bullet->Initialize(GetContext().object3dCommon, pelletPosition,
            { dir.x*speed,dir.y*speed,dir.z*speed }, nullptr, particleSystem_.get(), kEnemyHeight);
        bullets_.push_back(std::move(bullet));
    }
    // 衝撃波と発射炎は他の銃と同じく銃口の位置から出す
    // ショットガン全体で1つの衝撃波だけ出す
    StartShockwave(firePosition);
    EmitMuzzleFlash(firePosition, baseDirection, true);
}

void TitleScene::EmitMuzzleFlash(const cg2Engine::Vector3& firePosition, const cg2Engine::Vector3& direction, bool isShotgun) {
    // 発射ごとに、本編と同じ時間だけ周囲を照らすライトを開始する。
    muzzleLightFrames_ = ShootingBloom::kMuzzleLightDurationFrames;

    if (particleSystem_) {
        ShootingBloom::EmitMuzzleFlash(*particleSystem_, firePosition, direction, isShotgun);
    }
}

void TitleScene::StartShockwave(const cg2Engine::Vector3& firePosition) {
    // 本編と同じく、発射位置を画面UVへ変換して画面歪みを出す
    // 暗転中は衝撃波を出さない(フェードの上に白い波が残るため)
    if (!GetContext().offscreenRenderer || !GetContext().camera || IsStarting()) { return; }
    cg2Engine::Vector2 uv{};
    if (!TryConvertWorldToScreenUV(firePosition, GetContext().camera->GetViewProjectionMatrix(), uv)) { return; }
    GetContext().offscreenRenderer->SetShockwaveDuration(ShootingBloom::kShotShockwaveSeconds);
    GetContext().offscreenRenderer->StartShockwave(uv);
}

void TitleScene::CheckBulletHits() {
    // タイトルの戦闘も、弾の移動区間で最も手前の敵に命中させる。
    for (const auto& bullet : bullets_) {
        if (bullet->IsDead()) { continue; }
        float nearestTime = 1.0f;
        Enemy* hitEnemy = nullptr;
        for (auto& enemy : enemies_) {
            if (enemy->IsDead()) { continue; }
            float hitTime = 0.0f;
            if (bullet->CheckHit(enemy->GetBulletCollider(), enemy->GetPreviousPosition(), hitTime) &&
                (!hitEnemy || hitTime < nearestTime)) {
                nearestTime = hitTime;
                hitEnemy = enemy.get();
            }
        }
        if (hitEnemy) {
            bullet->OnHit(nearestTime);
            // タイトルでも本編と同じ処理で、命中面の外に血しぶきを出す。
            hitEnemy->ApplyBulletHit(*bullet, nearestTime);
        }
        // 命中位置が決まってから、その位置までの軌跡を生成する。
        bullet->FinishUpdate();
    }
    // 床へ沈む演出が終わった敵を片付ける。
    enemies_.erase(std::remove_if(enemies_.begin(), enemies_.end(),
        [](const std::unique_ptr<Enemy>& enemy) { return enemy->IsReadyToRemove(); }), enemies_.end());
    bullets_.erase(std::remove_if(bullets_.begin(), bullets_.end(),
        [](const auto& bullet) { return bullet->IsDead(); }), bullets_.end());
}

void TitleScene::ResolveEnemyOverlap() {
    // 本編と同じく、敵同士が重ならないよう押し出す
    for (size_t i = 0; i < enemies_.size(); ++i) {
        if (enemies_[i]->IsDead()) { continue; }
        for (size_t j = i+1; j < enemies_.size(); ++j) {
            if (enemies_[j]->IsDead()) { continue; }
            cg2Engine::Vector3 a = enemies_[i]->GetWorldPosition();
            cg2Engine::Vector3 b = enemies_[j]->GetWorldPosition();
            float dx = b.x-a.x;
            float dz = b.z-a.z;
            float distanceSq = dx*dx+dz*dz;
            if (distanceSq <= kTitleDirectionEpsilonSquared) { dx = 1.0f; dz = 0.0f; distanceSq = 1.0f; }
            const float distance = std::sqrt(distanceSq);
            const float radiusSum = enemies_[i]->GetBodyRadius()+enemies_[j]->GetBodyRadius();
            if (distance >= radiusSum) { continue; }
            const float push = (radiusSum-distance)*0.5f;
            a.x -= dx/distance*push; a.z -= dz/distance*push;
            b.x += dx/distance*push; b.z += dz/distance*push;
            enemies_[i]->SetPosition(a);
            enemies_[j]->SetPosition(b);
        }
    }
}

void TitleScene::UpdateDemo() {
    // 撃っていない間はライトを減衰させ、次の射撃で寿命を戻す。
    if (muzzleLightFrames_ > 0) { --muzzleLightFrames_; }
    // 確認が終わったらMキーで赤い印を隠せるようにする。
    if (GetContext().input->TriggerKey(DIK_M)) { showMuzzleMarker_ = !showMuzzleMarker_; }
    // 武器は6秒ごとに循環し、切り替え後はすぐ撃てるようにする
    if (++weaponTimer_ >= kWeaponDuration) {
        weaponTimer_ = 0;
        weapon_ = static_cast<DemoWeapon>((static_cast<std::int32_t>(weapon_)+1)%2);
        fireTimer_ = 0;
        assaultContinuousShotCount_ = 0;
        SetDemoWeaponPose(true);
    }
    if (--spawnTimer_ <= 0) {
        const float radius = std::uniform_real_distribution<float>(kEnemySpawnRadiusMin, kEnemySpawnRadiusMax)(randomEngine_);
        SpawnEnemy(radius);
        spawnTimer_ = kSpawnInterval;
    }

    // 敵は本編のEnemy::Updateで動かす(巡回→発見→追跡、死亡時は破片演出)
    for (auto& enemy : enemies_) {
        enemy->SetTargetPosition(kPlayerPosition);
        enemy->Update();
        if (enemy->IsDead()) { continue; }
        // プレイヤーは被弾しないデモなので、近づいた敵は手前に留める
        cg2Engine::Vector3 position = enemy->GetWorldPosition();
        const float distance = std::sqrt(position.x*position.x+position.z*position.z);
        if (distance < kEnemyStopDistance && distance > kTitleDirectionEpsilon) {
            position.x = position.x/distance*kEnemyStopDistance;
            position.z = position.z/distance*kEnemyStopDistance;
            enemy->SetPosition(position);
            enemy->UpdateRenderOnly();
        }
    }
    ResolveEnemyOverlap();
    for (auto& enemy : enemies_) { if (!enemy->IsDead()) { enemy->UpdateRenderOnly(); } }

    // 一番近い生存中の敵を狙う
    const Enemy* nearest = nullptr;
    float nearestDistance = 10000.0f;
    for (const auto& enemy : enemies_) {
        if (enemy->IsDead()) { continue; }
        const cg2Engine::Vector3 p = enemy->GetWorldPosition();
        const float distance = std::sqrt(p.x*p.x+p.z*p.z);
        if (distance < nearestDistance) { nearestDistance = distance; nearest = enemy.get(); }
    }
    if (fireTimer_ > 0) { --fireTimer_; }
    // 最新の構え姿勢から発射できるよう、まず発射要求と狙う位置だけを保存する。
    bool fireRequested = false;
    cg2Engine::Vector3 fireTarget{};
    if (nearest && nearestDistance > kTitleDirectionEpsilon) {
        const cg2Engine::Vector3 p = nearest->GetWorldPosition();
        const cg2Engine::Vector3 direction{ p.x/nearestDistance,0.0f,p.z/nearestDistance };
        // 敵の方向へ一瞬で向かず、最短回りで少しずつ向き直る
        const float targetYaw = std::atan2(direction.x,direction.z);
        const float diff = WrapAngle(targetYaw-playerYaw_);
        const float step = std::clamp(diff*kTurnRate,-kMaxTurnSpeed,kMaxTurnSpeed);
        playerYaw_ = WrapAngle(playerYaw_+step);
        // 十分に向き直ってから、今向いている方向へ撃つ
        const float fireRange = weapon_ == DemoWeapon::kShotgun ? kTitleShotgunRange : kTitleRifleRange;
        if (fireTimer_ <= 0 && nearestDistance <= fireRange && std::fabs(diff) <= kFireAngleTolerance) {
            fireRequested = true;
            fireTarget = nearest->GetCollider().center;
        }
    } else {
        assaultContinuousShotCount_ = 0;
    }

    // プレイヤーの位置は毎フレーム固定し、向きだけを変える
    playerObject_->SetTranslate(kPlayerPosition);
    playerObject_->SetRotate({ 0,playerYaw_,0 });
    playerObject_->Update();
    // 骨と同じ時刻でポンプを動かし、右手首に銃を合わせる。
    shotgunPump_.Advance();
    UpdateHeldWeapons();
    // 印と弾は同じ関数で位置を求め、回転や構えが変わってもずれないようにする。
    muzzleMarker_->SetTranslate(GetMuzzlePosition());
    muzzleMarker_->Update();

    if (fireRequested) {
        // 銃口が敵より高いため、銃口から敵の当たり判定の中心へ向けて撃つ。
        const cg2Engine::Vector3 muzzle = GetMuzzlePosition();
        FireWeapon(cg2Engine::Normalize(cg2Engine::Vector3{
            fireTarget.x-muzzle.x, fireTarget.y-muzzle.y, fireTarget.z-muzzle.z
        }));
    }

    // 弾は本編のPlayerBullet::Updateで進め、軌跡パーティクルも本編と同じにする
    for (auto& bullet : bullets_) { bullet->Update(true); }
    CheckBulletHits();

    const float dt = cg2Engine::frameTiming::kSecondsPerFrame;
    particleSystem_->Update(dt);
    bloodParticleSystem_->Update(dt);
}

bool TitleScene::CanLeaveScene() const {
    return state_->CanLeave(*this);
}

float TitleScene::GetTransitionFrame() const {
    // 読み込み待ちの間も進んだ緑の走査線を、開放側へ途切れず引き継ぐ。
    const std::int32_t breakFrame = static_cast<std::int32_t>(std::ceil((cg2Engine::ScreenShatter::kBulletFlightTime+cg2Engine::ScreenShatter::kBreakDelay) * cg2Engine::frameTiming::kFramesPerSecond));
    return static_cast<float>(std::max(0, transitionFrame_-breakFrame));
}

void TitleScene::Update() {
    // 現在の状態を基底型の仮想関数を通して更新する。
    state_->Update(*this);
}

void TitleScene::DrawShadow() {
    // 保存するタイトル画像にも影を含め、画面が割れる時に影だけ消えないようにする。
    for (auto& object : scenery_) { object->Draw(); }
    for (auto& enemy : enemies_) { enemy->Draw(); }
    DrawPlayerAndWeapon();
}

void TitleScene::Draw() {
    // 演出終了後に黒画面を一度描き、読み込み中も最後の破片が残らないようにする。
    if (IsStarting() && GetContext().offscreenRenderer && !GetContext().offscreenRenderer->IsScreenShatterPlaying()) {
        // 描画先の内部構造を参照せず、専用の操作から画面を消す。
        GetContext().offscreenRenderer->ClearScene({ 0.0f, 0.0f, 0.0f, 1.0f });
        return;
    }

    // 背景を描く前に、現在の銃口から本編と同じ暖色の光を当てる。
    // 開始演出中は点灯せず、保存した画面へ発射光が残らないようにする。
    if (!IsStarting() && playerObject_ && muzzleLightFrames_ > 0) {
        const float fadeFrames = static_cast<float>(ShootingBloom::kMuzzleLightDurationFrames - 2);
        const float fade = std::clamp(static_cast<float>(muzzleLightFrames_) / fadeFrames, 0.0f, 1.0f);
        GetContext().object3dCommon->SetMuzzleLight(
            GetMuzzlePosition(), ShootingBloom::kMuzzleLightColor, ShootingBloom::GetMuzzleLightRadius(),
            ShootingBloom::GetMuzzleLightIntensity() * fade * fade);
    }

    // 通常時は背景の戦闘だけを描き、波動をかける対象を分離する
    GetContext().object3dCommon->CommonDrawSetting();
    for (auto& object : scenery_) { object->Draw(); }
    // 生存中のゾンビと床に倒れたゾンビを描く。
    for (auto& enemy : enemies_) { enemy->Draw(); }
    DrawPlayerAndWeapon();
    // 開始演出用の画像に、銃口の印や止まったエフェクトを写さない。
    if (!IsStarting()) {
        if (showMuzzleMarker_) {
            muzzleMarker_->Draw();
        }

        // 通常のタイトル表示中だけ、血しぶきと銃のエフェクトを描く。
        bloodParticleSystem_->Draw();
        particleSystem_->Draw();
    }

    // 開始時は波動を停止済みなので、文字も一緒に保存して画面を割る
    // オフスクリーン描画を使わない場合も、ここでUIを表示する
    if (IsStarting() || !GetContext().offscreenRenderer) {
        DrawTitleUi();
    }
}

void TitleScene::DrawBloom() {
    // 開始演出中と終了後の黒画面には、背景のエフェクトの光を重ねない。
    if (IsStarting()) {
        return;
    }

    // 通常のタイトル表示中だけ、粒子の発光を描く。
    if (particleSystem_) {
        particleSystem_->DrawBloom();
    }
    if (bloodParticleSystem_) {
        bloodParticleSystem_->DrawBloom();
    }
}

void TitleScene::DrawOverlay() {
    if (!GetContext().offscreenRenderer) { return; }

    // エフェクト後の画面を消さず、スプライト用の深度バッファだけを設定し直す
    auto* commandList = GetContext().dxCommon->GetCommandList();
    const auto rtv = GetContext().dxCommon->GetCurrentBackBufferRTVHandle();
    const auto dsv = GetContext().dxCommon->GetDSVHandle();
    commandList->OMSetRenderTargets(1, &rtv, FALSE, &dsv);
    commandList->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
    if (IsStarting()) {
        // 保存したタイトルの文字は描き直さず、緑の演出だけを最後に重ねる。
        GetContext().spriteCommon->CommonDrawSetting();
        transitionScan_.Draw();
    } else {
        DrawTitleUi();
    }
}

void TitleScene::DrawTitleUi() {
    // ロゴ・メニュー・霧を同じ順序で重ね、文字を波動で歪ませない
    GetContext().spriteCommon->CommonDrawSetting();
    for (auto& sprite : uiSprites_) { sprite->Draw(); }
    // 波動やBloom、ロゴやメニューも含め、最後に黒い膜を薄くして全体を見せる。
    if (titleFade_ && titleFade_->GetColor().w > 0.0f) { titleFade_->Draw(); }
}

void TitleScene::Finalize() {
    // ゲームを始めずタイトルを閉じる場合だけ、未使用の本編を片付ける。
    if (preparedGamePlay_) {
        preparedGamePlay_->Finalize();
        preparedGamePlay_.reset();
    }
    muzzleLightFrames_ = 0; // 次のシーンへ発射光の寿命を持ち越さない。
    // デモのリソースを解放してから、ゲームプレイ側に引き渡す
    if (initialized_) {
        cg2Engine::ModelManager::GetInstance()->FindModel("cube.obj")->SetTextureIndex(originalCubeTextureIndex_);
    }
    transitionScan_.Reset();
    transitionFrame_ = 0;
    titleFade_.reset();
    uiSprites_.clear();
    menuVisuals_.clear();
    buttonHitAreas_.fill(nullptr);
    buttonLabels_.fill(nullptr);
    // 所有権は共通配列にあるため、解放後は演出部品の参照だけをクリアする
    buttonIndicators_.fill(nullptr);
    buttonUnderlines_.fill(nullptr);
    buttonSelection_.fill(0.0f);
    titleMist_.fill(nullptr);
    titleLogo_ = nullptr;
    titleShade_ = nullptr;
    bullets_.clear();
    bulletPool_.Reset(); // 終了時は、返却済みの描画リソースもまとめて解放する。
    enemies_.clear();
    fragmentPool_->Reset();
    floorColliders_.clear();
    playerObject_.reset();
    heldRifle_.reset();
    heldShotgun_.reset();
    heldShotgunPump_.reset();
    rightWristJoint_ = -1;
    muzzleMarker_.reset();
    scenery_.clear();
    particleSystem_.reset();
    bloodParticleSystem_.reset();
    directionalLightResource_.Reset();
    initialized_ = false;
}
