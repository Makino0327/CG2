#pragma once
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
#include "../../engine/math/Math.h"
#include "../LevelLoader.h"
#include "../TransitionScanEffect.h"
#include "../../engine/utils/ObjectPool.h"
#include "../../engine/animation/Animation.h"
#include "../../game/player/ShotgunPump.h"

namespace CG2Engine {
class Object3d;
class Sprite;
class ParticleSystem;
} // CG2Engine 名前空間の終わり
class Enemy;
class PlayerBullet;
class GamePlayScene;

class TitleScene : public CG2Engine::BaseScene {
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
    enum class DemoWeapon { AssaultRifle, Shotgun };

    std::unique_ptr<CG2Engine::Object3d> CreateObject(const char* model, const CG2Engine::Vector3& position,
        const CG2Engine::Vector3& scale, const CG2Engine::Vector4& color);
    CG2Engine::Sprite* CreateUiRect(const CG2Engine::Vector2& position, const CG2Engine::Vector2& size, const CG2Engine::Vector4& color);
    // ロゴや霧の画像も、矩形と同じ所有配列で管理する
    CG2Engine::Sprite* CreateUiTexture(const char* path, const CG2Engine::Vector2& position, const CG2Engine::Vector2& size);
    CG2Engine::Sprite* CreateUiLabel(int row, const CG2Engine::Vector2& position, const CG2Engine::Vector2& size);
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
    void FireWeapon(const CG2Engine::Vector3& direction);
    void FireBullet(const CG2Engine::Vector3& direction, float spreadAngle);
    void FireShotgun(const CG2Engine::Vector3& direction);
    // 描画と同じ骨の変形を使い、銃口の少し先の位置を取得する。
    CG2Engine::Vector3 GetMuzzlePosition() const;
    void EmitMuzzleFlash(const CG2Engine::Vector3& firePosition, const CG2Engine::Vector3& direction, bool isShotgun);
    void StartShockwave(const CG2Engine::Vector3& firePosition);
    // 本編のCheckCollisionsと同じ命中処理
    void CheckBulletHits();
    void ResolveEnemyOverlap();

    bool initialized_ = false;
    // 開放時と同じ緑の演出を、割れた瞬間から暗転中まで出し続ける。
    TransitionScanEffect transitionScan_;
    int transitionFrame_ = 0;
    int selectedButton_ = 0;
    int frame_ = 0;
    int spawnTimer_ = 0;
    int fireTimer_ = 0;
    int muzzleLightFrames_ = 0; // タイトルの発射光も本編と同じ時間で減衰させる。
    int assaultContinuousShotCount_ = 0;
    int weaponTimer_ = 0;
    float playerYaw_ = 0.0f;
    // 共有モデルのテクスチャを、本編へ移る前に元へ戻すため保存する
    uint32_t originalCubeTextureIndex_ = 0;
    DemoWeapon weapon_ = DemoWeapon::AssaultRifle;
    std::mt19937 randomEngine_{ std::random_device{}() };

    // プレイヤーは位置固定の描画専用。ダメージ処理を持たないため絶対に死亡しない
    std::unique_ptr<CG2Engine::Object3d> playerObject_;
    // 本編と同じライフル・ショットガンを右手に持たせ、武器ごとの構えと反動を再生する。
    void SetDemoWeaponPose(bool blend);
    void UpdateHeldWeapons();
    void DrawPlayerAndWeapon();
    std::unique_ptr<CG2Engine::Object3d> heldRifle_;
    std::unique_ptr<CG2Engine::Object3d> heldShotgun_;
    std::unique_ptr<CG2Engine::Object3d> heldShotgunPump_;
    int32_t rightWristJoint_ = -1;
    CG2Engine::Animation rifleAim_;
    CG2Engine::Animation rifleShoot_;
    CG2Engine::Animation shotgunAim_;
    CG2Engine::Animation shotgunShoot_;
    ShotgunPump::Playback shotgunPump_;
    // 銃口の発射位置を示す赤い印。Mキーで表示を切り替える。
    std::unique_ptr<CG2Engine::Object3d> muzzleMarker_;
    bool showMuzzleMarker_ = true;
    std::vector<std::unique_ptr<CG2Engine::Object3d>> scenery_;
    // 本編と同じ敵・弾クラスを使い、撃破演出や血しぶきも共通にする
    std::vector<std::unique_ptr<Enemy>> enemies_;
    // タイトルの自動射撃でも、本編と同じ弾を破棄せず再利用する。
    CG2Engine::ObjectPool<PlayerBullet> bulletPool_;
    std::vector<CG2Engine::ObjectPool<PlayerBullet>::Handle> bullets_;
    std::shared_ptr<CG2Engine::ObjectPool<CG2Engine::Object3d>> fragmentPool_; // 敵同士で破片の描画枠を共有する。
    // 破片が床で跳ねて止まるよう、タイトル床の当たり判定を用意する
    std::vector<LevelColliderData> floorColliders_;
    // 本編と同じ構成のパーティクル(弾の軌跡・発射炎 / 血しぶき)
    std::unique_ptr<CG2Engine::ParticleSystem> particleSystem_;
    std::unique_ptr<CG2Engine::ParticleSystem> bloodParticleSystem_;

    // 枠と文字は通常のSpriteで描き、Releaseビルドでもメニューを表示する
    std::vector<std::unique_ptr<CG2Engine::Sprite>> uiSprites_;
    // 透明な入力範囲と文字の表示を分離し、枠のないメニューにする
    std::array<CG2Engine::Sprite*, 3> buttonHitAreas_{};
    std::array<CG2Engine::Sprite*, 3> buttonLabels_{};
    std::array<CG2Engine::Sprite*, 3> buttonIndicators_{};
    std::array<CG2Engine::Sprite*, 3> buttonUnderlines_{};
    std::array<float, 3> buttonSelection_{};
    std::array<CG2Engine::Sprite*, 2> titleMist_{};
    CG2Engine::Sprite* titleLogo_ = nullptr;
    CG2Engine::Sprite* titleShade_ = nullptr;
    // 背景・発光・文字の上を黒で覆い、準備完了後に画面全体を明るくする。
    std::unique_ptr<CG2Engine::Sprite> titleFade_;
    // 元の位置と色を保存し、毎フレームの移動や透明度を累積させない
    struct MenuVisual {
        CG2Engine::Sprite* sprite = nullptr;
        CG2Engine::Vector2 position{};
        CG2Engine::Vector4 color{};
        float delay = 0.0f;
    };
    std::vector<MenuVisual> menuVisuals_;
    Microsoft::WRL::ComPtr<ID3D12Resource> directionalLightResource_;
};
