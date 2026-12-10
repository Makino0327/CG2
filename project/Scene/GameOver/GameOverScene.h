#pragma once
#include <cstdint>
#include "../Result/ResultScene.h"
#include <array>
class GameOverEffect;

// 死亡背景と再挑戦メニューの演出を担当するリザルト画面。
class GameOverScene final : public ResultScene {
public:
    GameOverScene();
    ~GameOverScene() override;
private:
    // リザルトの共通操作から、ゲームオーバー専用の処理へ切り替える。
    void CreateContent() override;
    void UpdateContent() override;
    bool IsMenuReady() const override;
    void UpdateMenuVisuals(bool menuReady, std::int32_t hovered) override;
    void DrawBackground() override;
    void FinalizeContent() override;
    void UpdateGameOverVisuals();
    bool usesDeathBackground_ = false;
    std::unique_ptr<GameOverEffect> gameOverEffect_;
    cg2Engine::Sprite* gameOverBackground_ = nullptr;
    cg2Engine::Sprite* gameOverHeadline_ = nullptr;
    cg2Engine::Sprite* fadeSprite_ = nullptr;
    std::vector<cg2Engine::Sprite*> buttonLabels_;
    std::vector<cg2Engine::Sprite*> gameOverUnderlines_;
    std::vector<cg2Engine::Sprite*> gameOverIndicators_;
    std::vector<float> gameOverSelection_;
    // ボタンの赤いにじみを二重のリングに分け、各リングを等間隔に配置する。
    static constexpr size_t kGlowsPerRing = 8;
    static constexpr size_t kGlowRingCount = 2;
    std::vector<std::array<cg2Engine::Sprite*,kGlowsPerRing * kGlowRingCount>> gameOverButtonGlows_;
};
