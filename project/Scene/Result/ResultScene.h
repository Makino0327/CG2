#pragma once
#include <cstdint>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <memory>
#include <vector>
#include <initializer_list>
#include <wrl.h>
#include <d3d12.h>
#include "../BaseScene.h"
#include "../../Engine/Math/Math.h"

namespace cg2Engine {
class Sprite;
} // cg2Engine 名前空間の終わり

// ボス撃破時点で確定し、クリア画面へ値で渡す戦績。
struct ClearResult {
    double clearSeconds = 0.0;
    double bossSeconds = 0.0;
    std::int32_t enemiesDefeated = 0;
    std::int32_t damageTakenCount = 0;
    size_t shotsFired = 0;
    size_t shotsHit = 0;
};

// 操作と遷移を共通化し、画面固有の振る舞いを派生クラスへ任せる。
class ResultScene : public cg2Engine::BaseScene {
public:
    // 画面固有の演出が終わるまでは、表示待ちの状態から始める。
    ResultScene();
    ~ResultScene() override;
    void Initialize() override final;
    void Update() override final;
    void Draw() override final;
    void Finalize() override final;
    // デモの周回通知も、表示内容によらず同じ入口で扱う。
    void SetDemoMode(bool enabled) { demoMode_ = enabled; }
    bool IsDemoRestartReady() const { return demoRestartReady_; }

protected:
    enum class Action { kTitle, kRestart };
    // 配置の違いは振る舞いではないため、設定データとして受け取る。
    struct MenuLayout { float x; float y; float width; float height; float spacing; };
    void ConfigureMenu(const MenuLayout& layout, const std::initializer_list<Action>& actions, std::int32_t demoConfirmFrame);
    cg2Engine::Sprite* CreateUiRect(const cg2Engine::Vector2& position, const cg2Engine::Vector2& size, const cg2Engine::Vector4& color);
    cg2Engine::Sprite* CreateLabel(const cg2Engine::Vector2& textureLeftTop, const cg2Engine::Vector2& textureSize,
        const cg2Engine::Vector2& position, const cg2Engine::Vector2& size, const char* texture);
    cg2Engine::Sprite* CreateBackground(const cg2Engine::Vector4& color);
    void UpdateSprites();
    ID3D12Resource* GetUiLightResource() const { return directionalLightResource_.Get(); }
    std::int32_t GetFrame() const { return frame_; }
    std::int32_t GetTransitionTimer() const { return transitionTimer_; }
    std::int32_t GetSelectedButton() const { return selectedButton_; }
    size_t GetButtonCount() const { return buttonActions_.size(); }
    Action GetButtonAction(size_t index) const { return buttonActions_.at(index); }
    bool IsLeaving() const;
    bool IsDemoMode() const { return demoMode_; }
    // 各画面で成立する処理だけを要求し、内部データは公開しない。
    virtual void CreateContent() = 0;
    virtual void UpdateContent() = 0;
    virtual bool IsMenuReady() const = 0;
    virtual void UpdateMenuVisuals(bool menuReady, std::int32_t hovered) = 0;
    virtual void DrawBackground() = 0;
    virtual void FinalizeContent() = 0;

private:
    class State;
    class PresentingState;
    class MenuState;
    class LeavingState;
    class FinishedState;
    template<class T> static const State& GetState();
    void ChangeState(const State& state);
    const State* state_ = nullptr;
    void UpdateMenu();
    bool initialized_ = false;
    bool demoMode_ = false;
    bool demoRestartReady_ = false;
    std::int32_t frame_ = 0;
    std::int32_t transitionTimer_ = 0;
    std::int32_t selectedButton_ = 0;
    std::int32_t demoConfirmFrame_ = 180;
    MenuLayout menuLayout_{};
    std::vector<std::unique_ptr<cg2Engine::Sprite>> uiSprites_;
    std::vector<Action> buttonActions_;
    cg2Engine::Sprite* background_ = nullptr;
    Microsoft::WRL::ComPtr<ID3D12Resource> directionalLightResource_;
};
