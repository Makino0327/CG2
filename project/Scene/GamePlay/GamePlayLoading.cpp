#include <cstdint>
#include "GamePlayScene.h"
#include "../../Engine/Base/DirectX/DirectXCommon.h"
#include "../../Engine/Base/Offscreen/OffscreenRenderer.h"
#include "../../Engine/Graphics2D/Sprite/Sprite.h"
#include "../../Engine/Graphics2D/Sprite/SpriteCommon.h"
#include "../../Engine/Graphics3D/Model/ModelManager.h"
#include "../../Engine/Particle/Particle.h"
#include <algorithm>
#include <cassert>
#include <thread>
#include <unordered_map>

namespace {
    // 画面に配置するスプライトやモデルの大きさ・色・姿勢。
    const cg2Engine::Vector3 kGrenadeLandingMarkerScale{ 0.65f, 1.0f, 0.65f };
    const cg2Engine::Vector4 kGrenadeLandingMarkerColor{ 1.0f, 0.08f, 0.06f, 0.68f };
    const cg2Engine::Vector4 kReloadLabelSpriteColor{ 1.0f, 0.80f, 0.40f, 1.0f };
    const cg2Engine::Vector3 kGrenadeUiCameraTranslate{ 0.0f, 0.0f, -5.0f };
    const cg2Engine::Vector3 kGrenadeUiCameraRotate{ 0.0f, 0.0f, 0.0f };
    const cg2Engine::Vector3 kGrenadeUiModelScale{ 0.8f, 0.8f, 0.8f };
    const cg2Engine::Vector3 kGrenadeUiModelRotate{ 0.3f, 0.6f, 0.0f };
    const cg2Engine::Vector3 kGrenadeUiModelTranslate{ 0.0f, 0.0f, 0.0f };
    const cg2Engine::Vector2 kAmmoDropLabelSize{ 34.0f, 17.0f };
    const cg2Engine::Vector4 kMissionStartLineColor{ 0.70f, 0.12f, 0.12f, 0.0f };

    // 残弾と射撃の表示用に読み込み時に用意するスプライトの個数。
    const std::int32_t kAmmoIconCapacity = 30;
    const std::int32_t kAmmoFireEffectCapacity = 8;
    const std::int32_t kReloadLabelRow = 3;
    const float kMissionCameraFocusHeight = 0.7f;
    const float kMissionCameraStartDistance = 10.0f;
    const float kGameplayShockwaveRadius = 0.10f;

    // 武器名と数字は専用画像から同じ高さのセル単位で切り出す。
    constexpr cg2Engine::Vector2 kWeaponNameTextureSize{ 384.0f, 48.0f };
    const cg2Engine::Vector2 kWeaponNameSize{ 192.0f, 24.0f };
    const cg2Engine::Vector2 kReserveAmmoGlyphSize{ 14.0f, 28.0f };
    const cg2Engine::Vector2 kGrenadeCountGlyphSize{ 18.0f, 36.0f };

}

void GamePlayScene::Initialize() {
    // 即時初期化の呼び出しにも、分割した仕事と同じ処理を使う。
    BeginInitialize();
    while (!ContinueInitialize()) { std::this_thread::yield(); }
}

void GamePlayScene::BeginInitialize() {
    if (initialized_ || initializing_) { return; }
    assert(GetContext().dxCommon && GetContext().srvManager && GetContext().spriteCommon);
    assert(GetContext().object3dCommon && GetContext().particleCommon && GetContext().camera);
    assert(GetContext().input && GetSceneManager());
    initializing_ = true;
    playerDeadFrames_ = 0;
    // 前回の死亡場所を、次のプレイへ持ち越さない。
    if (GetContext().offscreenRenderer) {
        GetContext().offscreenRenderer->ResetDeathSceneCapture();
        GetContext().offscreenRenderer->ResetDamageFeedback();
    }
    loadQueue_.Clear();
    // JSONの解析とNavMeshの接続計算だけを別スレッドへ渡す。GPU操作はここではしない。
    levelFuture_ = std::async(std::launch::async, &GamePlayScene::ReadInitialLevel, levelFilePath_);
    loadQueue_.Add([this] {
        object3d_ = std::make_unique<cg2Engine::Object3d>();
        object3d_->Initialize(GetContext().object3dCommon);
    });
    loadQueue_.Add([] { cg2Engine::ModelManager::GetInstance()->LoadModel("fence.obj"); });
    loadQueue_.Add([] { cg2Engine::ModelManager::GetInstance()->LoadModel("plane.obj"); });
    loadQueue_.Add([] { cg2Engine::ModelManager::GetInstance()->LoadModel("cube.obj"); });
    loadQueue_.Add([] { cg2Engine::ModelManager::GetInstance()->LoadModel("player_modular/Swat.gltf"); });
    loadQueue_.Add([] { cg2Engine::ModelManager::GetInstance()->LoadModel("bullet/bullet.obj"); });
    loadQueue_.Add([] { cg2Engine::ModelManager::GetInstance()->LoadModel("grenade/grenade.obj"); });
    loadQueue_.Add([] {
        // UIの明るさだけを固定できるよう、投擲用とは別のマテリアルで読み込む。
        auto* models = cg2Engine::ModelManager::GetInstance();
        models->LoadModel("./grenade/grenade.obj");
        models->FindModel("./grenade/grenade.obj")->SetLightingType(cg2Engine::LightingType::kNone);
    });
    loadQueue_.Add([] { cg2Engine::ModelManager::GetInstance()->LoadModel("enemy/enemy.obj"); });
    // 敵の見た目のゾンビと動きを、最初の出現より前に読み込む。
    loadQueue_.Add([] { Enemy::PreloadZombieAssets(); });
    for (const auto& style : kAmmoDropStyles) {
        loadQueue_.Add([modelPath = style.modelPath] {
            // 弾薬を先に読み込み、暗い床の上でもモデルに付けた色で表示する。
            auto* models = cg2Engine::ModelManager::GetInstance();
            models->LoadModel(modelPath);
            models->FindModel(modelPath)->SetLightingType(cg2Engine::LightingType::kNone);
        });
    }
    loadQueue_.Add([] { cg2Engine::ModelManager::GetInstance()->LoadModel("boss/boss.obj"); });
    loadQueue_.Add([] {
        // 床の予告は照明や影で暗くならない専用マテリアルにする。
        auto* models = cg2Engine::ModelManager::GetInstance();
        models->LoadModel("boss/charge_warning.obj");
        models->FindModel("boss/charge_warning.obj")->SetLightingType(cg2Engine::LightingType::kNone);
    });
    loadQueue_.Add([] { cg2Engine::ModelManager::GetInstance()->LoadModel("wooden_crate/wooden_crate.obj"); });
    loadQueue_.Add([] { cg2Engine::ModelManager::GetInstance()->LoadModel("block/block.obj"); });
    loadQueue_.Add([] { cg2Engine::ModelManager::GetInstance()->LoadModel("casing/casing.obj"); });
    loadQueue_.Add([] { cg2Engine::TextureManager::GetInstance()->LoadTexture("Resources/uvChecker.png"); });
    loadQueue_.Add([] { cg2Engine::TextureManager::GetInstance()->LoadTexture("Resources/monsterBall.png"); });
    loadQueue_.Add([] { cg2Engine::TextureManager::GetInstance()->LoadTexture("Resources/checkerBoard.png"); });
    loadQueue_.Add([] { cg2Engine::TextureManager::GetInstance()->LoadTexture("Resources/circle2.png"); });
    // ミニマップに敵の視界を描く扇形
    loadQueue_.Add([] { cg2Engine::TextureManager::GetInstance()->LoadTexture("Resources/minimap/vision_cone.png"); });
    loadQueue_.Add([] { cg2Engine::TextureManager::GetInstance()->LoadTexture("Resources/fence.png"); });
    loadQueue_.Add([] { cg2Engine::TextureManager::GetInstance()->LoadTexture("Resources/Cube.png"); });
    loadQueue_.Add([] { cg2Engine::TextureManager::GetInstance()->LoadTexture("Resources/skybox.dds"); });
    loadQueue_.Add([] { cg2Engine::TextureManager::GetInstance()->LoadTexture("Resources/gradationLine.png"); });
    loadQueue_.Add([] { cg2Engine::TextureManager::GetInstance()->LoadTexture("Resources/white2x2.png"); });
    loadQueue_.Add([this] {
        materialResource_ = GetContext().dxCommon->CreateBufferResource(sizeof(cg2Engine::Material));
        cg2Engine::Material* materialData = nullptr;
        materialResource_->Map(0, nullptr, reinterpret_cast<void**>(&materialData));
        materialData->color = cg2Engine::Vector4(1.0f, 1.0f, 1.0f, 1.0f);
        materialData->lightingType = 0;
        materialData->environmentCoefficient = 0.0f;
        materialData->uvTransform = cg2Engine::MakeIdentity4x4();
    
        directionalLightResource_ = GetContext().dxCommon->CreateBufferResource(sizeof(cg2Engine::DirectionalLight));
        cg2Engine::DirectionalLight* light = nullptr;
        directionalLightResource_->Map(0, nullptr, reinterpret_cast<void**>(&light));
        light->color = cg2Engine::Vector4(1.0f, 1.0f, 1.0f, 1.0f);
        light->direction = cg2Engine::Vector3(0.0f, -1.0f, 0.0f);
        light->intensity = 4.0f;
    });
    loadQueue_.Add([this] {
        InitializeGeneratorUi();
    });
    loadQueue_.Add([this] {
        // 発電機と同じ円の形を、着地予想専用の赤いマテリアルで描く。
        constexpr char kMarkerModel[] = "./generator/activation_range.obj";
        auto* models = cg2Engine::ModelManager::GetInstance();
        models->LoadModel(kMarkerModel);
        auto* model = models->FindModel(kMarkerModel);
        model->SetLightingType(cg2Engine::LightingType::kNone);

        grenadeLandingMarker_ = std::make_unique<cg2Engine::Object3d>();
        grenadeLandingMarker_->Initialize(GetContext().object3dCommon);
        grenadeLandingMarker_->SetModel(model);
        grenadeLandingMarker_->SetCamera(GetContext().camera);
        grenadeLandingMarker_->SetScale(kGrenadeLandingMarkerScale);
        grenadeLandingMarker_->SetColor(kGrenadeLandingMarkerColor);
    });
    loadQueue_.Add([this] {
        InitializeGuideUi();
    });
    loadQueue_.Add([this] {
        // チュートリアルへ切り替えた時に使う案内も、描画前に作っておく
        InitializeTutorialUi();
    });
    loadQueue_.Add([this] {
        InitializePauseUi();
    });
    loadQueue_.Add([this] {
        // ミニマップを初期化する
        minimap_ = std::make_unique<Minimap>();
        minimap_->Initialize(
            GetContext().spriteCommon,
            directionalLightResource_.Get(),
            "Resources/level/minimap.json");
    });
    loadQueue_.Add([this] {
        // 残弾UI用に最大30個分の黄色い四角Spriteを作っておく
        ammoSprites_.clear();
    });
    for (std::int32_t index = 0; index < kAmmoIconCapacity; ++index){
        loadQueue_.Add([this] {
            auto ammoSprite = std::make_unique<cg2Engine::Sprite>();
            ammoSprite->Initialize(
                GetContext().spriteCommon,
                directionalLightResource_.Get(),
                "Resources/white2x2.png");
            ammoSprite->SetAnchorPoint({ 0.0f, 0.5f });
            ammoSprite->SetColor({ 1.0f, 0.85f, 0.1f, 1.0f });
            ammoSprite->Update();
            ammoSprites_.push_back(std::move(ammoSprite));
        });
    }
    loadQueue_.Add([this] {
        // 残弾UIの後ろに敷く黒い半透明パネルを作っておく
        ammoBackgroundSprite_ = std::make_unique<cg2Engine::Sprite>();
        ammoBackgroundSprite_->Initialize(
            GetContext().spriteCommon,
            directionalLightResource_.Get(),
            "Resources/white2x2.png");
        ammoBackgroundSprite_->SetAnchorPoint({ 0.0f, 0.0f });
        ammoBackgroundSprite_->SetColor(kAmmoPanelColor);
        ammoBackgroundSprite_->Update();
        // 銃の名前は、残弾の上に出す文字画像から1行ずつ切り替える。
        constexpr const char* kWeaponLabelsTexture = "Resources/hud/weapon_labels.png";
        weaponNameSprite_ = std::make_unique<cg2Engine::Sprite>();
        weaponNameSprite_->Initialize(GetContext().spriteCommon, directionalLightResource_.Get(),
            kWeaponLabelsTexture);
        weaponNameSprite_->SetTextureSize(kWeaponNameTextureSize);
        weaponNameSprite_->SetSize(kWeaponNameSize);

        // 同じ画像の4行目を「リロード中」として右寄せで表示する。
        reloadLabelSprite_ = std::make_unique<cg2Engine::Sprite>();
        reloadLabelSprite_->Initialize(GetContext().spriteCommon, directionalLightResource_.Get(),
            kWeaponLabelsTexture);
        const float labelHeight = weaponNameSprite_->GetTextureSize().y;
        reloadLabelSprite_->SetTextureLeftTop({ 0.0f, labelHeight * kReloadLabelRow });
        reloadLabelSprite_->SetTextureSize({ 192.0f, labelHeight });
        reloadLabelSprite_->SetSize({ 96.0f, weaponNameSprite_->GetSize().y });
        reloadLabelSprite_->SetAnchorPoint({ 1.0f, 0.0f });
        reloadLabelSprite_->SetColor(kReloadLabelSpriteColor);
    });
    loadQueue_.Add([this] {
        // 目的表示と同じ数字画像を、予備弾数にも使う。
        for (auto& glyph : reserveAmmoSprites_) {
            glyph = std::make_unique<cg2Engine::Sprite>();
            glyph->Initialize(GetContext().spriteCommon, directionalLightResource_.Get(),
                "Resources/hud/count_glyphs.png");
            glyph->SetTextureSize(kCountGlyphTextureSize);
            glyph->SetSize(kReserveAmmoGlyphSize);
        }
    });
    loadQueue_.Add([this] {
        // カメラの移動や画面の縦横比に影響されない、モデル表示用のカメラ。
        grenadeUiCamera_.SetTranslate(kGrenadeUiCameraTranslate);
        grenadeUiCamera_.SetRotate(kGrenadeUiCameraRotate);
        grenadeUiCamera_.SetAspectRatio(1.0f);
        grenadeUiCamera_.SetFovY(0.65f);
        grenadeUiCamera_.Update();

        // ゲーム中に投げるものと同じ形のモデルを、小さなUIとして描く。
        grenadeUiModel_ = std::make_unique<cg2Engine::Object3d>();
        grenadeUiModel_->Initialize(GetContext().object3dCommon);
        grenadeUiModel_->SetModel("./grenade/grenade.obj");
        grenadeUiModel_->SetCamera(&grenadeUiCamera_);
        grenadeUiModel_->SetSkeletonVisible(false);
        grenadeUiModel_->SetScale(kGrenadeUiModelScale);
        grenadeUiModel_->SetRotate(kGrenadeUiModelRotate);
        grenadeUiModel_->SetTranslate(kGrenadeUiModelTranslate);
        grenadeUiModel_->UpdateTransform();

        // 数字画像の末尾に追加したxと無限記号も、同じSpriteで切り替える。
        for (auto& glyph : grenadeCountSprites_) {
            glyph = std::make_unique<cg2Engine::Sprite>();
            glyph->Initialize(GetContext().spriteCommon, directionalLightResource_.Get(),
                "Resources/hud/count_glyphs.png");
            glyph->SetTextureSize(kCountGlyphTextureSize);
            glyph->SetSize(kGrenadeCountGlyphSize);
            glyph->SetAnchorPoint({ 0.0f, 0.5f });
        }
    });
    loadQueue_.Add([this] {
        // 近くの弾薬に表示する短いラベルは、1枚の画像から切り替える。
        ammoDropLabel_ = std::make_unique<cg2Engine::Sprite>();
        ammoDropLabel_->Initialize(GetContext().spriteCommon, directionalLightResource_.Get(),
            "Resources/hud/ammo_drop_labels.png");
        ammoDropLabel_->SetTextureSize(kAmmoLabelTextureSize);
        ammoDropLabel_->SetSize(kAmmoDropLabelSize);
        ammoDropLabel_->SetAnchorPoint({ 0.5f, 0.0f });
    });
    loadQueue_.Add([this] {
        // 発射演出用のSpriteを作っておく(中心を基準に動かす)
        ammoFireEffectSprites_.clear();
    });
    for (std::int32_t index = 0; index < kAmmoFireEffectCapacity; ++index){
        loadQueue_.Add([this] {
            auto effectSprite = std::make_unique<cg2Engine::Sprite>();
            effectSprite->Initialize(
                GetContext().spriteCommon,
                directionalLightResource_.Get(),
                "Resources/white2x2.png");
            effectSprite->SetAnchorPoint({ 0.5f, 0.5f });
            effectSprite->SetColor({ 1.0f, 0.9f, 0.35f, 0.0f });
            effectSprite->Update();
            ammoFireEffectSprites_.push_back(std::move(effectSprite));
        });
    }
    loadQueue_.Add([this] {
        ammoFireEffects_.assign(ammoFireEffectSprites_.size(), AmmoFireEffect{});
        ammoBulletAnims_.assign(ammoSprites_.size(), AmmoBulletAnim{});
        ammoUiPrevAmmo_ = -1;
        ammoUiPrevMaxAmmo_ = -1;
        ammoUiPrevMode_ = Player::AttackMode::kKnife;
    });
    loadQueue_.Add([this] {
        // ボスHPバーの背景を作る
        bossHpBackgroundSprite_ = std::make_unique<cg2Engine::Sprite>();
        bossHpBackgroundSprite_->Initialize(
            GetContext().spriteCommon,
            directionalLightResource_.Get(),
            "Resources/white2x2.png");
        bossHpBackgroundSprite_->SetAnchorPoint({ 0.5f, 0.0f });
        bossHpBackgroundSprite_->SetColor({ 0.0f, 0.0f, 0.0f, 0.0f });
        bossHpBackgroundSprite_->Update();
    });
    loadQueue_.Add([this] {
        // ボスHPバーの残量を作る
        bossHpFillSprite_ = std::make_unique<cg2Engine::Sprite>();
        bossHpFillSprite_->Initialize(
            GetContext().spriteCommon,
            directionalLightResource_.Get(),
            "Resources/white2x2.png");
        bossHpFillSprite_->SetAnchorPoint({ 0.0f, 0.0f });
        bossHpFillSprite_->SetColor({ kBossHealthBarColor.x, kBossHealthBarColor.y, kBossHealthBarColor.z, 0.0f });
        bossHpFillSprite_->Update();
    });
    loadQueue_.Add([this] {
        // ボスHPバーの外枠を作る
        bossHpFrameSprite_ = std::make_unique<cg2Engine::Sprite>();
        bossHpFrameSprite_->Initialize(
            GetContext().spriteCommon,
            directionalLightResource_.Get(),
            "Resources/white2x2.png");
        bossHpFrameSprite_->SetAnchorPoint({ 0.5f, 0.0f });
        bossHpFrameSprite_->SetColor({ 1.0f, 1.0f, 1.0f, 0.0f });
        bossHpFrameSprite_->Update();
    });
    loadQueue_.Add([this] {
        // タイトルの暗転から、上下へ開くシャッターで本編を見せる
        introFrame_ = 0;
    });
    for (size_t i = 0; i < introDoors_.size(); ++i){
        loadQueue_.Add([this, i] {
            introDoors_[i] = std::make_unique<cg2Engine::Sprite>();
            introDoors_[i]->Initialize(GetContext().spriteCommon, directionalLightResource_.Get(), "Resources/white2x2.png");
            // 上の扉は下端、下の扉は上端を合わせ目に合わせる
            introDoors_[i]->SetAnchorPoint({ 0.0f, i == 0 ? 1.0f : 0.0f });
            introDoors_[i]->SetSize({ static_cast<float>(cg2Engine::WinApp::kClientWidth), cg2Engine::WinApp::kClientHeight * 0.5f });
            introDoors_[i]->SetColor({ 0.0f, 0.0f, 0.0f, 1.0f });
            introDoorEdges_[i] = std::make_unique<cg2Engine::Sprite>();
            introDoorEdges_[i]->Initialize(GetContext().spriteCommon, directionalLightResource_.Get(), "Resources/white2x2.png");
            introDoorEdges_[i]->SetAnchorPoint({ 0.5f, i == 0 ? 1.0f : 0.0f });
            introDoorGlows_[i] = std::make_unique<cg2Engine::Sprite>();
            introDoorGlows_[i]->Initialize(GetContext().spriteCommon, directionalLightResource_.Get(), "Resources/white2x2.png");
            introDoorGlows_[i]->SetAnchorPoint({ 0.5f, 0.5f });
        });
    }
    loadQueue_.Add([this] {
        introFlash_ = std::make_unique<cg2Engine::Sprite>();
        introFlash_->Initialize(GetContext().spriteCommon, directionalLightResource_.Get(), "Resources/white2x2.png");
        introFlash_->SetSize({ static_cast<float>(cg2Engine::WinApp::kClientWidth), static_cast<float>(cg2Engine::WinApp::kClientHeight) });
    });
    loadQueue_.Add([this] {
        introScan_.Initialize(GetContext().spriteCommon, directionalLightResource_.Get());
    });
    loadQueue_.Add([this] {
        // 撃破した瞬間に描けるよう、映画風の黒帯を先に用意する。
        for (auto& bar : bossDefeatBars_) {
            bar = std::make_unique<cg2Engine::Sprite>();
            bar->Initialize(GetContext().spriteCommon, directionalLightResource_.Get(), "Resources/white2x2.png");
            bar->SetColor({ 0, 0, 0, 1 });
        }
    });
    loadQueue_.Add([this] {
        // 作戦開始の文字と赤い線は先に作り、演出中のリソース生成を避ける。
        missionStartLabel_ = std::make_unique<cg2Engine::Sprite>();
        missionStartLabel_->Initialize(GetContext().spriteCommon, directionalLightResource_.Get(), "Resources/hud/mission_start.png");
        missionStartLabel_->SetAnchorPoint({ 0.5f, 0.5f });
        missionStartLabel_->SetColor({ 1.0f, 1.0f, 1.0f, 0.0f });
        missionStartLabel_->Update();
        missionStartLine_ = std::make_unique<cg2Engine::Sprite>();
        missionStartLine_->Initialize(GetContext().spriteCommon, directionalLightResource_.Get(), "Resources/white2x2.png");
        missionStartLine_->SetAnchorPoint({ 0.5f, 0.5f });
        missionStartLine_->SetColor(kMissionStartLineColor);
        missionStartLine_->Update();
    });
    loadQueue_.Add([this] {
        UpdateIntroTransition();
    });
    loadQueue_.Add([this] {
        skyboxCommon_ = std::make_unique<cg2Engine::SkyboxCommon>();
        skyboxCommon_->Initialize(GetContext().dxCommon, GetContext().srvManager);
        skyboxCommon_->SetDefaultCamera(GetContext().camera);
    });
    loadQueue_.Add([this] {
        skybox_ = std::make_unique<cg2Engine::Skybox>();
        skybox_->Initialize(skyboxCommon_.get());
        skybox_->SetCamera(GetContext().camera);
    });
    loadQueue_.Add([this] {
        // グレネードの予測線を描くための準備をする
        // 起動時に作成した共通設定を借り、遷移中のシェーダー再コンパイルを省く。
        line3dCommon_ = GetContext().line3dCommon;
        assert(line3dCommon_);
        grenadeTrajectoryLines_.Initialize(GetContext().dxCommon, line3dCommon_);
    
        debugCamera_ = std::make_unique<DebugCamera>();
    });
    loadQueue_.Add([this] {
        // 全プレイヤー弾で共有する軌跡用パーティクルを作る
        particleSystem_ = std::make_unique<cg2Engine::ParticleSystem>();
        particleSystem_->Initialize(
            GetContext().dxCommon,
            GetContext().particleCommon,
            GetContext().camera,
            GetContext().srvManager,
            cg2Engine::ParticleType::kCircleBurst);
    });
    loadQueue_.Add([this] {
        // 血しぶきは発光しない通常アルファ合成で描画する
        bloodParticleSystem_ = std::make_unique<cg2Engine::ParticleSystem>();
        bloodParticleSystem_->Initialize(
            GetContext().dxCommon,
            GetContext().particleCommon,
            GetContext().camera,
            GetContext().srvManager,
            cg2Engine::ParticleType::kCircleBurst);
        bloodParticleSystem_->SetBlendMode(cg2Engine::ParticleBlendMode::kAlpha);
    });
    loadQueue_.Add([this] {
        // 爆発後の煙は発光させず、通常アルファ合成で長く残す
        grenadeSmokeParticleSystem_ = std::make_unique<cg2Engine::ParticleSystem>();
        grenadeSmokeParticleSystem_->Initialize(
            GetContext().dxCommon,
            GetContext().particleCommon,
            GetContext().camera,
            GetContext().srvManager,
            cg2Engine::ParticleType::kSmoke);
        grenadeSmokeParticleSystem_->SetBlendMode(cg2Engine::ParticleBlendMode::kAlpha);
    });
    loadQueue_.Add([this] {
        player_ = std::make_unique<Player>();
        player_->BeginInitialize(GetContext().object3dCommon, GetContext().input, particleSystem_.get());
    });
    // モーションも1段階ずつ作り、読み込み待ちで描画を止めない。
    loadQueue_.AddPoll([this] { return player_->ContinueInitialize(); });
    loadQueue_.Add([this] {
        // グレネード爆発後の煙用パーティクルをPlayerへ渡す
        player_->SetGrenadeSmokeParticleSystem(grenadeSmokeParticleSystem_.get());
        // 敵と同じ通常アルファ合成の血しぶきを、プレイヤーの被弾にも使う。
        player_->SetBloodParticleSystem(bloodParticleSystem_.get());
    
        followCamera_ = std::make_unique<FollowCamera>();
        followCamera_->Initialize(GetContext().camera);
        followCamera_->SetTarget(player_->GetWorldPosition());
    });
    loadQueue_.Add([this] {
        mapField_.LoadFromCsv("Resources/map.csv");
        player_->SetMap(&mapField_, tileSize_);
    });
    loadQueue_.AddPoll([this] {
        if (levelFuture_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) { return false; }
        preparedLevel_ = levelFuture_.get();
        navMeshData_ = std::move(preparedLevel_.level.navMesh);
        ApplyPlayerSpawnFromLevelData(preparedLevel_.objects);
        // JSONが完成してから、設置物と敵の生成を1個ずつ仕事へ追加する。
        QueueInitialLevelObjects();
        return true;
    });
}

bool GamePlayScene::ContinueInitialize() {
    if (initialized_) { return true; }
    if (!initializing_) { BeginInitialize(); }
    // 重い準備はLoading画面で進める。タイトルの画面破壊演出中には呼び出さない。
    return loadQueue_.Tick();
}

void GamePlayScene::OnActivated(float transitionFrame) {
    // 準備完了後にだけ展示用の敵を配置し、周回の移動時間をリセットする。
    if (IsDemo()) { PrepareDemoRound(); }
    // 直前のタイトル演出の時刻を受け取り、準備完了後に初めて扉を開く。
    introScanFrameOffset_ = transitionFrame;
    introFrame_ = 0;
    clearShutterFrame_ = 0;
    bossDefeatFrame_ = 0;
    generatorPreviousUpdate_ = std::chrono::steady_clock::now();
    player_->SuppressFireUntilRelease();
    followCamera_->SetTarget(player_->GetWorldPosition());
    followCamera_->Update();
    // 通常の追従位置を終点として保存し、同じ角度のままプレイヤーへ寄る。
    missionCameraTo_ = GetContext().camera->GetTranslate();
    missionCameraRotate_ = GetContext().camera->GetRotate();
    const cg2Engine::Matrix4x4 cameraRotation = cg2Engine::MakeAffineMatrix({ 1.0f, 1.0f, 1.0f }, missionCameraRotate_, { 0.0f, 0.0f, 0.0f });
    const cg2Engine::Vector3 position = player_->GetWorldPosition();
    const cg2Engine::Vector3 focus{ position.x, position.y + kMissionCameraFocusHeight, position.z };
    const cg2Engine::Vector3 forward{ cameraRotation.m[2][0], cameraRotation.m[2][1], cameraRotation.m[2][2] };
    missionCameraFrom_ = { focus.x - forward.x * kMissionCameraStartDistance,
        focus.y - forward.y * kMissionCameraStartDistance, focus.z - forward.z * kMissionCameraStartDistance };
    GetContext().camera->SetTranslate(missionCameraFrom_);
    GetContext().camera->Update();
    missionStartFrame_ = 0;
    missionStartActive_ = true;
    // 通常の作戦だけは確認を待つ。自動デモと死亡演出の確認起動は従来どおり進める。
    // チュートリアルは操作を1つずつ教えるので、最初の操作説明は出さない。
    briefingBeforeMission_ = !IsDemo() && deathPreviewFrames_ < 0 && !tutorialMode_;
    if (briefingBeforeMission_) { BeginControlsBriefing(); }
    // 準備が完了した通知から、作戦説明または開始演出の状態へ入る。
    BeginMissionFlow();
    if (GetContext().offscreenRenderer) {
        GetContext().offscreenRenderer->SetPostEffectType(cg2Engine::PostEffectType::kCopy);
        GetContext().offscreenRenderer->SetPostEffectEnabled(cg2Engine::PostEffectType::kBloom, true);
        GetContext().offscreenRenderer->StopShockwave();
        GetContext().offscreenRenderer->SetShockwaveMaxRadius(kGameplayShockwaveRadius);
    }
}

void GamePlayScene::QueueInitialLevelObjects() {
    ResetMapObjects();
    // ステージの分割読み込みで事前生成する破片の個数。
    const size_t kFragmentPrewarmCount = 32;

    // 死亡した瞬間のリソース生成を減らすため、読み込みの仕事として破片を準備する。
    for (size_t count = 1; count <= kFragmentPrewarmCount; ++count) {
        loadQueue_.Add([this, count] {
            fragmentPool_->Prewarm(count, [this](cg2Engine::Object3d& object) { object.Initialize(GetContext().object3dCommon); });
        });
    }
    loadingMinimapObjects_.clear();
    for (size_t i = 0; i < preparedLevel_.objects.size(); ++i) {
        loadQueue_.Add([this, i] { CreateMapObject(preparedLevel_.objects[i], loadingMinimapObjects_); });
    }
    loadQueue_.Add([this] {
        minimap_->SetObjectMarkers(loadingMinimapObjects_);
        player_->SetFloorColliders(&floorColliders_);
        player_->SetWallColliders(&wallColliders_);
        player_->Respawn();
    });
    // 敵の配置と巡回地点を集めるだけにし、描画リソースの生成は後続の仕事で行う。
    std::unordered_map<std::string, cg2Engine::Vector3> spawns;
    std::unordered_map<std::string, std::vector<std::pair<std::int32_t, cg2Engine::Vector3>>> routes;
    for (const auto& object : preparedLevel_.objects) {
        const auto waypoint = object.name.find("_Waypoint_");
        if (waypoint != std::string::npos) {
            routes[object.name.substr(0, waypoint)].push_back({
                std::stoi(object.name.substr(waypoint+std::string("_Waypoint_").size())), object.translation });
        } else if ((object.name.rfind("Enemy_", 0) == 0 || object.name.rfind("enemy_", 0) == 0)
            && object.fileName != "boss/boss.obj") {
            spawns[object.name] = object.translation;
        }
    }
    for (const auto& [name, position] : spawns) {
        auto& sorted = routes[name];
        std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        std::vector<cg2Engine::Vector3> waypoints;
        for (const auto& point : sorted) { waypoints.push_back(point.second); }
        loadQueue_.Add([this, name, position, waypoints = std::move(waypoints)] {
            enemies_.push_back(CreateLevelEnemy(name, position, waypoints));
        });
    }
    for (size_t i = 0; i < preparedLevel_.objects.size(); ++i) {
        if (preparedLevel_.objects[i].fileName != "boss/boss.obj") { continue; }
        loadQueue_.Add([this, i] {
            const auto& object = preparedLevel_.objects[i];
            auto boss = std::make_unique<Boss>();
            boss->SetFragmentPool(fragmentPool_);
            boss->Initialize(GetContext().object3dCommon, GetContext().camera,
                object.translation, object.rotation, object.scaling);
            boss->SetWallColliders(&wallColliders_);
            boss->SetFloorColliders(&floorColliders_);
            bosses_.push_back(std::move(boss));
        });
    }
    loadQueue_.Add([this] {
        // すべての生成が完了した状態だけを、SceneManagerへ公開する。
        levelHotReload_.Initialize(levelFilePath_);
        reloadNoticeText_ = "Level loaded";
        reloadNoticeFrameCount_ = kReloadNoticeFrames;
        preparedLevel_ = PreparedLevel{};
        loadingMinimapObjects_.clear();
        generatorPreviousUpdate_ = std::chrono::steady_clock::now();
        initializing_ = false;
        initialized_ = true;
        // 準備前にチュートリアルを指定されていたら、ここでステージを切り替える
        if (tutorialMode_) { EnableTutorial(); }
    });
}
