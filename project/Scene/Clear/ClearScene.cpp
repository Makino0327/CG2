#include <cstdint>
#include "ClearScene.h"
#include "../../Engine/Base/WinApp/WinApp.h"
#include "../../Engine/Utils/FrameTiming.h"
#include <algorithm>
#include <cmath>
#include <format>
#include "../../Engine/Graphics2D/Sprite/Sprite.h"
#include "../../Engine/Graphics2D/Sprite/SpriteCommon.h"
#include "../TransitionScanEffect.h"

namespace {
    // 戦績カードの外枠、内側、区切り線と見出しの配置。
    const cg2Engine::Vector2 kSummaryCardPosition{ 222.0f, 130.0f };
    const cg2Engine::Vector2 kSummaryCardSize{ 836.0f, 460.0f };
    const cg2Engine::Vector2 kSummaryInnerPosition{ kSummaryCardPosition.x + 1.0f, kSummaryCardPosition.y + 1.0f };
    const cg2Engine::Vector2 kSummaryInnerSize{ kSummaryCardSize.x - 2.0f, kSummaryCardSize.y - 2.0f };
    const cg2Engine::Vector4 kSummaryInnerColor{ 0.008f, 0.014f, 0.01f, 1.0f };
    const cg2Engine::Vector2 kSummaryTitlePosition{ 250.0f, 149.0f };
    const cg2Engine::Vector2 kSummaryTitleTextureSize{ 480.0f, 96.0f };
    const cg2Engine::Vector2 kSummaryTitleSize{ 280.0f, 56.0f };
    const cg2Engine::Vector2 kSummaryRankTextureSize{ 224.0f, 224.0f };
    const cg2Engine::Vector2 kSummaryRankPosition{ 357.0f, 359.0f };
    const float kSummaryRankTextureY = 400.0f;
    const cg2Engine::Vector2 kStatLabelTextureSize{ 304.0f, 48.0f };
    const cg2Engine::Vector2 kStatLabelSize{ 190.0f, 30.0f };
    const cg2Engine::Vector2 kStatDigitTextureSize{ 48.0f, 64.0f };
    const float kStatDigitTextureY = 624.0f;

    // 戦績の表示間隔と選択色。
    const float kFirstStatY = 238.0f;
    const float kStatRowHeight = 50.0f;
    const float kClearSelectedOpacity = 0.33f;
    const float kClearIdleOpacity = 0.15f;
    const float kClearIdleMarkerOpacity = 0.6f;

    // クリア画面の配置・色・表示時刻は、変更前の値を維持する。
    constexpr std::int32_t kFadeDuration = 30;
    constexpr std::int32_t kDemoClearConfirmFrame = 3 * cg2Engine::frameTiming::kFramesPerSecond;
    constexpr float kButtonWidth = 240.0f;
    constexpr float kButtonX = (cg2Engine::WinApp::kClientWidth - kButtonWidth) * 0.5f;
    constexpr float kButtonHeight = 44.0f;
    constexpr float kButtonTopY = 519.0f;
    constexpr std::int32_t kFirstStatFrame = 12;
    constexpr std::int32_t kStatIntervalFrames = 12;
    constexpr std::int32_t kStatFadeFrames = 8;
    constexpr std::int32_t kRankPauseFrames = 16;
    constexpr std::int32_t kRankFadeFrames = 12;
    constexpr cg2Engine::Vector4 kClearAccentColor{ 0.16f, 0.72f, 0.34f, 1 };
    constexpr cg2Engine::Vector4 kClearValueColor{ 0.91f, 0.93f, 0.90f, 1 };
    constexpr cg2Engine::Vector4 kClearRankColor{ 0.79f, 0.92f, 1.0f, 1.0f };
    constexpr cg2Engine::Vector2 kRankSize{ 144, 144 };
    constexpr cg2Engine::Vector2 kButtonTextureSize{ 512.0f, 64.0f };
    constexpr cg2Engine::Vector2 kTitleButtonLeftTop{ 0.0f, 256.0f };
    constexpr const char* kLabelTexture = "Resources/result/result_labels.png";
    constexpr const char* kClearStatsTexture = "Resources/result/clear_stats.png";
    constexpr std::array<double, 3> kRankTimeLimits{ 360.0, 540.0, 720.0 };

    std::string FormatClearTime(double time) {
        const auto seconds = static_cast<long long>(time);
        return std::format("{:02}:{:02}", seconds / 60, seconds % 60);
    }

    float SmoothReveal(float value) {
        value = std::clamp(value, 0.0f, 1.0f);
        return value * value * (3.0f - 2.0f * value);
    }
}

ClearScene::ClearScene(const ClearResult& result) : clearResult_(result) {}
ClearScene::~ClearScene() = default;

void ClearScene::CreateContent() {
    CreateClearSummary();

    // ポーズ画面と同じように、細い緑の印と薄い選択色を使う。
    ConfigureMenu({kButtonX,kButtonTopY,kButtonWidth,kButtonHeight,0.0f}, {Action::kTitle}, kDemoClearConfirmFrame);
    clearButtonBackground_ = CreateUiRect({ kButtonX, kButtonTopY },
        { kButtonWidth, kButtonHeight }, { 0.035f, 0.26f, 0.10f, 0.15f });
    clearButtonMarker_ = CreateUiRect({ kButtonX + 14, kButtonTopY + 12 }, { 3, 20 }, kClearAccentColor);
    CreateLabel(kTitleButtonLeftTop, kButtonTextureSize,
        { kButtonX, kButtonTopY + 7 }, { kButtonWidth, 30 }, kLabelTexture);
    // フェードは一番最後に描画して、画面全体を覆う
    fadeSprite_ = CreateUiRect({ 0,0 }, { cg2Engine::WinApp::kClientWidth, cg2Engine::WinApp::kClientHeight }, { 0,0,0,0 });
}

void ClearScene::CreateClearSummary() {
    const cg2Engine::Vector4 muted{ 0.56f, 0.62f, 0.57f, 1 };
    const cg2Engine::Vector4 divider{ 0.043f, 0.077f, 0.053f, 1 };
    const auto placeText = [this](const cg2Engine::Vector2& source, const cg2Engine::Vector2& sourceSize,
        const cg2Engine::Vector2& position, const cg2Engine::Vector2& size, const cg2Engine::Vector4& color) {
        cg2Engine::Sprite* label = CreateLabel(source, sourceSize, position, size, kClearStatsTexture);
        label->SetColor(color);
        label->Update();
        return label;
    };

    // 操作説明と同じ黒い背景に、緑の走査線と中央のカードを重ねる。
    clearBackground_ = CreateBackground({0,0,0,1});
    clearScan_ = std::make_unique<TransitionScanEffect>();
    clearScan_->Initialize(GetContext().spriteCommon, GetUiLightResource());
    // 一枚のパネルに細い仕切りを引き、戦績を一覧で読めるようにする。
    CreateUiRect(kSummaryCardPosition, kSummaryCardSize, divider);
    CreateUiRect(kSummaryInnerPosition, kSummaryInnerSize, kSummaryInnerColor);
    placeText({ 0, 0 }, kSummaryTitleTextureSize, kSummaryTitlePosition, kSummaryTitleSize, kClearAccentColor);
    CreateUiRect({ 250, 210 }, { 780, 1 }, divider);
    CreateUiRect({ 472, 232 }, { 1, 243 }, divider);
    placeText({ 480, 0 }, { 224, 64 }, { 297, 259 }, { 120, 34 }, muted);

    // ランクのS・A・B・Cは同じ大きさで収録している。
    const auto rank = std::find_if(kRankTimeLimits.begin(), kRankTimeLimits.end(), [this](double limit) {
        return clearResult_.clearSeconds < limit;
    });
    const float rankX = kSummaryRankTextureSize.x * static_cast<float>(rank - kRankTimeLimits.begin());
    clearRankValue_ = placeText({ rankX, kSummaryRankTextureY }, kSummaryRankTextureSize, kSummaryRankPosition, kRankSize, kClearRankColor);
    clearRankValue_->SetAnchorPoint({ 0.5f, 0.5f });

    // 数字を右揃えにして、タイムと回数を読み比べやすくする。
    constexpr char kGlyphs[] = "0123456789:%-";
    constexpr float kDigitWidth = 20.0f;
    constexpr float kDigitSpacing = 13.0f;
    constexpr float kValueRight = 1006.0f;
    const std::string accuracy = clearResult_.shotsFired == 0 ? "--" :
        std::to_string(std::lround(100.0 * static_cast<double>(clearResult_.shotsHit) /
            static_cast<double>(clearResult_.shotsFired))) + "%";
    const std::array<std::string, kClearStatCount> values{ FormatClearTime(clearResult_.clearSeconds),
        FormatClearTime(clearResult_.bossSeconds), std::to_string(clearResult_.enemiesDefeated),
        accuracy, std::to_string(clearResult_.damageTakenCount) };
    for (size_t row = 0; row < values.size(); ++row) {
        const float y = kFirstStatY + kStatRowHeight * static_cast<float>(row);
        if (row > 0) { CreateUiRect({ 504, y - 8 }, { 502, 1 }, divider); }
        placeText({ 0, 104.0f + kStatLabelTextureSize.y * static_cast<float>(row) }, kStatLabelTextureSize,
            { 504, y + 3 }, kStatLabelSize, muted);
        auto& rowSprites = clearStatValues_[row];
        if (row == values.size() - 1 && clearResult_.damageTakenCount == 0) {
            rowSprites.push_back(placeText({ 0, 344 }, kStatLabelTextureSize,
                { kValueRight - kStatLabelSize.x, y + 3 }, kStatLabelSize, kClearValueColor));
            continue;
        }
        // 文字画像の余白を少し重ね、数字の間隔を詰める。
        float x = kValueRight - kDigitWidth - kDigitSpacing * static_cast<float>(values[row].size() - 1);
        for (char digit : values[row]) {
            const auto glyph = std::find(std::begin(kGlyphs), std::end(kGlyphs), digit);
            rowSprites.push_back(placeText({ kStatDigitTextureSize.x * static_cast<float>(glyph - std::begin(kGlyphs)), kStatDigitTextureY },
                kStatDigitTextureSize, { x, y }, { kDigitWidth, 36 }, kClearValueColor));
            x += kDigitSpacing;
        }
    }
}

void ClearScene::UpdateClearSummary() {
    // 同じ行の数字と記号を一緒にフェードインさせる。
    for (size_t row = 0; row < clearStatValues_.size(); ++row) {
        const std::int32_t start = kFirstStatFrame + static_cast<std::int32_t>(row) * kStatIntervalFrames;
        cg2Engine::Vector4 color = kClearValueColor;
        color.w = SmoothReveal(static_cast<float>(GetFrame() - start) / kStatFadeFrames);
        for (auto* value : clearStatValues_[row]) { value->SetColor(color); }
    }

    // 全行の表示が終わってから、中央を軸にランク文字を出す。
    constexpr std::int32_t kRankFrame = kFirstStatFrame + (static_cast<std::int32_t>(kClearStatCount) - 1) * kStatIntervalFrames
        + kStatFadeFrames + kRankPauseFrames;
    cg2Engine::Vector4 rankColor = kClearRankColor;
    rankColor.w = SmoothReveal(static_cast<float>(GetFrame() - kRankFrame) / kRankFadeFrames);
    clearRankValue_->SetColor(rankColor);
    const float scale = 0.88f + 0.12f * rankColor.w;
    clearRankValue_->SetSize({ kRankSize.x * scale, kRankSize.y * scale });
    clearRankValue_->Update();
}

void ClearScene::UpdateContent() {
    // 入力を受け付ける前に、数値とランクの公開状態を確定する。
    UpdateClearSummary();
}

bool ClearScene::IsMenuReady() const { return clearRankValue_->GetColor().w >= 1.0f; }

void ClearScene::UpdateMenuVisuals(bool menuReady, std::int32_t hovered) {
    // 操作説明と同じ速度と濃さで、背景の走査線を動かす。
    clearScan_->Update(static_cast<float>(GetFrame()), 1.0f);
    // ボタンと画面全体の暗転を更新する。
    const bool highlight = IsDemoMode() ? IsLeaving() : menuReady && hovered == 0;
    clearButtonBackground_->SetColor({ 0.035f, 0.26f, 0.10f, highlight ? kClearSelectedOpacity : kClearIdleOpacity });
    cg2Engine::Vector4 markerColor = kClearAccentColor;
    markerColor.w = highlight ? 1.0f : kClearIdleMarkerOpacity;
    clearButtonMarker_->SetColor(markerColor);
    const float fade = IsLeaving() ? SmoothReveal(static_cast<float>(GetTransitionTimer()) / kFadeDuration) : 0.0f;
    fadeSprite_->SetColor({ 0, 0, 0, fade });
    fadeSprite_->Update();
}

void ClearScene::DrawBackground() {
    GetContext().spriteCommon->CommonDrawSetting();
    clearBackground_->Draw();
    clearScan_->Draw();
}

void ClearScene::FinalizeContent() {
    // 所有する演出と、共通側が持つスプライトへの参照を解除する。
    for (auto& row : clearStatValues_) { row.clear(); }
    clearScan_.reset();
    clearRankValue_ = clearBackground_ = clearButtonBackground_ = clearButtonMarker_ = fadeSprite_ = nullptr;
}
