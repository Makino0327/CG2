// BaseScene.h
#pragma once
#include "SceneContext.h"

namespace cg2Engine {

class SceneManager;

class BaseScene {
public:
    virtual ~BaseScene() = default;

    virtual void Initialize() = 0;
    // 通常のシーンは一度で準備し、重いシーンだけフレーム分割へ差し替える。
    virtual void BeginInitialize() { Initialize(); }
    virtual bool ContinueInitialize() { return true; }
    virtual bool CanLeaveScene() const { return true; }
    // 死亡場面など、次のシーンの準備中も映像を途切れさせたくない場合に使う。
    virtual bool KeepDrawingWhileLoading() const { return false; }
    virtual float GetTransitionFrame() const { return 0.0f; }
    virtual void OnActivated(float) {}
    virtual void Finalize() = 0;
    virtual void Update() = 0;
    virtual void Draw() = 0;
    // 影を落とす3Dモデルだけを描く。UIや発光エフェクトは含めない。
    virtual void DrawShadow() {}
    // 個別指定された光だけをBloom用画像へ描く。必要なシーンだけ実装する。
    virtual void DrawBloom() {}

    // ポストエフェクトの影響を受けないUIを最後に重ねる。必要なシーンだけ実装する
    virtual void DrawOverlay() {}
    // メニュー表示中は、共通の画面エフェクトの時間も止める。
    virtual bool IsPaused() const { return false; }
    // 展示や確認用のシーンに、共通のデモ表示を重ねる。
    virtual bool IsDemo() const { return false; }

    // ★ ImGui用の仮想関数を追加（必要ないシーンは空でOK）
    virtual void DrawImGui() {}

    virtual void SetSceneManager(SceneManager* sceneManager) {
        sceneManager_ = sceneManager;
    }

    // ★ 共通のコンテキストを受け取る関数を基底クラスに用意
    virtual void SetContext(const SceneContext& context) {
        context_ = context;
    }

protected:
    // 派生シーンには読み取り用の関数だけを公開し、メンバ変数自体は書き換えさせない
    SceneManager* GetSceneManager() const { return sceneManager_; }
    const SceneContext& GetContext() const { return context_; }

private:
    SceneManager* sceneManager_ = nullptr;
    SceneContext context_;
};

} // cg2Engine 名前空間の終わり
