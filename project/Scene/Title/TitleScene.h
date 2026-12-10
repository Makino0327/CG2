#pragma once
#include <cstdint>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <array>
#include <memory>
#include <random>
#include <vector>
#include <wrl.h>
#include <d3d12.h>
#include "../BaseScene.h"
#include "../../Engine/Math/Math.h"
#include "../LevelLoader.h"
#include "../TransitionScanEffect.h"
#include "../../Engine/Utils/ObjectPool.h"
#include "../../Engine/Animation/Animation.h"
#include "../../Game/Player/ShotgunPump.h"

namespace cg2Engine {
class Object3d;
class Sprite;
class ParticleSystem;
} // cg2Engine 名前空間の終わり
class Enemy;
class PlayerBullet;
class GamePlayScene;

class TitleScene : public cg2Engine::BaseScene {
public:
    // 描画クラスの解放は、型の定義を読み込んだcpp側で行う
    TitleScene();
    ~TitleScene() override;
    void Initialize() override;
    // 本編を先に準備し、Space入力後の演出から読み込み処理をなくす。
    void BeginInitialize() override;
    bool ContinueInitialize() override;
    // 準備が早く終わっても、画面が割れる演出の完了を待つ。
    bool CanLeaveScene() const override;
    float GetTransitionFrame() const override;
    void Update() override;
    void Draw() override;
    void DrawShadow() override; // タイトルの背景モデルにも同じ影を付ける。
    void DrawBloom() override;
    // タイトル文字とメニューを、背景の波動より後に描画する
    void DrawOverlay() override;
    void Finalize() override;

private:
    // 登場・メニュー操作・本編への遷移を、それぞれの状態が担当する。
    class State;
    class AppearingState;
    class MenuState;
    class StartingState;
    template<class T> static const State& GetState();
    void ChangeState(const State& state);
    bool IsStarting() const;
    const State* state_ = nullptr;
    // 初期化済みの本編を、ゲーム開始が選ばれるまで保持する。
    std::unique_ptr<GamePlayScene> preparedGamePlay_;
    void InitializeTitle();

    // 発射間隔と散らばり方で、2種類の銃を表現する
    enum class DemoWeapon { kAssaultRifle, kShotgun };

    std::unique_ptr<cg2Engine::Object3d> CreateObject(const char* model, const cg2Engine::Vector3& position,
        const cg2Engine::Vector3& scale, const cg2Engine::Vector4& color);
    cg2Engine::Sprite* CreateUiRect(const cg2Engine::Vector2& position, const cg2Engine::Vector2& size, const cg2Engine::Vector4& color);
    // ロゴや霧の画像も、矩形と同じ所有配列で管理する
    cg2Engine::Sprite* CreateUiTexture(const char* path, const cg2Engine::Vector2& position, const cg2Engine::Vector2& size);
    cg2Engine::Sprite* CreateUiLabel(std::int32_t row, const cg2Engine::Vector2& position, const cg2Engine::Vector2& size);
    void CreateMenu();
    // 通常表示と画面破壊用の保存で、同じUIを描く
    void DrawTitleUi();
    void UpdateMenu();
    // ロゴの登場、文字の選択、霧の移動と電圧低下による明滅を更新する
    void UpdateMenuAnimation();
    void UpdateDemo();
    // 本編と同じEnemyクラスを画面外周に出現させる
    void SpawnEnemy(float radius);
    // 本編のPlayerと同じ発射処理(弾速・散弾・発射炎)で撃つ
    void FireWeapon(const cg2Engine::Vector3& direction);
    void FireBullet(const cg2Engine::Vector3& direction, float spreadAngle);
    void FireShotgun(const cg2Engine::Vector3& direction);
    // 描画と同じ骨の変形を使い、銃口の少し先の位置を取得する。
    cg2Engine::Vector3 GetMuzzlePosition() const;
    void EmitMuzzleFlash(const cg2Engine::Vector3& firePosition, const cg2Engine::Vector3& direction, bool isShotgun);
    void StartShockwave(const cg2Engine::Vector3& firePosition);
    // 本編のCheckCollisionsと同じ命中処理
    void CheckBulletHits();
    void ResolveEnemyOverlap();

    bool initialized_ = false;
    // 開放時と同じ緑の演出を、割れた瞬間から暗転中まで出し続ける。
    TransitionScanEffect transitionScan_;
    std::int32_t transitionFrame_ = 0;
    std::int32_t selectedButton_ = 0;
    std::int32_t frame_ = 0;
    std::int32_t spawnTimer_ = 0;
    std::int32_t fireTimer_ = 0;
    std::int32_t muzzleLightFrames_ = 0; // タイトルの発射光も本編と同じ時間で減衰させる。
    std::int32_t assaultContinuousShotCount_ = 0;
    std::int32_t weaponTimer_ = 0;
    float playerYaw_ = 0.0f;
    // 共有モデルのテクスチャを、本編へ移る前に元へ戻すため保存する
    uint32_t originalCubeTextureIndex_ = 0;
    DemoWeapon weapon_ = DemoWeapon::kAssaultRifle;
    std::mt19937 randomEngine_{ std::random_device{}() };

    // プレイヤーは位置固定の描画専用。ダメージ処理を持たないため絶対に死亡しない
    std::unique_ptr<cg2Engine::Object3d> playerObject_;
    // 本編と同じライフル・ショットガンを右手に持たせ、武器ごとの構えと反動を再生する。
    void SetDemoWeaponPose(bool blend);
    void UpdateHeldWeapons();
    void DrawPlayerAndWeapon();
    std::unique_ptr<cg2Engine::Object3d> heldRifle_;
    std::unique_ptr<cg2Engine::Object3d> heldShotgun_;
    std::unique_ptr<cg2Engine::Object3d> heldShotgunPump_;
    int32_t rightWristJoint_ = -1;
    cg2Engine::Animation rifleAim_;
    cg2Engine::Animation rifleShoot_;
    cg2Engine::Animation shotgunAim_;
    cg2Engine::Animation shotgunShoot_;
    shotgunPump::Playback shotgunPump_;
    // 銃口の発射位置を示す赤い印。Mキーで表示を切り替える。
    std::unique_ptr<cg2Engine::Object3d> muzzleMarker_;
    bool showMuzzleMarker_ = true;
    std::vector<std::unique_ptr<cg2Engine::Object3d>> scenery_;
    // 本編と同じ敵・弾クラスを使い、撃破演出や血しぶきも共通にする
    std::vector<std::unique_ptr<Enemy>> enemies_;
    // タイトルの自動射撃でも、本編と同じ弾を破棄せず再利用する。
    cg2Engine::ObjectPool<PlayerBullet> bulletPool_;
    std::vector<cg2Engine::ObjectPool<PlayerBullet>::Handle> bullets_;
    std::shared_ptr<cg2Engine::ObjectPool<cg2Engine::Object3d>> fragmentPool_; // 敵同士で破片の描画枠を共有する。
    // 破片が床で跳ねて止まるよう、タイトル床の当たり判定を用意する
    std::vector<LevelColliderData> floorColliders_;
    // 本編と同じ構成のパーティクル(弾の軌跡・発射炎 / 血しぶき)
    std::unique_ptr<cg2Engine::ParticleSystem> particleSystem_;
    std::unique_ptr<cg2Engine::ParticleSystem> bloodParticleSystem_;

    // 枠と文字は通常のSpriteで描き、Releaseビルドでもメニューを表示する
    std::vector<std::unique_ptr<cg2Engine::Sprite>> uiSprites_;
    // 透明な入力範囲と文字の表示を分離し、枠のないメニューにする
    std::array<cg2Engine::Sprite*, 3> buttonHitAreas_{};
    std::array<cg2Engine::Sprite*, 3> buttonLabels_{};
    std::array<cg2Engine::Sprite*, 3> buttonIndicators_{};
    std::array<cg2Engine::Sprite*, 3> buttonUnderlines_{};
    std::array<float, 3> buttonSelection_{};
    std::array<cg2Engine::Sprite*, 2> titleMist_{};
    cg2Engine::Sprite* titleLogo_ = nullptr;
    cg2Engine::Sprite* titleShade_ = nullptr;
    // 背景・発光・文字の上を黒で覆い、準備完了後に画面全体を明るくする。
    std::unique_ptr<cg2Engine::Sprite> titleFade_;
    // 元の位置と色を保存し、毎フレームの移動や透明度を累積させない
    struct MenuVisual {
        cg2Engine::Sprite* sprite = nullptr;
        cg2Engine::Vector2 position{};
        cg2Engine::Vector4 color{};
        float delay = 0.0f;
    };
    std::vector<MenuVisual> menuVisuals_;
    Microsoft::WRL::ComPtr<ID3D12Resource> directionalLightResource_;
};
