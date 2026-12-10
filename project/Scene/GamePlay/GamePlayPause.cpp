#include <cstdint>
#include "GamePlayScene.h"
#include "../Title/TitleScene.h"
#include "../SceneManager.h"
#include "../../Engine/Base/Offscreen/OffscreenRenderer.h"
#include "../../Engine/Graphics2D/Sprite/Sprite.h"
#include "../../Engine/Graphics2D/Sprite/SpriteCommon.h"
#include <algorithm>

namespace {
    // ポーズ画面の配置、表示速度、選択時の色。
    const float kBriefingButtonTextureX = 584.0f;
    const float kBriefingButtonTextureY = 486.0f;
    const float kPauseSlideDistance = 12.0f;
    const float kPauseDimOpacity = 0.68f;
    const float kPauseShadeOpacity = 0.65f;
    const float kPausePanelOpacity = 0.42f;
    const float kPauseHeadingY = 171.0f;
    const float kPauseLabelX = 434.0f;
    const float kPauseSelectionResponse = 0.22f;
    const float kPauseIdleBrightness = 0.52f;
    const float kPauseSelectedBrightnessGain = 0.44f;
    const float kPauseTextBlueScale = 0.98f;
    const float kPauseSelectedTextOffset = 5.0f;
    const float kPauseSelectedRowOpacity = 0.33f;
    const float kBriefingLineOpacity = 0.95f;
    const float kBriefingIdleButtonBrightness = 0.88f;

    // パネル、選択行、選択マーカーを配置する座標とサイズ。
    const cg2Engine::Vector2 kPausePanelPosition{ 374.0f, 140.0f };
    const cg2Engine::Vector2 kPausePanelSize{ 532.0f, 374.0f };

    const cg2Engine::Vector2 kPauseRowSize{ 475.0f, 64.0f };
    const cg2Engine::Vector2 kPauseMarkerSize{ 3.0f, 20.0f };
    const cg2Engine::Vector2 kPauseMarkerOffset{ 415.0f, 22.0f };
    const cg2Engine::Vector3 kPauseDimRgb{ 0.01f, 0.012f, 0.018f };
    const cg2Engine::Vector3 kPausePanelRgb{ 0.008f, 0.012f, 0.010f };
    const cg2Engine::Vector3 kPauseHeadingRgb{ 0.91f, 0.91f, 0.89f };
    const cg2Engine::Vector3 kPauseRowRgb{ 0.035f, 0.26f, 0.10f };
    const cg2Engine::Vector3 kPauseMarkerRgb{ 0.16f, 0.72f, 0.34f };
    const cg2Engine::Vector3 kBriefingLineRgb{ 0.88f, 0.97f, 1.0f };

    // 黒い背景と白い文字に、ゲームの雰囲気に合わせた緑の選択表示を重ねる。
    constexpr float kMenuX = 405.0f;
    constexpr float kRowY[] = { 260.0f, 334.0f, 408.0f };
    enum class PauseOption { kResume, kControls, kTitle };
    // カードとボタンを同じ比率で縮め、周囲に遷移演出が見える余白を取る。
    constexpr float kBriefingScale = 0.85f;
    constexpr cg2Engine::Vector2 kBriefingSize{ 960.0f * kBriefingScale, 540.0f * kBriefingScale };
    constexpr cg2Engine::Vector2 kBriefingButtonTextureSize{ 336.0f, 44.0f };
    // ラベル画像の1行分のサイズと、ゲーム内の表示倍率。
    constexpr cg2Engine::Vector2 kPauseLabelTextureSize{ 1200.0f, 128.0f };
    const float kPauseLabelScale = 0.5f;
    const cg2Engine::Vector2 kPauseLabelSize{
        kPauseLabelTextureSize.x * kPauseLabelScale,
        kPauseLabelTextureSize.y * kPauseLabelScale
    };
    // ブリーフィング画面を開いたときの背景色。
    const cg2Engine::Vector4 kBriefingDimColor{ 0.01f, 0.025f, 0.019f, 0.45f };

    // 横線の伸縮とカードの開閉に使うフレーム数。
    constexpr std::int32_t kBriefingLineFrames = 4;
    constexpr std::int32_t kBriefingOpenFrames = 13;
    constexpr std::int32_t kBriefingCloseFrames = 10;
    float EasePause(float value) { return value*value*(3.0f-2.0f*value); }

    bool ContainsPoint(const cg2Engine::Sprite& sprite, const cg2Engine::Vector2& point) {
        const cg2Engine::Vector2& position = sprite.GetPosition();
        const cg2Engine::Vector2& size = sprite.GetSize();
        return point.x >= position.x && point.x <= position.x + size.x &&
            point.y >= position.y && point.y <= position.y + size.y;
    }
}

void GamePlayScene::InitializePauseUi() {
    pause_.Reset();
    pauseSelection_ = 0;
    pauseSelectionAmounts_ = { 1.0f };
    auto create = [this](const char* texture) {
        auto sprite = std::make_unique<cg2Engine::Sprite>();
        sprite->Initialize(GetContext().spriteCommon, directionalLightResource_.Get(), texture);
        sprite->SetAnchorPoint({ 0, 0 });
        return sprite;
    };
    pauseDim_ = create("Resources/white2x2.png");
    pauseShade_ = create("Resources/title/title_shade.png");
    pausePanel_ = create("Resources/white2x2.png");
    pauseBlackout_ = create("Resources/white2x2.png");
    // ブリーフィングは共通のカードと、場面別の決定ボタンで構成する。
    briefingDim_ = create("Resources/white2x2.png");
    briefingDim_->SetSize({ static_cast<float>(cg2Engine::WinApp::kClientWidth), static_cast<float>(cg2Engine::WinApp::kClientHeight) });
    briefingDim_->SetColor(kBriefingDimColor);
    briefingDim_->Update();
    const cg2Engine::Vector2 briefingCenter{ cg2Engine::WinApp::kClientWidth * 0.5f, cg2Engine::WinApp::kClientHeight * 0.5f };
    const cg2Engine::Vector2 briefingPosition{ briefingCenter.x - kBriefingSize.x * 0.5f,
        briefingCenter.y - kBriefingSize.y * 0.5f };
    briefingPanel_ = create("Resources/hud/controls_briefing.png");
    briefingPanel_->SetAnchorPoint({ 0.5f, 0.5f });
    briefingPanel_->SetPosition(briefingCenter);
    briefingPanel_->SetSize(kBriefingSize);
    briefingPanel_->Update();
    briefingButton_ = create("Resources/hud/controls_briefing_buttons.png");
    briefingButton_->SetPosition({ briefingPosition.x + kBriefingButtonTextureX * kBriefingScale,
        briefingPosition.y + kBriefingButtonTextureY * kBriefingScale });
    briefingButton_->SetTextureSize(kBriefingButtonTextureSize);
    briefingButton_->SetSize({ kBriefingButtonTextureSize.x * kBriefingScale,
        kBriefingButtonTextureSize.y * kBriefingScale });
    briefingLine_ = create("Resources/white2x2.png");
    briefingLine_->SetAnchorPoint({ 0.5f, 0.5f });
    briefingLine_->SetPosition(briefingCenter);
    for (size_t i = 0; i < pauseLabels_.size(); ++i) {
        pauseLabels_[i] = create("Resources/hud/pause_labels.png");
        // 1行ずつ切り出し、文字の配置はSpriteの座標で調整する。
        pauseLabels_[i]->SetTextureLeftTop({ 0.0f, static_cast<float>(i) * kPauseLabelTextureSize.y });
        pauseLabels_[i]->SetTextureSize(kPauseLabelTextureSize);
        pauseLabels_[i]->SetSize(kPauseLabelSize);
    }
    for (size_t i = 0; i < pauseRows_.size(); ++i) {
        pauseRows_[i] = create("Resources/white2x2.png");
        pauseMarkers_[i] = create("Resources/white2x2.png");
    }
    UpdatePauseVisuals();
}

bool GamePlayScene::UpdatePauseMenu(float seconds) {
    cg2Engine::Input* input = GetContext().input;
    if (!input) { return pause_.IsPaused(); }
    if (pause_.IsBriefingOpen()) {
        // EscやTabは説明だけを閉じ、同じ入力でゲームを再開しない。
        if (UpdateControlsBriefing(false)) { pause_.CloseBriefing(); }
        return true;
    }
    const bool wasPaused = pause_.IsPaused();
    // 通常プレイ中は、ポーズ用Spriteの更新を行わない。
    if (!wasPaused && !input->TriggerKey(DIK_TAB)) { return false; }
    const bool opened = !wasPaused && input->TriggerKey(DIK_TAB);
    if (input->TriggerKey(DIK_TAB)) {
        if (opened) {
            pauseSelection_ = 0;
            pauseSelectionAmounts_ = { 1.0f };
        }
        pause_.Toggle();
    } else if (wasPaused && input->TriggerKey(DIK_ESCAPE)) {
        pause_.Resume();
    }
    const PauseState::Event event = pause_.Update(seconds);
    if (event == PauseState::Event::kResumed && player_) {
        // メニューの決定クリックを、復帰直後のAR連射へ持ち越さない。
        player_->SuppressFireUntilRelease();
    }
    if (event == PauseState::Event::kReturnToTitle) {
        // 黒画面を描くフレームを確保し、次の更新でタイトルを初期化する。
        if (GetContext().isDebugMode) { *GetContext().isDebugMode = false; }
        GetSceneManager()->SetNextScene(std::make_unique<TitleScene>());
    }
    UpdatePauseVisuals();
    if (!opened && pause_.CanSelect()) {
        const cg2Engine::Vector2 mouse = input->GetMousePosition();
        const cg2Engine::Vector2 delta = input->GetMouseDelta();
        std::int32_t hovered = -1;
        for (size_t i = 0; i < pauseRows_.size(); ++i) {
            if (ContainsPoint(*pauseRows_[i], mouse)) { hovered = static_cast<std::int32_t>(i); }
        }
        // マウスを動かした場合だけホバーを使い、キーボードの選択を上書きしない。
        if (hovered >= 0 && (delta.x != 0.0f || delta.y != 0.0f)) { pauseSelection_ = hovered; }
        // 上下キーとW/Sで3項目を順に選ぶ。端まで来たら反対側へ回る。
        const std::int32_t rowCount = static_cast<std::int32_t>(pauseRows_.size());
        if (input->TriggerKey(DIK_UP) || input->TriggerKey(DIK_W)) {
            pauseSelection_ = (pauseSelection_ + rowCount - 1) % rowCount;
        } else if (input->TriggerKey(DIK_DOWN) || input->TriggerKey(DIK_S)) {
            pauseSelection_ = (pauseSelection_ + 1) % rowCount;
        }
        const bool clicked = hovered >= 0 && input->TriggerMouseLeft();
        if (clicked) { pauseSelection_ = hovered; }
        if (clicked || input->TriggerKey(DIK_RETURN) || input->TriggerKey(DIK_SPACE)) {
            switch (static_cast<PauseOption>(pauseSelection_)) {
            case PauseOption::kResume:
                pause_.Resume();
                break;
            case PauseOption::kControls:
                pause_.OpenBriefing();
                BeginControlsBriefing();
                break;
            case PauseOption::kTitle:
                pause_.ReturnToTitle();
                break;
            }
        }
        UpdatePauseVisuals();
    }
    // 閉じ終わったフレームも入力を消費し、ゲームの更新は次のフレームから再開する。
    return wasPaused || pause_.IsPaused();
}

void GamePlayScene::UpdatePauseVisuals() {
    if (!pauseDim_) { return; }
    const float amount = EasePause(pause_.GetAmount());
    const float blackout = EasePause(pause_.GetReturnAmount());
    const float alpha = amount*(1.0f-blackout);
    const float slide = (1.0f-amount)*kPauseSlideDistance;
    // スプライトに設定する色を読み取り専用で受け取る。
    auto place = [](cg2Engine::Sprite* sprite, cg2Engine::Vector2 position, cg2Engine::Vector2 size, const cg2Engine::Vector4& color) {
        sprite->SetPosition(position);
        sprite->SetSize(size);
        sprite->SetColor(color);
        sprite->Update();
    };
    const cg2Engine::Vector2 screen{ static_cast<float>(cg2Engine::WinApp::kClientWidth), static_cast<float>(cg2Engine::WinApp::kClientHeight) };
    place(pauseDim_.get(), { 0, 0 }, screen, { kPauseDimRgb.x, kPauseDimRgb.y, kPauseDimRgb.z, amount*kPauseDimOpacity });
    place(pauseShade_.get(), { 0, 0 }, screen, { 1, 1, 1, amount*kPauseShadeOpacity });
    place(pausePanel_.get(), { kPausePanelPosition.x, kPausePanelPosition.y + slide }, kPausePanelSize, { kPausePanelRgb.x, kPausePanelRgb.y, kPausePanelRgb.z, alpha*kPausePanelOpacity });
    // 見出しと3つの選択肢を表示する。
    for (size_t i = 0; i < pauseLabels_.size(); ++i) {
        cg2Engine::Vector4 color{ kPauseHeadingRgb.x, kPauseHeadingRgb.y, kPauseHeadingRgb.z, alpha };
        cg2Engine::Vector2 position{ kMenuX, kPauseHeadingY };
        if (i > 0) {
            const size_t row = i-1;
            position = { kPauseLabelX, kRowY[row] };
            const float target = static_cast<std::int32_t>(row) == pauseSelection_ ? 1.0f : 0.0f;
            pauseSelectionAmounts_[row] += (target-pauseSelectionAmounts_[row])*kPauseSelectionResponse;
            const float selection = pauseSelectionAmounts_[row];
            const float brightness = kPauseIdleBrightness+selection*kPauseSelectedBrightnessGain;
            color = { brightness, brightness, brightness*kPauseTextBlueScale, alpha };
            position.x += selection*kPauseSelectedTextOffset;
            place(pauseRows_[row].get(), { kMenuX, kRowY[row]+slide }, kPauseRowSize,
                { kPauseRowRgb.x, kPauseRowRgb.y, kPauseRowRgb.z, alpha*selection*kPauseSelectedRowOpacity });
            place(pauseMarkers_[row].get(), { kPauseMarkerOffset.x, kRowY[row] + kPauseMarkerOffset.y + slide }, kPauseMarkerSize,
                { kPauseMarkerRgb.x, kPauseMarkerRgb.y, kPauseMarkerRgb.z, alpha*selection });
        }
        position.y += slide;
        place(pauseLabels_[i].get(), position, kPauseLabelSize, color);
    }
    place(pauseBlackout_.get(), { 0, 0 }, screen, { 0, 0, 0, blackout });
}

void GamePlayScene::BeginControlsBriefing() {
    // 作戦前とポーズのどちらから開いても、細い横線から始める。
    ChangeBriefingState(BriefingTransition::kOpening);
    briefingTransitionFrame_ = 0;
    briefingInputReady_ = false;
}

// ガイドの更新は現在の状態へ委譲し、表示用には識別子だけを返す。
class GamePlayScene::BriefingState {
public:
    virtual ~BriefingState() = default;
    virtual BriefingTransition GetTransition() const = 0;
    virtual void Enter(GamePlayScene&) const {}
    virtual bool Update(GamePlayScene& owner, bool beforeMission) const = 0;
};

class GamePlayScene::BriefingOpeningState final : public GamePlayScene::BriefingState {
public:
    BriefingTransition GetTransition() const override { return BriefingTransition::kOpening; }
    void Enter(GamePlayScene& owner) const override { owner.briefingTransitionFrame_ = 0; }
    bool Update(GamePlayScene& owner, bool beforeMission) const override {
        if (++owner.briefingTransitionFrame_ >= kBriefingOpenFrames) {
            owner.ChangeBriefingState(BriefingTransition::kOpen);
            return owner.briefingState_->Update(owner, beforeMission);
        }
        // 登場中にも前の画面の決定ボタンが離されたかだけを記録する。
        owner.UpdateBriefingConfirm(beforeMission);
        return false;
    }
};

class GamePlayScene::BriefingOpenState final : public GamePlayScene::BriefingState {
public:
    BriefingTransition GetTransition() const override { return BriefingTransition::kOpen; }
    bool Update(GamePlayScene& owner, bool beforeMission) const override {
        if (owner.UpdateBriefingConfirm(beforeMission)) { owner.ChangeBriefingState(BriefingTransition::kClosing); }
        return false;
    }
};

class GamePlayScene::BriefingClosingState final : public GamePlayScene::BriefingState {
public:
    BriefingTransition GetTransition() const override { return BriefingTransition::kClosing; }
    void Enter(GamePlayScene& owner) const override { owner.briefingTransitionFrame_ = 0; }
    bool Update(GamePlayScene& owner, bool) const override {
        return ++owner.briefingTransitionFrame_ >= kBriefingCloseFrames;
    }
};

const GamePlayScene::BriefingState& GamePlayScene::GetBriefingState(BriefingTransition transition) {
    static const BriefingOpeningState sOpening;
    static const BriefingOpenState sOpen;
    static const BriefingClosingState sClosing;
    const std::array<const BriefingState*, 3> states{ &sOpening, &sOpen, &sClosing };
    return *states.at(static_cast<size_t>(transition));
}

void GamePlayScene::ChangeBriefingState(BriefingTransition transition) {
    briefingState_ = &GetBriefingState(transition);
    briefingState_->Enter(*this);
}

GamePlayScene::BriefingTransition GamePlayScene::GetBriefingTransition() const {
    return briefingState_->GetTransition();
}

bool GamePlayScene::UpdateControlsBriefing(bool beforeMission) {
    return briefingState_->Update(*this, beforeMission);
}

bool GamePlayScene::UpdateBriefingConfirm(bool beforeMission) {
    cg2Engine::Input* input = GetContext().input;
    if (!input) { return false; }
    if (!briefingInputReady_) {
        // 開く操作が離れるまで、同じ入力をガイドの決定に使わない。
        briefingInputReady_ = !input->PushKey(DIK_RETURN) && !input->PushKey(DIK_SPACE) && !input->PushMouseLeft();
        return false;
    }
    if (GetBriefingTransition() != BriefingTransition::kOpen) { return false; }
    const bool clicked = input->TriggerMouseLeft() && ContainsPoint(*briefingButton_, input->GetMousePosition());
    return clicked || input->TriggerKey(DIK_RETURN) || input->TriggerKey(DIK_SPACE) ||
        (!beforeMission && (input->TriggerKey(DIK_ESCAPE) || input->TriggerKey(DIK_TAB)));
}
void GamePlayScene::DrawControlsBriefing(bool beforeMission) {
    float cardAmount = 1.0f;
    float lineWidth = 0.0f;
    float lineAlpha = 0.0f;
    const float frame = static_cast<float>(briefingTransitionFrame_);
    if (GetBriefingTransition() == BriefingTransition::kOpening) {
        // 点灯時は横線を伸ばし、そこから上下へカードを広げる。
        cardAmount = EasePause(std::clamp((frame - kBriefingLineFrames) /
            (kBriefingOpenFrames - kBriefingLineFrames), 0.0f, 1.0f));
        lineWidth = EasePause(std::min(1.0f, frame / kBriefingLineFrames));
        lineAlpha = (1.0f - cardAmount) * kBriefingLineOpacity;
    } else if (GetBriefingTransition() == BriefingTransition::kClosing) {
        // 消灯時はカードを中央にたたみ、最後に横線を縮めて消す。
        constexpr std::int32_t kCollapseFrames = kBriefingCloseFrames - kBriefingLineFrames;
        cardAmount = 1.0f - EasePause(std::min(1.0f, frame / kCollapseFrames));
        lineWidth = 1.0f - EasePause(std::clamp((frame - kCollapseFrames) / kBriefingLineFrames, 0.0f, 1.0f));
        lineAlpha = (1.0f - cardAmount) * lineWidth * kBriefingLineOpacity;
    }
    // 作戦前は、カードの外側に読み込み後の走査線をそのまま見せる。
    if (!beforeMission && cardAmount > 0.0f) {
        // カードの開き具合に応じて、背景の不透明度だけを変える。
        cg2Engine::Vector4 dimColor = kBriefingDimColor;
        dimColor.w *= cardAmount;
        briefingDim_->SetColor(dimColor);
        briefingDim_->Draw();
    }
    if (cardAmount > 0.0f) {
        briefingPanel_->SetSize({ kBriefingSize.x, kBriefingSize.y * cardAmount });
        briefingPanel_->Update();
        briefingPanel_->Draw();
    }
    if (lineWidth > 0.0f && lineAlpha > 0.0f) {
        briefingLine_->SetSize({ kBriefingSize.x * lineWidth, 2.0f });
        briefingLine_->SetColor({ kBriefingLineRgb.x, kBriefingLineRgb.y, kBriefingLineRgb.z, lineAlpha });
        briefingLine_->Update();
        briefingLine_->Draw();
    }
    if (GetBriefingTransition() != BriefingTransition::kOpen) { return; }
    // 上段は作戦開始、下段はポーズに戻るボタンを収録している。
    briefingButton_->SetTextureLeftTop({ 0.0f, beforeMission ? 0.0f : kBriefingButtonTextureSize.y });
    cg2Engine::Input* input = GetContext().input;
    const float brightness = input && ContainsPoint(*briefingButton_, input->GetMousePosition()) ? 1.0f : kBriefingIdleButtonBrightness;
    briefingButton_->SetColor({ brightness, brightness, brightness, 1.0f });
    briefingButton_->Update();
    briefingButton_->Draw();
}

void GamePlayScene::DrawOverlay() {
    // 倒れている最中は、開始の文字やポーズ画面を重ねない。
    if (demoResult_ || (player_ && player_->IsDead())) { return; }
    const bool showBriefing = briefingBeforeMission_ || pause_.IsBriefingOpen();
    const bool showMissionStart = missionStartActive_ && missionStartLabel_ && missionStartLine_;
    const bool showClearShutter = clearShutterFrame_ > 0;
    const bool showBossDefeat = bossDefeatFrame_ > 0;
    if (!showBossDefeat && !showClearShutter && !showBriefing && !showMissionStart && (!pause_.IsPaused() || !pauseDim_)) { return; }
    // 衝撃波やBloomの後に描画し、ポーズの文字を歪ませたり発光させたりしない。
    auto* list = GetContext().dxCommon->GetCommandList();
    const auto rtv = GetContext().dxCommon->GetCurrentBackBufferRTVHandle();
    const auto dsv = GetContext().dxCommon->GetDSVHandle();
    list->OMSetRenderTargets(1, &rtv, FALSE, &dsv);
    list->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
    GetContext().spriteCommon->CommonDrawSetting();
    if (showBossDefeat) {
        // 画面効果のあとに黒帯を置き、明るい爆発が帯へにじまないようにする。
        for (auto& bar : bossDefeatBars_) { bar->Draw(); }
    }
    if (showClearShutter) {
        // 黒帯の上からシャッターを閉じ、いつものリザルトへつなぐ。
        DrawShutter();
        return;
    }
    if (showBossDefeat) { return; }
    if (showBriefing) {
        DrawControlsBriefing(briefingBeforeMission_);
        return;
    }
    // 作戦開始の文字はBloomや衝撃波の後に重ね、輪郭をくっきり保つ。
    if (showMissionStart) {
        missionStartLine_->Draw();
        missionStartLabel_->Draw();
    }
    if (!pause_.IsPaused() || !pauseDim_) { return; }
    pauseDim_->Draw();
    pauseShade_->Draw();
    pausePanel_->Draw();
    for (auto& row : pauseRows_) { row->Draw(); }
    for (auto& marker : pauseMarkers_) { marker->Draw(); }
    for (auto& label : pauseLabels_) { label->Draw(); }
    pauseBlackout_->Draw();
}
