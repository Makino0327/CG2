#include "GamePlayScene.h"
#include "../../engine/utils/FrameTiming.h"
#include "../title/TitleScene.h"
#include "../SceneManager.h"
#include "../../engine/2d/sprite/Sprite.h"
#include "../../engine/2d/sprite/SpriteCommon.h"
#include "../../engine/2d/texture/TextureManager.h"
#include "../../engine/3d/obj3d/Object3d.h"
#include "../../engine/base/offscreen/OffscreenRenderer.h"
#include "../../engine/base/winapp/WinApp.h"
#include "../../engine/particle/Particle.h"
#include "../../game/camera/Camera.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace {
    constexpr const char* kTutorialLevelPath = "Resources/level/tutorial.json";
    // チュートリアル表示の余白、通知の大きさ、出入りの時間。
    const float kControlsGuideMargin = 20.0f;
    const float kControlsGuideAccentWidth = 3.0f;
    const float kTaskPanelAppearFrames = 18.0f;
    const float kTaskPanelSlideDistance = 24.0f;
    const float kTaskPanelBottomPadding = 8.0f;
    const float kTaskAccentWidth = 4.0f;
    const float kTaskTextInset = 20.0f;
    const float kTaskDividerOffset = 4.0f;
    const float kTaskDividerOpacity = 0.55f;
    const float kTaskPipSize = 10.0f;
    const float kTaskPipSpacing = 14.0f;
    const float kTaskPipRightMargin = 18.0f;
    const float kTaskPipTopOffset = 14.0f;
    const float kCheckBoxSize = 14.0f;
    const float kCheckFillSize = 10.0f;
    const float kCheckLabelInset = 46.0f;
    const float kCheckCountRightInset = 60.0f;
    const float kCheckCountBaselineOffset = 3.0f;
    const float kBannerFadeInFrames = 10.0f;
    const float kBannerFadeOutFrames = 20.0f;
    const float kBannerPopFrames = 12.0f;
    const float kBannerPopScale = 0.08f;
    const float kBannerLineOpenFrames = 14.0f;
    const float kBannerSecondRowOffset = 58.0f;
    const float kBannerTopPadding = 8.0f;
    const float kBannerWidth = 660.0f;
    const float kBannerHeight = 128.0f;

    // チェック欄に表示する数字のサイズ。
    const CG2Engine::Vector2 kCheckGlyphSize{ 13.0f, 26.0f };
    constexpr int kRequiredGunCount = 3;

    constexpr const char* kTutorialMinimapPath = "Resources/level/tutorial_minimap.json";
    constexpr const char* kTutorialLabels = "Resources/hud/tutorial_labels.png";
    constexpr const char* kControlsGuide = "Resources/hud/controls_guide.png";
    constexpr CG2Engine::Vector2 kControlsGuideSize{ 324.0f, 256.0f };

    // tutorial_labels.png は横1024px・1行64pxの文字画像を縦に並べている。
    // 課題ごとに「見出し・説明1・説明2」の3行、その後にチェック項目とお知らせが続く。
    constexpr float kRowWidth = 1024.0f;
    constexpr float kRowHeight = 64.0f;
    // 各工程の本文はアトラス上で同じ行数を占める。
    constexpr int kTextRowsPerStep = 3;
    constexpr int kCheckLabelRow = TutorialFlow::kStepCount * kTextRowsPerStep;
    enum CheckLabel {
        kCheckWalk, kCheckRoll, kCheckDefeat, kCheckPickup, kCheckGuns, kCheckGenerator, kCheckPortal, kCheckCount
    };
    constexpr int kBannerRow = kCheckLabelRow + kCheckCount;
    enum BannerLabel { kBannerClear, kBannerDefeated, kBannerFinished,
        kBannerNextRoom, kBannerRetry, kBannerBackToTitle };

    // 左上の課題パネルの配置
    constexpr float kPanelX = 20.0f;
    constexpr float kPanelY = 20.0f;
    constexpr float kPanelWidth = 560.0f;
    constexpr float kCheckTop = 132.0f;
    constexpr float kCheckSpacing = 30.0f;

    // 光っている目印に、このXZ距離まで近づいたら到着とする
    constexpr float kGoalRadius = 2.0f;
    // 倒れる動作を見せてから入口へ戻すまで
    constexpr int kDefeatedResetFrames = 80;

    // 名前の接頭辞の後ろにある番号を読む。合わなければ-1
    int ReadNumberAfter(const std::string& name, const char* prefix)
    {
        const size_t length = std::strlen(prefix);
        if (name.rfind(prefix, 0) != 0 || name.size() <= length) { return -1; }
        return std::atoi(name.c_str() + length);
    }

    // 開始演出・ポーズ画面と同じ、白と緑を中心にした配色
    constexpr CG2Engine::Vector4 kUiGreen{ 0.3f, 1.0f, 0.45f, 1.0f };        // 達成・強調(シャッターの線と同じ)
    constexpr CG2Engine::Vector4 kUiDeepGreen{ 0.16f, 0.72f, 0.34f, 1.0f };  // 進行中(ポーズの選択印と同じ)
    constexpr CG2Engine::Vector4 kUiWhite{ 0.95f, 0.97f, 0.96f, 1.0f };
    constexpr CG2Engine::Vector4 kUiSubText{ 0.78f, 0.84f, 0.80f, 1.0f };
    constexpr CG2Engine::Vector4 kUiPanel{ 0.008f, 0.016f, 0.012f, 0.82f };  // 緑がかった黒
    constexpr CG2Engine::Vector4 kUiInactive{ 0.22f, 0.29f, 0.25f, 1.0f };
    constexpr CG2Engine::Vector4 kUiDanger{ 0.95f, 0.32f, 0.28f, 1.0f };     // やられた時だけ赤で知らせる

    // 通知ごとの見出し・補足の画像行と、見出し・装飾線の色をまとめる。
    struct TutorialBannerStyle {
        std::array<int, 2> rows;
        CG2Engine::Vector4 mainColor;
        CG2Engine::Vector4 lineColor;
    };

    // TutorialFlow::Notice の順に並べる。None は描画しない。
    constexpr std::array<TutorialBannerStyle, 4> kTutorialBannerStyles{{
        {},
        { { kBannerClear, kBannerNextRoom }, kUiGreen, kUiGreen },
        { { kBannerDefeated, kBannerRetry }, kUiDanger, kUiDanger },
        { { kBannerFinished, kBannerBackToTitle }, kUiWhite, kUiGreen },
    }};

    CG2Engine::Vector4 WithAlpha(const CG2Engine::Vector4& color, float alpha)
    {
        // RGBを使い、アルファだけを調整した色を返す。
        return { color.x, color.y, color.z, color.w * alpha };
    }

    float SmoothStep(float value)
    {
        value = std::clamp(value, 0.0f, 1.0f);
        return value * value * (3.0f - 2.0f * value);
    }
}

void GamePlayScene::EnableTutorial()
{
    tutorialMode_ = true;
    // 読み込み前に指定された時は、本編の準備が終わってから切り替える
    if (!initialized_) { return; }
    // タイトルで準備済みの本編を使い回し、モデルやUIを読み直さずにステージだけ替える。
    levelFilePath_ = kTutorialLevelPath;
    if (minimap_) {
        minimap_->Initialize(GetContext().spriteCommon, directionalLightResource_.Get(), kTutorialMinimapPath);
    }
    levelHotReload_.Initialize(levelFilePath_);
    ReloadLevel(false);
    // 弾切れで課題を進められなくならないよう、ハンドガンは何度でもリロードできる
    player_->SetUnlimitedHandgunReserve(true);
    // グレネードも弾切れを気にせず練習できるようにする。
    player_->SetUnlimitedGrenades(true);
    reloadNoticeText_ = "Tutorial loaded";
}

std::unique_ptr<Enemy> GamePlayScene::CreateLevelEnemy(const std::string& name, const CG2Engine::Vector3& position,
    const std::vector<CG2Engine::Vector3>& waypoints)
{
    auto enemy = std::make_unique<Enemy>();
    enemy->Initialize(GetContext().object3dCommon, GetContext().camera, position);
    ConfigureEnemyForLevel(*enemy);
    enemy->SetWaypoints(waypoints);
    ConfigureTutorialEnemy(*enemy, name);
    return enemy;
}

void GamePlayScene::ConfigureTutorialEnemy(Enemy& enemy, const std::string& name)
{
    // Enemy_T2_00 なら2番目の課題の敵。ナイフ・射撃・グレネードの練習用なので動かさない。
    const int step = ReadNumberAfter(name, "Enemy_T");
    if (step <= 0) { return; }
    enemy.SetTutorialStep(step);
    enemy.SetPassive(true);
}

void GamePlayScene::ResetTutorial(const std::vector<LevelObjectData>& allObjects)
{
    tutorial_.Reset();
    tutorialStepState_ = &GetTutorialStepState(TutorialFlow::kWalkStep);
    tutorialReachedGoal_ = false;
    tutorialDidRoll_ = false;
    tutorialFiredWeapons_ = 0;
    tutorialDeathFrames_ = 0;
    tutorialLeaving_ = false;
    tutorialCheckpoints_.clear();
    tutorialAmmoTotal_ = 0;

    // やり直し地点の高さは、ステージに置いたプレイヤーの高さに合わせる
    float playerY = 1.0f;
    for (const auto& object : allObjects) {
        if (object.objectKind == "player" || object.name == "Player") { playerY = object.translation.y; }
    }

    // 床の上面の高さ。弾薬を床に置くために使う
    auto groundHeight = [this](float x, float z) {
        float top = 0.0f;
        bool found = false;
        for (const auto& floor : floorColliders_) {
            if (!floor.hasCollider || std::abs(x - floor.center.x) > floor.size.x * 0.5f ||
                std::abs(z - floor.center.z) > floor.size.z * 0.5f) { continue; }
            const float floorTop = floor.center.y + floor.size.y * 0.5f;
            if (!found || floorTop > top) { top = floorTop; found = true; }
        }
        return top;
    };

    for (const auto& object : allObjects) {
        const int checkpoint = ReadNumberAfter(object.name, "TutorialCheckpoint_");
        if (checkpoint > 0) {
            tutorialCheckpoints_[checkpoint] = { object.translation.x, playerY, object.translation.z };
            continue;
        }
        if (object.name == "TutorialGoal_1") {
            tutorialGoal_ = object.translation;
            continue;
        }
        // JSON の配置名から弾薬の設定を探し、ラベル描画にも使う配列番号を取得する。
        const auto style = std::find_if(kAmmoDropStyles.begin(), kAmmoDropStyles.end(),
            [&object](const AmmoDropStyle& entry) { return object.name == entry.tutorialObjectName; });
        if (style == kAmmoDropStyles.end()) { continue; }
        const size_t styleIndex = static_cast<size_t>(style - kAmmoDropStyles.begin());

        constexpr float kHoverHeight = 0.36f;
        const float groundY = groundHeight(object.translation.x, object.translation.z);
        auto model = std::make_unique<CG2Engine::Object3d>();
        model->Initialize(GetContext().object3dCommon);
        model->SetModel(style->modelPath);
        model->SetCamera(GetContext().camera);
        model->SetTranslate({ object.translation.x, groundY + kHoverHeight, object.translation.z });
        model->UpdateTransform();
        AmmoDrop drop{ std::move(model), groundY, styleIndex };
        drop.pickupDelay = 0;
        drop.tutorial = true;
        ammoDrops_.push_back(std::move(drop));
        ++tutorialAmmoTotal_;
    }
}

int GamePlayScene::CountTutorialEnemies(int step, bool aliveOnly) const
{
    if (!aliveOnly) {
        const auto total = tutorialEnemyTotals_.find(step);
        return total == tutorialEnemyTotals_.end() ? 0 : total->second;
    }
    return static_cast<int>(std::count_if(enemies_.begin(), enemies_.end(),
        [step](const std::unique_ptr<Enemy>& enemy) {
            return !enemy->IsDead() && enemy->GetTutorialStep() == step;
        }));
}

// 課題の切り替えは現在の課題状態が判断し、達成表示の時間はTutorialFlowへ任せる。
class GamePlayScene::TutorialStepState {
public:
    explicit TutorialStepState(int step) : step_(step) {}
    virtual ~TutorialStepState() = default;
    virtual int GetChecks(const GamePlayScene& owner, std::array<TutorialCheck, 2>& checks) const = 0;
    virtual void RecordActions(GamePlayScene&) const {}
    virtual void EmitMarkers(GamePlayScene&) const {}
    virtual void Update(GamePlayScene& owner) const {
        if (owner.tutorial_.GetStep() != step_) {
            // クリア表示が終わった通知を受け、次の課題の状態へ一度だけ切り替える。
            owner.tutorialStepState_ = &GetTutorialStepState(owner.tutorial_.GetStep());
            owner.tutorialStepState_->Update(owner);
            return;
        }
        RecordActions(owner);
        if (owner.tutorial_.IsAcceptingProgress() && step_ < TutorialFlow::kStepCount) {
            std::array<TutorialCheck, 2> checks{};
            const int count = GetChecks(owner, checks);
            if (std::all_of(checks.begin(), checks.begin() + count,
                [](const TutorialCheck& check) { return check.done; })) { owner.tutorial_.CompleteStep(); }
        }
        EmitMarkers(owner);
    }
private:
    int step_; // 課題の識別にだけ使い、判定内容は派生クラスが担当する。
};

class GamePlayScene::WalkTutorialStep final : public GamePlayScene::TutorialStepState {
public:
    WalkTutorialStep() : TutorialStepState(TutorialFlow::kWalkStep) {}
    int GetChecks(const GamePlayScene& owner, std::array<TutorialCheck, 2>& checks) const override {
        checks[0] = { kCheckWalk, 0, 0, owner.tutorialReachedGoal_ };
        checks[1] = { kCheckRoll, 0, 0, owner.tutorialDidRoll_ };
        return 2;
    }
    void RecordActions(GamePlayScene& owner) const override {
        const CG2Engine::Vector3 position = owner.player_->GetWorldPosition();
        const float dx = position.x - owner.tutorialGoal_.x;
        const float dz = position.z - owner.tutorialGoal_.z;
        owner.tutorialReachedGoal_ |= dx * dx + dz * dz <= kGoalRadius * kGoalRadius;
        // キー入力だけで進めず、回避が実際に始まったことを確認する。
        owner.tutorialDidRoll_ |= owner.player_->IsRolling();
    }
    void EmitMarkers(GamePlayScene& owner) const override {
        if (!owner.tutorialReachedGoal_) {
            owner.EmitTutorialMarker(owner.tutorialGoal_, 1.4f, { 0.3f, 1.0f, 0.45f, 0.85f });
        }
    }
};

// 敵を倒す課題は同じ判定を共有し、対象となる課題番号だけを型で指定する。
template<int Step>
class GamePlayScene::DefeatTutorialStep final : public GamePlayScene::TutorialStepState {
public:
    DefeatTutorialStep() : TutorialStepState(Step) {}
    int GetChecks(const GamePlayScene& owner, std::array<TutorialCheck, 2>& checks) const override {
        const int total = owner.CountTutorialEnemies(Step, false);
        const int value = total - owner.CountTutorialEnemies(Step, true);
        checks[0] = { kCheckDefeat, value, total, total > 0 && value >= total };
        return 1;
    }
};

class GamePlayScene::AmmoTutorialStep final : public GamePlayScene::TutorialStepState {
public:
    AmmoTutorialStep() : TutorialStepState(TutorialFlow::kAmmoStep) {}
    int GetChecks(const GamePlayScene& owner, std::array<TutorialCheck, 2>& checks) const override {
        const size_t remaining = static_cast<size_t>(std::count_if(owner.ammoDrops_.begin(), owner.ammoDrops_.end(),
            [](const AmmoDrop& drop) { return drop.tutorial; }));
        const int picked = static_cast<int>(owner.tutorialAmmoTotal_ - std::min(remaining, owner.tutorialAmmoTotal_));
        const int total = static_cast<int>(owner.tutorialAmmoTotal_);
        checks[0] = { kCheckPickup, picked, total, picked >= total };
        const int guns = std::popcount(owner.tutorialFiredWeapons_);
        checks[1] = { kCheckGuns, guns, kRequiredGunCount, guns >= kRequiredGunCount };
        return 2;
    }
    void RecordActions(GamePlayScene& owner) const override {
        if (!owner.player_->HasFiredThisFrame()) { return; }
        // 銃の種類は状態ではなく識別データなので、対応するビットだけを記録する。
        constexpr std::array<uint32_t, 4> weaponBits{ 1u, 2u, 4u, 0u };
        owner.tutorialFiredWeapons_ |= weaponBits.at(static_cast<size_t>(owner.player_->GetAttackMode()));
    }
};

class GamePlayScene::GeneratorTutorialStep final : public GamePlayScene::TutorialStepState {
public:
    GeneratorTutorialStep() : TutorialStepState(TutorialFlow::kGeneratorStep) {}
    int GetChecks(const GamePlayScene& owner, std::array<TutorialCheck, 2>& checks) const override {
        const bool active = std::any_of(owner.generators_.begin(), owner.generators_.end(), [](const GeneratorData& generator) {
            return generator.activation.GetState() == GeneratorActivation::State::Active;
        });
        checks[0] = { kCheckGenerator, 0, 0, active };
        return 1;
    }
};

class GamePlayScene::PortalTutorialStep final : public GamePlayScene::TutorialStepState {
public:
    PortalTutorialStep() : TutorialStepState(TutorialFlow::kPortalStep) {}
    int GetChecks(const GamePlayScene& owner, std::array<TutorialCheck, 2>& checks) const override {
        checks[0] = { kCheckPortal, 0, 0, owner.tutorial_.IsFinished() };
        return 1;
    }
};

const GamePlayScene::TutorialStepState& GamePlayScene::GetTutorialStepState(int step) {
    static const WalkTutorialStep walk;
    static const DefeatTutorialStep<TutorialFlow::kKnifeStep> knife;
    static const AmmoTutorialStep ammo;
    static const DefeatTutorialStep<TutorialFlow::kShootingStep> shooting;
    static const DefeatTutorialStep<TutorialFlow::kGrenadeStep> grenade;
    static const GeneratorTutorialStep generator;
    static const PortalTutorialStep portal;
    const std::array<const TutorialStepState*, TutorialFlow::kStepCount> states{ &walk, &knife, &ammo, &shooting, &grenade, &generator, &portal };
    return *states.at(static_cast<size_t>(std::clamp(step, static_cast<int>(TutorialFlow::kWalkStep), TutorialFlow::kStepCount) - TutorialFlow::kWalkStep));
}

int GamePlayScene::GetTutorialChecks(std::array<TutorialCheck, 2>& checks) const {
    return tutorialStepState_->GetChecks(*this, checks);
}

void GamePlayScene::UpdateTutorial()
{
    tutorial_.Update();
    if (tutorial_.IsReadyToLeave()) {
        // 完了の表示を見せ終えたらタイトルへ戻る
        if (!tutorialLeaving_) {
            tutorialLeaving_ = true;
            GetSceneManager()->SetNextScene(std::make_unique<TitleScene>());
        }
        return;
    }

    // 現在の課題状態が、達成判定と次の課題への遷移を担当する。
    tutorialStepState_->Update(*this);
}

void GamePlayScene::UpdateTutorialDeath()
{
    if (tutorialDeathFrames_ == 0) { tutorial_.ShowRetry(TutorialFlow::Notice::Defeated); }
    ++tutorialDeathFrames_;
    // 敵とカメラは止めたまま、倒れる動作とお知らせの時間だけを進める
    player_->Update(GetContext().camera);
    tutorial_.Update();
    constexpr float dt = CG2Engine::FrameTiming::kSecondsPerFrame;
    if (particleSystem_) { particleSystem_->Update(dt); }
    if (bloodParticleSystem_) { bloodParticleSystem_->Update(dt); }
    if (grenadeSmokeParticleSystem_) { grenadeSmokeParticleSystem_->Update(dt); }
    generatorPreviousUpdate_ = std::chrono::steady_clock::now();
    if (auto* renderer = GetContext().offscreenRenderer) {
        renderer->SetLowHealthWarning(0.0f);
        renderer->SetVignetteIntensity(0.0f);
        renderer->SetPostEffectEnabled(CG2Engine::PostEffectType::Vignette, false);
    }
    if (tutorialDeathFrames_ < kDefeatedResetFrames) { return; }

    tutorialDeathFrames_ = 0;
    RespawnTutorialPlayer();
}

void GamePlayScene::RespawnTutorialPlayer()
{
    const auto checkpoint = tutorialCheckpoints_.find(tutorial_.GetStep());
    if (checkpoint != tutorialCheckpoints_.end()) { player_->SetSpawnPosition(checkpoint->second); }
    player_->Respawn();
    player_->SuppressFireUntilRelease();
    aimingVignetteIntensity_ = 0.0f;
    if (auto* renderer = GetContext().offscreenRenderer) {
        renderer->ResetDamageFeedback();
        renderer->SetDeathBlur(0.0f);
        renderer->SetPostEffectType(CG2Engine::PostEffectType::Copy);
    }
    if (followCamera_) { followCamera_->SetTarget(player_->GetWorldPosition()); }
}

void GamePlayScene::EmitTutorialMarker(const CG2Engine::Vector3& center, float radius, const CG2Engine::Vector4& color)
{
    if (!particleSystem_) { return; }
    // テレポーターと同じ螺旋の光を、色を変えて足元から上げる
    constexpr int kArmCount = 3;
    constexpr float kTwoPi = 6.28318530f;
    const float time = static_cast<float>(tutorial_.GetStepAge()) / CG2Engine::FrameTiming::kFramesPerSecond;
    for (int arm = 0; arm < kArmCount; ++arm) {
        const float angle = time * 3.0f + kTwoPi * static_cast<float>(arm) / static_cast<float>(kArmCount);
        const float c = std::cos(angle);
        const float s = std::sin(angle);
        const CG2Engine::Vector3 position{ center.x + c * radius, 0.1f, center.z + s * radius };
        const CG2Engine::Vector3 velocity{ -s * radius, 1.2f, c * radius };
        particleSystem_->Emit(position, { 0.35f, 0.35f, 0.35f }, velocity, color, 0.9f);
    }
}

void GamePlayScene::InitializeTutorialUi()
{
    // 描画中に初めて読み込むと描画設定が失われるため、先に読み込んでおく
    CG2Engine::TextureManager::GetInstance()->LoadTexture(kTutorialLabels);
    CG2Engine::TextureManager::GetInstance()->LoadTexture("Resources/hud/count_glyphs.png");
    auto create = [this](const char* texture) {
        auto sprite = std::make_unique<CG2Engine::Sprite>();
        sprite->Initialize(GetContext().spriteCommon, directionalLightResource_.Get(), texture);
        sprite->SetAnchorPoint({ 0.0f, 0.0f });
        return sprite;
    };
    tutorialPanel_ = create("Resources/white2x2.png");
    tutorialAccent_ = create("Resources/white2x2.png");
    tutorialBannerBack_ = create("Resources/white2x2.png");
    tutorialDivider_ = create("Resources/white2x2.png");
    tutorialControlsAccent_ = create("Resources/white2x2.png");
    for (auto& line : tutorialBannerLines_) {
        line = create("Resources/white2x2.png");
        line->SetAnchorPoint({ 0.5f, 0.5f });
    }
    for (auto& row : tutorialTextRows_) {
        row = create(kTutorialLabels);
        row->SetTextureSize({ kRowWidth, kRowHeight });
        row->SetSize({ kRowWidth * 0.5f, kRowHeight * 0.5f });
    }
    for (size_t i = 0; i < tutorialCheckLabels_.size(); ++i) {
        tutorialCheckLabels_[i] = create(kTutorialLabels);
        tutorialCheckLabels_[i]->SetTextureSize({ kRowWidth, kRowHeight });
        tutorialCheckLabels_[i]->SetSize({ kRowWidth * 0.5f, kRowHeight * 0.5f });
        tutorialCheckBoxes_[i] = create("Resources/white2x2.png");
        tutorialCheckFills_[i] = create("Resources/white2x2.png");
        for (auto& digit : tutorialCheckCounts_[i]) {
            digit = create("Resources/hud/count_glyphs.png");
            digit->SetTextureSize(kCountGlyphTextureSize);
            digit->SetSize(kCheckGlyphSize);
        }
    }
    for (auto& pip : tutorialStepPips_) { pip = create("Resources/white2x2.png"); }
    for (auto& label : tutorialBannerLabels_) {
        // お知らせの文字は画像と同じ大きさで、画面中央に表示する
        label = create(kTutorialLabels);
        label->SetAnchorPoint({ 0.5f, 0.0f });
        label->SetTextureSize({ kRowWidth, kRowHeight });
        label->SetSize({ kRowWidth, kRowHeight });
    }
    // 右下の操作説明。画像は2倍の解像度なので半分の大きさで表示する
    CG2Engine::TextureManager::GetInstance()->LoadTexture(kControlsGuide);
    tutorialControls_ = create(kControlsGuide);
    tutorialControls_->SetSize(kControlsGuideSize);
    tutorialControls_->SetPosition({ static_cast<float>(CG2Engine::WinApp::kClientWidth) - kControlsGuideSize.x - kControlsGuideMargin,
        static_cast<float>(CG2Engine::WinApp::kClientHeight) - kControlsGuideSize.y - kControlsGuideMargin });
    tutorialControls_->Update();
    // 操作説明の左端にも、課題パネルと同じ緑の線を引く
    tutorialControlsAccent_->SetPosition(tutorialControls_->GetPosition());
    tutorialControlsAccent_->SetSize({ kControlsGuideAccentWidth, kControlsGuideSize.y });
    tutorialControlsAccent_->SetColor(kUiDeepGreen);
    tutorialControlsAccent_->Update();
}

void GamePlayScene::DrawTutorialUi()
{
    if (!tutorialPanel_) { return; }
    GetContext().spriteCommon->CommonDrawSetting();
    if (tutorial_.IsFinished()) {
        DrawTutorialNotice();
        return;
    }
    // 操作説明はチュートリアルの間ずっと右下に出しておく
    tutorialControls_->Draw();
    tutorialControlsAccent_->Draw();

    const int step = tutorial_.GetStep();
    std::array<TutorialCheck, 2> checks{};
    const int checkCount = GetTutorialChecks(checks);
    const bool cleared = tutorial_.IsStepCleared(step);

    // 課題が切り替わったら、左から少し滑り込ませて表示する
    const float appear = SmoothStep(static_cast<float>(tutorial_.GetStepAge()) / kTaskPanelAppearFrames);
    const float alpha = appear;
    const float offsetX = (1.0f - appear) * -kTaskPanelSlideDistance;
    // 描画に使う色を読み取り専用で受け取る。
    auto place = [](CG2Engine::Sprite& sprite, CG2Engine::Vector2 position, const CG2Engine::Vector4& color) {
        sprite.SetPosition(position);
        sprite.SetColor(color);
        sprite.Update();
        sprite.Draw();
    };

    // 緑がかった黒いパネルと、左端の緑の線。達成すると明るい緑に変わる
    const float panelHeight = kCheckTop - kPanelY + static_cast<float>(checkCount) * kCheckSpacing + kTaskPanelBottomPadding;
    tutorialPanel_->SetSize({ kPanelWidth, panelHeight });
    place(*tutorialPanel_, { kPanelX + offsetX, kPanelY }, WithAlpha(kUiPanel, alpha));
    tutorialAccent_->SetSize({ kTaskAccentWidth, panelHeight });
    place(*tutorialAccent_, { kPanelX + offsetX, kPanelY }, WithAlpha(cleared ? kUiGreen : kUiDeepGreen, alpha));
    // 説明とチェック項目の間に、薄い緑の区切り線を引く
    tutorialDivider_->SetSize({ kPanelWidth - 40.0f, 1.0f });
    place(*tutorialDivider_, { kPanelX + kTaskTextInset + offsetX, kCheckTop - kTaskDividerOffset }, WithAlpha(kUiDeepGreen, alpha * kTaskDividerOpacity));

    // 右上に全体の進み具合を課題の数だけ四角で出す。済みは緑、今は白
    for (size_t i = 0; i < tutorialStepPips_.size(); ++i) {
        const int pipStep = static_cast<int>(i) + 1;
        CG2Engine::Vector4 color = WithAlpha(kUiInactive, alpha);
        if (tutorial_.IsStepCleared(pipStep)) { color = WithAlpha(kUiGreen, alpha); }
        else if (pipStep == step) { color = WithAlpha(kUiWhite, alpha); }
        tutorialStepPips_[i]->SetSize({ kTaskPipSize, kTaskPipSize });
        const float x = kPanelX + kPanelWidth - kTaskPipRightMargin - static_cast<float>(tutorialStepPips_.size() - i) * kTaskPipSpacing;
        place(*tutorialStepPips_[i], { x + offsetX, kPanelY + kTaskPipTopOffset }, color);
    }

    // 見出しと2行の説明
    const float textY[] = { kPanelY + 6.0f, kPanelY + 48.0f, kPanelY + 74.0f };
    for (size_t i = 0; i < tutorialTextRows_.size(); ++i) {
        const float row = static_cast<float>((step - TutorialFlow::kWalkStep) * kTextRowsPerStep + static_cast<int>(i));
        tutorialTextRows_[i]->SetTextureLeftTop({ 0.0f, row * kRowHeight });
        place(*tutorialTextRows_[i], { kPanelX + kTaskTextInset + offsetX, textY[i] },
            WithAlpha(i == 0 ? kUiWhite : kUiSubText, alpha));
    }

    // チェック項目。白い枠の四角は、達成すると緑で塗りつぶす。文字と数も緑に変わる
    for (int i = 0; i < checkCount; ++i) {
        const TutorialCheck& check = checks[i];
        const float y = kCheckTop + static_cast<float>(i) * kCheckSpacing;
        const CG2Engine::Vector4 color = WithAlpha(check.done ? kUiGreen : kUiWhite, alpha);
        tutorialCheckBoxes_[i]->SetSize({ kCheckBoxSize, kCheckBoxSize });
        place(*tutorialCheckBoxes_[i], { kPanelX + 22.0f + offsetX, y + 9.0f },
            check.done ? color : WithAlpha(kUiSubText, alpha));
        tutorialCheckFills_[i]->SetSize({ kCheckFillSize, kCheckFillSize });
        place(*tutorialCheckFills_[i], { kPanelX + 24.0f + offsetX, y + 11.0f },
            check.done ? color : CG2Engine::Vector4{ kUiPanel.x, kUiPanel.y, kUiPanel.z, alpha });
        tutorialCheckLabels_[i]->SetTextureLeftTop({ 0.0f, static_cast<float>(kCheckLabelRow + check.label) * kRowHeight });
        place(*tutorialCheckLabels_[i], { kPanelX + kCheckLabelInset + offsetX, y }, color);
        if (check.target <= 0) { continue; }
        // 「1/3」の3文字を、数字画像(0〜9と/)から切り出して並べる
        const int glyphs[] = { std::min(check.value, 9), kCountSlashGlyph, std::min(check.target, 9) };
        for (size_t g = 0; g < std::size(glyphs); ++g) {
            auto& digit = *tutorialCheckCounts_[i][g];
            digit.SetTextureLeftTop({ static_cast<float>(glyphs[g]) * kCountGlyphTextureSize.x, 0.0f });
            const float x = kPanelX + kPanelWidth - kCheckCountRightInset + static_cast<float>(g) * kCheckGlyphSize.x;
            place(digit, { x + offsetX, y + kCheckCountBaselineOffset }, color);
        }
    }

    DrawTutorialNotice();
}

void GamePlayScene::DrawTutorialNotice()
{
    const TutorialFlow::Notice notice = tutorial_.GetNotice();
    if (notice == TutorialFlow::Notice::None || !tutorialBannerBack_) { return; }
    const auto& style = kTutorialBannerStyles[static_cast<size_t>(notice)];
    GetContext().spriteCommon->CommonDrawSetting();

    // 出始めと消え際をなめらかにする
    const float elapsed = static_cast<float>(tutorial_.GetNoticeDuration() - tutorial_.GetNoticeFrames());
    const float alpha = SmoothStep(elapsed / kBannerFadeInFrames) * SmoothStep(static_cast<float>(tutorial_.GetNoticeFrames()) / kBannerFadeOutFrames);
    const float pop = 1.0f + kBannerPopScale * (1.0f - SmoothStep(elapsed / kBannerPopFrames));

    const float centerX = static_cast<float>(CG2Engine::WinApp::kClientWidth) * 0.5f;
    // チェック項目が2つある時の課題パネル(下端y=200)と重ならない高さに置く
    constexpr float kBannerTop = 222.0f;
    tutorialBannerBack_->SetPosition({ centerX - kBannerWidth * 0.5f, kBannerTop - kBannerTopPadding });
    tutorialBannerBack_->SetSize({ kBannerWidth, kBannerHeight });
    tutorialBannerBack_->SetColor(WithAlpha(kUiPanel, alpha));
    tutorialBannerBack_->Update();
    tutorialBannerBack_->Draw();
    // 開始演出のシャッターの合わせ目と同じく、上下の線を中央から左右へ伸ばす
    const float lineWidth = kBannerWidth * (1.0f - std::pow(1.0f - SmoothStep(elapsed / kBannerLineOpenFrames), 3.0f));
    for (size_t i = 0; i < tutorialBannerLines_.size(); ++i) {
        auto& line = *tutorialBannerLines_[i];
        line.SetPosition({ centerX, i == 0 ? kBannerTop - kBannerTopPadding : kBannerTop - kBannerTopPadding + kBannerHeight });
        line.SetSize({ lineWidth, 2.0f });
        line.SetColor(WithAlpha(style.lineColor, alpha));
        line.Update();
        line.Draw();
    }

    for (size_t i = 0; i < tutorialBannerLabels_.size(); ++i) {
        auto& label = *tutorialBannerLabels_[i];
        const float scale = i == 0 ? pop : 1.0f;
        label.SetTextureLeftTop({ 0.0f, static_cast<float>(kBannerRow + style.rows[i]) * kRowHeight });
        label.SetSize({ kRowWidth * scale, kRowHeight * scale });
        label.SetPosition({ centerX, kBannerTop + (i == 0 ? 0.0f : kBannerSecondRowOffset) - (scale - 1.0f) * kRowHeight * 0.5f });
        label.SetColor(WithAlpha(i == 0 ? style.mainColor : kUiSubText, alpha));
        label.Update();
        label.Draw();
    }
}
