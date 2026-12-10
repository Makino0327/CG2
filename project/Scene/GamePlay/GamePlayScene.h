#pragma once
#include <cstdint>
#define NOMINMAX
#include <vector>
#include <string>
#include <memory>
#include <wrl.h>
#include <d3d12.h>
#include <array>
#include <chrono>
#include <future>
#include <optional>
#include <unordered_map>

#include "../../Engine/Math/Math.h"
#include "../BaseScene.h"
#include "../../Engine/Graphics3D/Skybox/Skybox.h"
#include "../../Engine/Graphics3D/Skybox/SkyboxCommon.h"
#include "../../Engine/Animation/Animation.h"
#include "../../Engine/Graphics3D/Object3d/Line3DCommon.h"
#include "../../Engine/Graphics3D/Object3d/DebugLine3D.h"
#include "../../Engine/Graphics3D/Object3d/DebugSkeletonRenderer.h"
#include "../../Game/Camera/DebugCamera.h"
#include "../../Game/Player/Player.h"
#include "../../Game/Boss/Boss.h"
#include "../../Game/Camera/FollowCamera.h"
#include "../../Game/Enemy/Enemy.h"
#include "../../Game/Map/MapChipField.h"
#include "../../Engine/Utils/LevelHotReload.h"

#include "../../Game/Minimap/Minimap.h"
#include "../../Game/Generator/GeneratorActivation.h"
#include "../../Game/Generator/GeneratorDoorLink.h"
#include "../../Game/Tutorial/TutorialFlow.h"
#include "PauseState.h"
#include "../TransitionScanEffect.h"
#include "../FrameLoadQueue.h"
#include "../GameOver/GameOverScene.h"

#include "../LevelLoader.h"

namespace cg2Engine {
class Sprite;
class Object3d;
class ParticleSystem;
class Skybox;
class SkyboxCommon;
} // cg2Engine 名前空間の終わり

//==================================================
// GamePlayScene
//==================================================
class GamePlayScene : public cg2Engine::BaseScene {
public:
    // 本編の進行状態を保持し、準備完了後に最初の状態へ切り替える。
    GamePlayScene();
    void Initialize() override;
    void BeginInitialize() override;
    bool ContinueInitialize() override;
    void OnActivated(float transitionFrame) override;
    void Update() override;
    void Draw() override;
    void DrawShadow() override; // 人や壁の形を、影用の深度画像へ描く。
    void DrawBloom() override;
    void DrawOverlay() override;
    bool IsPaused() const override { return briefingBeforeMission_ || pause_.IsPaused(); }
    bool IsDemo() const override { return demoMode_ != DemoMode::kOff; }
    // 展示を終了するときは読み込み画面へ切り替え、次のタイトルの描画設定を混ぜない。
    bool KeepDrawingWhileLoading() const override { return !IsDemo() && player_ && player_->IsDead(); }
    // 確認用の起動では、開始演出の後に死亡から遷移までを自動再生する。
    void EnableDeathPreview() { deathPreviewFrames_ = 60; }
    // プレイ会用に、移動・敵の攻撃・ゲームオーバーを自動で繰り返す。
    void EnableGameOverDemo() { demoMode_ = DemoMode::kGameOver; }
    // クリアの展示は、ボス部屋から始めて撃破とリザルトを繰り返す。
    void EnableClearDemo() { demoMode_ = DemoMode::kClear; EnableBossPreview(); }
    // タイトルのフェードから、緑の演出の動きを途切れず引き継ぐ。
    void SetIntroScanFrameOffset(float frame) { introScanFrameOffset_ = frame; }
    // 準備済みの本編を、チュートリアル用のステージと案内に切り替える。
    void EnableTutorial();
    // 突進や補給箱を確認するときは、ボス部屋から直接開始できる。
    void EnableBossPreview() { levelFilePath_ = "Resources/level/bossStage.json"; }
    void Finalize() override;
    void DrawImGui() override;

private:
    // 場面の進行を表す識別子。実行は対応する状態クラスの仮想関数へ渡す。
    enum class Flow { kBriefing, kIntro, kPlaying, kPaused, kDeath, kTutorialDeath, kBossDefeat, kClear, kDemoResult };
    class FlowState;
    class InteractiveFlow;
    class BriefingFlow;
    class IntroFlow;
    class PlayingFlow;
    class PausedFlow;
    class DeathFlow;
    class TutorialDeathFlow;
    class BossDefeatFlow;
    class ClearFlow;
    class DemoResultFlow;
    static const FlowState& GetFlowState(Flow flow);
    void ChangeFlow(Flow flow);
    void BeginMissionFlow();
    void BeginDemoResultFlow();
    void BeginPlayerDeath(bool updateImmediately);
    void UpdatePlaying();
    const FlowState* flowState_ = nullptr;
    const InteractiveFlow* resumeFlow_ = nullptr; // ポーズ前の進行状態へ戻すために保持する。

    // 読み込み中のデータと仕事は本編自身が所有し、完成まで表示しない。
    struct PreparedLevel {
        LevelData level;
        std::vector<LevelObjectData> objects;
    };
    static PreparedLevel ReadInitialLevel(const std::string& path);
    cg2Engine::FrameLoadQueue loadQueue_;
    std::future<PreparedLevel> levelFuture_;
    PreparedLevel preparedLevel_;
    std::vector<MinimapObjectData> loadingMinimapObjects_;
    bool initializing_ = false;
    void ResetMapObjects();
    void CreateMapObject(const LevelObjectData& object, std::vector<MinimapObjectData>& markers);
    void QueueInitialLevelObjects();
    // 画面の暗転と緑の選択表示を使うポーズメニュー。
    void InitializePauseUi();
    bool UpdatePauseMenu(float seconds);
    void UpdatePauseVisuals();
    // 作戦前とポーズ中で同じガイドを使い、ボタンの文言と戻り先だけを切り替える。
    void BeginControlsBriefing();
    bool UpdateControlsBriefing(bool beforeMission);
    void DrawControlsBriefing(bool beforeMission);
    PauseState pause_;
    std::int32_t pauseSelection_ = 0;
    std::array<float, 3> pauseSelectionAmounts_{};
    std::unique_ptr<cg2Engine::Sprite> pauseDim_;
    std::unique_ptr<cg2Engine::Sprite> pauseShade_;
    std::unique_ptr<cg2Engine::Sprite> pausePanel_;
    std::unique_ptr<cg2Engine::Sprite> pauseBlackout_;
    std::array<std::unique_ptr<cg2Engine::Sprite>, 4> pauseLabels_;
    std::array<std::unique_ptr<cg2Engine::Sprite>, 3> pauseRows_;
    std::array<std::unique_ptr<cg2Engine::Sprite>, 3> pauseMarkers_;
    enum class BriefingTransition { kOpening, kOpen, kClosing };
    // 操作ガイドも、開く・入力待ち・閉じる状態へ分ける。
    class BriefingState;
    class BriefingOpeningState;
    class BriefingOpenState;
    class BriefingClosingState;
    static const BriefingState& GetBriefingState(BriefingTransition transition);
    void ChangeBriefingState(BriefingTransition transition);
    BriefingTransition GetBriefingTransition() const;
    bool UpdateBriefingConfirm(bool beforeMission);
    const BriefingState* briefingState_ = &GetBriefingState(BriefingTransition::kOpening);
    std::int32_t briefingTransitionFrame_ = 0;
    bool briefingBeforeMission_ = false;
    bool briefingInputReady_ = false; // ガイドを開いた入力を、次の画面の決定に使わない。
    std::unique_ptr<cg2Engine::Sprite> briefingDim_;
    std::unique_ptr<cg2Engine::Sprite> briefingPanel_;
    std::unique_ptr<cg2Engine::Sprite> briefingButton_;
    std::unique_ptr<cg2Engine::Sprite> briefingLine_;

    // 開始時に上下へ開くシャッターの位置を進め、HUDより手前に描く
    void UpdateIntroTransition();
    void DrawIntroTransition();
    // クリア時は、開始演出と同じ上下のシャッターを閉じる。
    void UpdateClearTransition();
    void UpdateShutterFrame(std::int32_t frame);
    void DrawShutter();
    // 最後のボスを映し、黒帯と爆発を出してからクリア画面へ進む。
    void UpdateBossDefeatSequence();
    void EmitBossDeathBurst(const Boss& boss);
    void UpdateWorldRenderOnly();
    // 接写から通常の追従位置までカメラを引き、作戦開始の文字を表示する。
    void UpdateMissionStart();
    // 倒れる動作、視界のぼかし、背景保存を順番に進める。
    void UpdateDeathSequence();
    void PrepareDemoRound();
    cg2Engine::Vector3 UpdateDemoMovement();
    void UpdateClearDemoPlayer();
    void ShowDemoResult(std::unique_ptr<ResultScene> result);
    void RestartDemoRound();

    // 衝撃波やラベルの表示位置を、ワールド座標から画面のUVへ変換する。
    static bool TryConvertWorldToScreenUV(const cg2Engine::Vector3& worldPosition,
        const cg2Engine::Matrix4x4& viewProjectionMatrix, cg2Engine::Vector2& outUV);

    // 通常プレイ中のボス、ミニマップ、画面効果をそれぞれ更新する。
    void UpdateBosses();
    void UpdateMinimap();
    void UpdatePlayerScreenEffects();

    // プレイヤー、敵、弾の当たり判定をまとめて処理する
    void CheckCollisions();
    // 画面外の古い死体を片付け、血だまりをステージに残す。
    void UpdateEnemyCorpses();
    // 撃破された通常敵から弾薬を出し、接近したプレイヤーに渡す。
    void UpdateAmmoDrops();
    // 敵と木箱の両方から、同じ拾える弾薬を出す。
    void SpawnAmmoDrop(const cg2Engine::Vector3& groundPosition, size_t styleIndex);
    // 木箱の耐久を減らし、壊れたときだけ2種類の弾薬を出す。
    void DamageAmmoCrate(size_t index, std::int32_t damage);
    // 一番近い弾薬に種類を示すラベルを重ねる。
    void DrawAmmoDropLabel();
    // ダメージが成立したときだけ、カメラ揺れと画面ノイズを発生させる。
    void ApplyPlayerDamage(const cg2Engine::Vector3& attackerPosition, float shakePower = 0.30f, std::int32_t shakeFrames = 10);

    // グレネード爆発範囲に入った敵を即死させる
    void CheckGrenadeExplosions();
    // 弾の発射位置に画面歪みを出す
    void StartBulletShockwaves();
    // 敵同士の重なりを解消する
    void ResolveEnemyOverlap();

    // ナイフモード中の左クリックで、斬撃の演出と当たり判定を処理する。
    void UpdateMeleeAttack();
    // ナイフで切ったような斬撃エフェクトを出す
    void EmitMeleeSlashEffect(const cg2Engine::Vector3& position);
    // マップCSVとレベルデータから床と壁のオブジェクトを作る
    void CreateMapObjects(const std::vector<LevelObjectData>& allObjects);
    // レベルデータから敵を生成する
    void SpawnEnemies(const std::vector<LevelObjectData>& allObjects);
    // 初期配置と増援に、同じ床・壁・NavMeshを設定する。
    void ConfigureEnemyForLevel(Enemy& enemy);
    // レベルデータからボスを生成する
    void SpawnBosses(const std::vector<LevelObjectData>& allObjects);
    // レベルデータを読み直してゲーム内オブジェクトを再構築する
    void ReloadLevel(bool isManualReload);
    // レベルデータからプレイヤーのスポーン位置を更新する
    void ApplyPlayerSpawnFromLevelData(const std::vector<LevelObjectData>& allObjects);
    // ボステレポーターを踏んだか確認して、必要なら移動先レベルへ切り替える
    bool CheckBossTeleport();
    // 左下の残弾UI用Spriteを現在の弾数に合わせて更新する
    void UpdateAmmoUiSprites();
    // 左下の残弾UI用Spriteを描画する
    void DrawAmmoUiSprites();
    // 残弾UIの上へ、グレネードのモデルと残数を表示する。
    void DrawGrenadeUi();
    // プレイヤーから着地点までの軌道と、床のマーカーを描く。
    void DrawGrenadePreview();
    // ボスHPバー用Spriteを現在HPに合わせて更新する
    void UpdateBossHpUiSprites();
    // ボスHPバー用Spriteを描画する
    void DrawBossHpUiSprites();
    // 発射した弾が前へ飛び出して消える演出を開始する
    void SpawnAmmoFireEffect(const cg2Engine::Vector2& center, const cg2Engine::Vector2& size);
    // 発射演出の経過を進めてSpriteへ反映する
    void UpdateAmmoFireEffects();

    // 発電機の操作案内と起動メーターを作成・更新・描画する
    void InitializeGeneratorUi();
    void UpdateGeneratorInteraction(double deltaSeconds);
    // 発電機の起動範囲を床に重ねて描く。
    void DrawGeneratorRanges();
    void DrawGeneratorUi();
    // 左上の目的と発電機の起動数を表示する。
    void InitializeGuideUi();
    void DrawGuideUi();
    // 敵の誘導と、全台起動後のドアを更新する。
    void UpdateGeneratorWorld(double deltaSeconds);
    // ドアが開いてテレポーターを踏めるようになったか
    bool IsBossTeleportUsable() const;
    // 踏めるテレポーターの周りに回転するパーティクルを出し、ミニマップにも表示する
    void UpdateTeleporterEffects();

    // チュートリアル(GamePlayTutorial.cpp)
    // ステージから目印を集め、敵と弾薬を課題の最初の状態へ戻す。
    void ResetTutorial(const std::vector<LevelObjectData>& allObjects);
    // Enemy_T5_00 のような名前から、課題の番号と練習用かどうかを設定する。
    void ConfigureTutorialEnemy(Enemy& enemy, const std::string& name);
    // 敵を1体作り、ステージ上の設定を渡す。初回読み込みと再読み込みで共有する。
    std::unique_ptr<Enemy> CreateLevelEnemy(const std::string& name, const cg2Engine::Vector3& position,
        const std::vector<cg2Engine::Vector3>& waypoints);
    // 課題の達成を調べ、目印の光とお知らせの時間を進める。
    void UpdateTutorial();
    // 倒れたら少し待ってから、課題の入口へ戻す。
    void UpdateTutorialDeath();
    void RespawnTutorialPlayer();
    void EmitTutorialMarker(const cg2Engine::Vector3& center, float radius, const cg2Engine::Vector4& color);
    // 課題の番号の敵のうち、まだ生きている数と最初の数
    std::int32_t CountTutorialEnemies(std::int32_t step, bool aliveOnly) const;
    // 今の課題のチェック項目(最大2つ)。表示と達成判定で同じ内容を使う。
    struct TutorialCheck {
        std::int32_t label = 0;  // tutorial_labels.png のチェック項目の行
        std::int32_t value = 0;  // 今の数
        std::int32_t target = 0; // 目標の数。0なら数を出さない
        bool done = false;
    };
    // 課題ごとの判定・操作の記録・目印の表示を、現在の課題状態へ委譲する。
    class TutorialStepState;
    class WalkTutorialStep;
    template<std::int32_t Step> class DefeatTutorialStep;
    class AmmoTutorialStep;
    class GeneratorTutorialStep;
    class PortalTutorialStep;
    static const TutorialStepState& GetTutorialStepState(std::int32_t step);
    const TutorialStepState* tutorialStepState_ = &GetTutorialStepState(1);
    std::int32_t GetTutorialChecks(std::array<TutorialCheck, 2>& checks) const;
    void InitializeTutorialUi();
    void DrawTutorialUi();
    void DrawTutorialNotice();
private:
    bool tutorialMode_ = false;
    TutorialFlow tutorial_;
    // 課題の番号ごとの、最初にいた敵の数(倒した数の表示に使う)
    std::unordered_map<std::int32_t, std::int32_t> tutorialEnemyTotals_;
    std::unordered_map<std::int32_t, cg2Engine::Vector3> tutorialCheckpoints_;
    cg2Engine::Vector3 tutorialGoal_{};
    size_t tutorialAmmoTotal_ = 0;
    // 最初の課題は、目印への到着と回避をどちらの順で行っても達成できる。
    bool tutorialReachedGoal_ = false;
    bool tutorialDidRoll_ = false;
    uint32_t tutorialFiredWeapons_ = 0; // 撃った銃の種類をビットで覚える
    std::int32_t tutorialDeathFrames_ = 0;
    bool tutorialLeaving_ = false;
    std::unique_ptr<cg2Engine::Sprite> tutorialPanel_;
    std::unique_ptr<cg2Engine::Sprite> tutorialAccent_;
    std::array<std::unique_ptr<cg2Engine::Sprite>, 3> tutorialTextRows_;
    std::array<std::unique_ptr<cg2Engine::Sprite>, 2> tutorialCheckLabels_;
    std::array<std::unique_ptr<cg2Engine::Sprite>, 2> tutorialCheckBoxes_;
    std::array<std::unique_ptr<cg2Engine::Sprite>, 2> tutorialCheckFills_;
    std::array<std::array<std::unique_ptr<cg2Engine::Sprite>, 3>, 2> tutorialCheckCounts_;
    std::array<std::unique_ptr<cg2Engine::Sprite>, TutorialFlow::kStepCount> tutorialStepPips_;
    std::unique_ptr<cg2Engine::Sprite> tutorialBannerBack_;
    std::unique_ptr<cg2Engine::Sprite> tutorialControls_; // 右下の操作説明
    std::unique_ptr<cg2Engine::Sprite> tutorialControlsAccent_;
    std::unique_ptr<cg2Engine::Sprite> tutorialDivider_; // 説明とチェック項目の間の線
    std::array<std::unique_ptr<cg2Engine::Sprite>, 2> tutorialBannerLines_; // お知らせの上下の緑の線
    std::array<std::unique_ptr<cg2Engine::Sprite>, 2> tutorialBannerLabels_;
private:
    std::unique_ptr<cg2Engine::Object3d> object3d_;

    std::unique_ptr<cg2Engine::SkyboxCommon> skyboxCommon_;
    std::unique_ptr<cg2Engine::Skybox> skybox_;

    std::vector<std::unique_ptr<cg2Engine::Sprite>> sprites_;
    std::unique_ptr<cg2Engine::ParticleSystem> particleSystem_;

    // 全敵で共有する通常アルファ合成の血しぶき用パーティクル
    std::unique_ptr<cg2Engine::ParticleSystem> bloodParticleSystem_;

    // グレネード爆発後に長く残す煙用パーティクル
    std::unique_ptr<cg2Engine::ParticleSystem> grenadeSmokeParticleSystem_;

    Microsoft::WRL::ComPtr<ID3D12Resource> materialResource_;
    Microsoft::WRL::ComPtr<ID3D12Resource> directionalLightResource_;

    bool initialized_ = false;

    std::unique_ptr<DebugCamera> debugCamera_;
    std::unique_ptr<FollowCamera> followCamera_;
    // Gameが所有する線描画の共通設定を借りる。シーン側では解放しない。
    cg2Engine::Line3DCommon* line3dCommon_ = nullptr;

private:
    /// プレイヤー
    std::unique_ptr<Player> player_;
    cg2Engine::Vector3 playerTranslate_ = { 2.0f, 0.5f, 0.0f };
    cg2Engine::Vector3 playerRotate_ = { 0.0f, 0.0f, 0.0f };
    cg2Engine::Vector3 playerScale_ = { 1.0f, 1.0f, 1.0f };
    // プレイヤーが死亡してからの経過フレーム(一定時間でゲームオーバー画面へ移る)
    std::int32_t playerDeadFrames_ = 0;
    std::int32_t deathPreviewFrames_ = -1;
    // 本編の描画リソースを再利用し、長時間の展示でも周回ごとに増やさない。
    enum class DemoMode { kOff, kGameOver, kClear };
    DemoMode demoMode_ = DemoMode::kOff;
    std::int32_t demoFrames_ = 0;
    std::int32_t demoRound_ = 0;
    Enemy* demoEnemy_ = nullptr;
    std::unique_ptr<ResultScene> demoResult_;

    /// 敵
    // 現在出現している敵
    std::vector<std::unique_ptr<Enemy>> enemies_;
    // 血だまりは敵を削除した後もステージの描画物として保持する。
    std::vector<std::unique_ptr<BloodPool>> enemyBloodPools_;

    // 初期化と描画で参照する、HUDの画像セルと色。
    static constexpr cg2Engine::Vector2 kCountGlyphTextureSize{ 32.0f, 64.0f };
    static constexpr std::int32_t kCountSlashGlyph = 10;
    static constexpr cg2Engine::Vector2 kAmmoLabelTextureSize{ 64.0f, 32.0f };
    static const cg2Engine::Vector4 kAmmoPanelColor;
    static const cg2Engine::Vector4 kBossHealthBarColor;


    // レベルの再読み込みや増援をまたいで、敵とボスの破片を共有・再利用する。
    std::shared_ptr<cg2Engine::ObjectPool<cg2Engine::Object3d>> fragmentPool_;

    // モデル、回収先、光の色、チュートリアルの配置名を弾種ごとにまとめる。順番はラベル画像と揃える。
    struct AmmoDropStyle {
        const char* modelPath;
        const char* tutorialObjectName;
        Player::AttackMode weapon;
        std::int32_t rounds;
        cg2Engine::Vector4 glowColor;
        float glowSize;
        float labelOffsetY;
    };
    static constexpr std::array<AmmoDropStyle, 3> kAmmoDropStyles{{
        { "handgun_ammo/handgun_ammo.obj", "TutorialAmmo_Handgun", Player::AttackMode::kGun,
            7, { 1.0f, 0.70f, 0.22f, 0.13f }, 0.86f, 27.0f },
        { "assault_rifle_ammo/assault_rifle_ammo.obj", "TutorialAmmo_AssaultRifle", Player::AttackMode::kAssaultRifle,
            15, { 0.22f, 0.76f, 1.0f, 0.15f }, 0.95f, 32.0f },
        { "shotgun_ammo/shotgun_ammo.obj", "TutorialAmmo_Shotgun", Player::AttackMode::kShotgun,
            3, { 1.0f, 0.25f, 0.15f, 0.17f }, 0.88f, 28.0f },
    }};
    // 弾薬は敵の死亡演出が終わった後も回収されるまで残る。
    struct AmmoDrop {
        std::unique_ptr<cg2Engine::Object3d> object;
        float groundY = 0.0f; // 浮遊アニメーションの基準になる床の高さ。
        size_t styleIndex = 0;
        std::int32_t pickupDelay = 30; // 出現直後に重なっていても、少しの間は弾薬を表示する。
        float hoverPhase = 0.0f; // 箱の向きを固定したまま上下させるための角度。
        bool tutorial = false; // チュートリアルで最初から置いてある弾薬
    };
    std::vector<AmmoDrop> ammoDrops_;
    std::unique_ptr<cg2Engine::Sprite> ammoDropLabel_;

    // ボス部屋の補給用木箱。壁配列の要素は残し、破壊時に判定だけ無効にする。
    struct AmmoCrate {
        std::unique_ptr<cg2Engine::Object3d> object;
        BoxCollider collider{};
        size_t wallColliderIndex = 0;
        std::int32_t hp = 2; // 銃弾2発、またはナイフ1回で壊せる。
    };
    std::vector<AmmoCrate> ammoCrates_;

    /// ボス
    // 現在出現しているボス
    std::vector<std::unique_ptr<Boss>> bosses_;

    // ボスHPバーの背景Sprite
    std::unique_ptr<cg2Engine::Sprite> bossHpBackgroundSprite_;

    // ボスHPバーの残量Sprite
    std::unique_ptr<cg2Engine::Sprite> bossHpFillSprite_;

    // ボスHPバーの外枠Sprite
    std::unique_ptr<cg2Engine::Sprite> bossHpFrameSprite_;
    // 自動配置で出現させる敵の数
    uint32_t enemyCount_ = 10;
    // プレイヤー周辺に敵を自動配置するときの半径
    float enemySpawnRadius_ = 8.0f;

    // ナイフの斬撃が届く距離。
    float normalMeleeAttackRange_ = 3.6f;

    // 左下に表示する残弾UI用の黄色い四角Sprite
    std::vector<std::unique_ptr<cg2Engine::Sprite>> ammoSprites_;

    // 選択中の武器名と、装填弾の横に出す予備弾数。
    std::unique_ptr<cg2Engine::Sprite> weaponNameSprite_;
    std::unique_ptr<cg2Engine::Sprite> reloadLabelSprite_;
    std::array<std::unique_ptr<cg2Engine::Sprite>, 12> reserveAmmoSprites_;

    // 残弾UIを見えやすくする黒い半透明の背景パネル用Sprite
    std::unique_ptr<cg2Engine::Sprite> ammoBackgroundSprite_;

    // ワールド用カメラから独立して、UIのモデルを正面から映す。
    cg2Engine::Camera grenadeUiCamera_;
    std::unique_ptr<cg2Engine::Object3d> grenadeUiModel_;
    // グレネードの着地予想を床に示す円。
    std::unique_ptr<cg2Engine::Object3d> grenadeLandingMarker_;
    cg2Engine::DebugLine3D grenadeTrajectoryLines_;
    // 左側にx、右側に残数または無限記号を表示する。
    std::array<std::unique_ptr<cg2Engine::Sprite>, 2> grenadeCountSprites_;

    // 発射した弾が前へ飛び出して消える演出の状態
    struct AmmoFireEffect {
        cg2Engine::Vector2 position{};   // 弾の中心位置
        cg2Engine::Vector2 size{};       // 弾のサイズ
        float timer = 0.0f;   // 経過フレーム
        bool active = false;  // 演出中かどうか
    };
    // 発射演出の状態(連射に備えて複数持つ)
    std::vector<AmmoFireEffect> ammoFireEffects_;
    // 発射演出用のSprite(ammoFireEffects_と同じ数)
    std::vector<std::unique_ptr<cg2Engine::Sprite>> ammoFireEffectSprites_;

    // 弾1発ごとの移動・フェードのアニメーション状態
    struct AmmoBulletAnim {
        cg2Engine::Vector2 position{};   // 現在の描画位置
        float alpha = 0.0f;   // 現在の透明度
        float delay = 0.0f;   // リロードで順番に入ってくるまでの待ちフレーム
    };
    // 弾ごとのアニメーション状態(ammoSprites_と同じ数)
    std::vector<AmmoBulletAnim> ammoBulletAnims_;

    // 発射とリロードを検出するための前フレームの残弾数
    std::int32_t ammoUiPrevAmmo_ = -1;
    // 武器切り替えを検出するための前フレームの最大弾数
    std::int32_t ammoUiPrevMaxAmmo_ = -1;
    // 武器切り替えを検出するための前フレームの攻撃モード
    Player::AttackMode ammoUiPrevMode_ = Player::AttackMode::kKnife;

    // グレネード爆発で敵を即死させる半径
    float grenadeExplosionRadius_ = 4.0f;

    /// マップ
    // 読み込んだマップチップ情報
    MapChipField mapField_;
    // 1マス分の大きさ
    float tileSize_ = 2.0f;
    // レベルデータから作った床オブジェクト
    std::vector<std::unique_ptr<cg2Engine::Object3d>> floorObjects_;
    // レベルデータから作った壁オブジェクト
    std::vector<std::unique_ptr<cg2Engine::Object3d>> wallObjects_;

    // Blender JSONから読み込んだ床コライダー
    std::vector<LevelColliderData> floorColliders_;

    // Blender JSONから読み込んだ壁コライダー
    std::vector<LevelColliderData> wallColliders_;

    // 発電機ごとに当たり判定と起動状態を保存する
    struct GeneratorData {
        std::string name;
        LevelColliderData collider{};
        // 起動範囲の中心。Yは発電機を置いた床の高さ。
        cg2Engine::Vector3 rangeCenter{};
        // 発電機ごとに円の位置と描画用の行列を持つ。
        std::unique_ptr<cg2Engine::Object3d> rangeObject;
        GeneratorActivation activation;
        float nextReinforcementCheck = 0.0f; // 次に出現地点を確認する起動進捗。
    };
    // 発電機の名前ごとに、Blenderから読み込んだ出現地点を持つ。
    struct ReinforcementSpawn {
        std::string name;
        cg2Engine::Vector3 marker{};
        bool processed = false;
    };
    void InitializeGeneratorRange(GeneratorData& generator);
    void UpdateGeneratorReinforcements(GeneratorData& generator);
    std::unordered_map<std::string, std::vector<ReinforcementSpawn>> generatorReinforcementSpawns_;
    std::vector<GeneratorData> generators_;
    std::int32_t interactingGeneratorIndex_ = -1; // 現在起動中、または完了通知中の発電機
    std::int32_t generatorUiIndex_ = -1; // 今フレームに操作案内を表示する発電機
    double generatorCompleteNoticeSeconds_ = 0.0;
    std::chrono::steady_clock::time_point generatorPreviousUpdate_{};

    // 通常ステージから戦績を集計し、最後のボスが倒れたフレームの値を保存する。
    ClearResult runStats_{};
    std::optional<ClearResult> completedRun_;
    std::int32_t clearShutterFrame_ = 0;

    // 描画オブジェクトと壁コライダーの対応を保ったまま、ドアを上へ動かす
    struct DoorData {
        cg2Engine::Object3d* object = nullptr; // 所有権はwallObjects_にある
        size_t colliderIndex = 0;
        cg2Engine::Vector3 closedPosition{};
        cg2Engine::Vector3 closedColliderCenter{};
        float liftDistance = 0.0f;
        std::int32_t tutorialStep = 0; // TutorialDoor_N のN。0は発電機で開く通常のドア
        double tutorialOpenSeconds = 0.0;
    };
    std::vector<DoorData> doors_;
    GeneratorDoorLink generatorDoorLink_;

    // 日本語ラベルと起動メーターは通常のSpriteで表示する
    std::unique_ptr<cg2Engine::Sprite> generatorUiPanel_;
    std::unique_ptr<cg2Engine::Sprite> generatorUiLabel_;
    std::unique_ptr<cg2Engine::Sprite> generatorGaugeFrame_;
    std::unique_ptr<cg2Engine::Sprite> generatorGaugeBackground_;
    std::unique_ptr<cg2Engine::Sprite> generatorGaugeFill_;

    // 目的の文章と数字を別々に持ち、配置された発電機の台数に追従する
    std::unique_ptr<cg2Engine::Sprite> objectivePanel_;
    std::unique_ptr<cg2Engine::Sprite> objectiveLabel_;
    std::vector<std::unique_ptr<cg2Engine::Sprite>> objectiveCountSprites_;

    // 本編開始時のシャッター。黒い扉と、合わせ目を光らせる緑の線
    std::array<std::unique_ptr<cg2Engine::Sprite>, 2> introDoors_;
    std::array<std::unique_ptr<cg2Engine::Sprite>, 2> introDoorEdges_;
    // シャッターの緑の光を広げ、開放時に短い閃光と走査線を加える。
    std::array<std::unique_ptr<cg2Engine::Sprite>, 2> introDoorGlows_;
    TransitionScanEffect introScan_;
    float introScanFrameOffset_ = 0.0f;
    std::unique_ptr<cg2Engine::Sprite> introFlash_;
    std::int32_t introFrame_ = 0;
    // 初期化中は進めず、実際に本編へ切り替わったフレームから開始する。
    bool missionStartActive_ = false;
    std::int32_t missionStartFrame_ = 0;
    cg2Engine::Vector3 missionCameraFrom_{};
    cg2Engine::Vector3 missionCameraTo_{};
    cg2Engine::Vector3 missionCameraRotate_{};
    std::unique_ptr<cg2Engine::Sprite> missionStartLabel_;
    std::unique_ptr<cg2Engine::Sprite> missionStartLine_;
    // 撃破中は、ボスへ寄せたカメラと上下の黒帯で画面を構成する。
    std::array<std::unique_ptr<cg2Engine::Sprite>, 2> bossDefeatBars_;
    cg2Engine::Vector3 bossDefeatFocus_{};
    std::int32_t bossDefeatFrame_ = 0;

    // ボスステージへ移動するテレポーター情報
    struct BossTeleportData {
        cg2Engine::Vector3 center{}; // テレポーター判定の中心
        cg2Engine::Vector3 size{}; // テレポーター判定の大きさ
        std::string targetLevel; // 踏んだときに読み込むレベルJSON
    };
    std::vector<BossTeleportData> bossTeleports_;
    // テレポーター周りの回転パーティクルの経過時間(秒)
    float teleporterEffectTime_ = 0.0f;

    // 敵AI用のNavMeshデータ
    LevelNavMeshData navMeshData_;

    // レベルJSONの更新を監視する
    cg2Engine::LevelHotReload levelHotReload_;
    // 監視して再読み込みするレベルJSONのパス
    std::string levelFilePath_ = "Resources/level/testScene.json";
    // リロード後にImGuiへ表示するメッセージ
    std::string reloadNoticeText_;
    // レベル読み込み・移動の通知を画面に表示する時間。
    static const uint32_t kReloadNoticeFrames;
    // リロード通知をImGuiに表示する残りフレーム数
    uint32_t reloadNoticeFrameCount_ = 0;

    // ミニマップの読み込み、更新、描画を管理する
    std::unique_ptr<Minimap> minimap_;

    // 銃を構えた時のビネットをゆっくり変化させるための現在値
    float aimingVignetteIntensity_ = 0.0f;
    // ビネットが濃くなる速さ
    float aimingVignetteFadeInSpeed_ = 0.045f;
    // ビネットが薄くなる速さ
    float aimingVignetteFadeOutSpeed_ = 0.060f;
};
