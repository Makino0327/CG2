#pragma once
#define NOMINMAX
#include <d3d12.h>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>


#include "../../Engine/Math/Math.h"

namespace cg2Engine {
class Sprite;
class SpriteCommon;
} // cg2Engine 名前空間の終わり

// ステージから受け取る設置物の位置と形状。表示色はミニマップ側で決める
struct MinimapObjectData {
    enum class Kind { kGenerator, kDoor, kTeleporter };
    Kind kind = Kind::kGenerator;
    cg2Engine::Vector3 position = { 0.0f, 0.0f, 0.0f };
    cg2Engine::Vector2 size = { 0.0f, 0.0f };
    float rotation = 0.0f; // 画面上の回転角度（ラジアン）
};

// ミニマップに表示する敵の位置と視界。視界は向きと距離の扇形で描く。
struct MinimapEnemyData {
    cg2Engine::Vector3 position = { 0.0f, 0.0f, 0.0f };
    float yaw = 0.0f;          // 正面の向き（ワールドで (sin, cos) が前方）
    float sightRange = 0.0f;   // 視認できる距離（ワールド座標）
    bool isAlerted = false;    // プレイヤーを見つけている間は赤く描く
};

class Minimap {
public:
    Minimap() = default;
    ~Minimap();

    // ミニマップJSONを読み込み、描画用Spriteを作成する
    void Initialize(
        cg2Engine::SpriteCommon* spriteCommon,
        ID3D12Resource* directionalLightResource,
        const std::string& filePath);

    // プレイヤーと敵の現在位置をミニマップへ反映する
    void Update(
        const cg2Engine::Vector3& playerPosition,
        const std::vector<MinimapEnemyData>& enemies);

    // ミニマップを画面へ描画する
    void Draw();

    // ミニマップの通常表示と拡大表示を切り替える
    void ToggleExpanded();

    // 銃声が届く範囲(ワールド座標の半径)を設定する
    void SetSoundRange(float worldRadius);

    // 発砲した瞬間に音の範囲円を明るく光らせる
    void NotifyGunshot();

    // 現在のステージの発電機とドアを登録し、古いマーカーを置き換える
    void SetObjectMarkers(const std::vector<MinimapObjectData>& objects);

    // 開いたドアの赤い表示を薄くして、通行できる状態を示す
    void SetDoorsOpen(bool open);

    // テレポーターを踏めるようになったら、青いマーカーを表示する
    void SetTeleportersActive(bool active) { teleportersActive_ = active; }

private:
    // ゲーム内のX/Z座標をミニマップ上の画面座標へ変換する
    cg2Engine::Vector2 ConvertWorldToScreen(float worldX, float worldZ) const;

    // 敵マーカーが不足している場合に追加する
    void EnsureEnemyMarkerCount(size_t requiredCount);

    // 通常表示と拡大表示に合わせて設置物マーカーの位置とサイズを更新する
    void UpdateObjectMarkers();

    // ミニマップの外枠と背景の位置・サイズを更新する。
    void UpdateFrameSprites(float width, float height);

    // 壁を塗りつぶさず、4本の線で輪郭として作成する
    void CreateWallOutline(
        float worldX,
        float worldZ,
        float worldWidth,
        float worldHeight,
        float rotationDegree);

private:
    cg2Engine::SpriteCommon* spriteCommon_ = nullptr;
    ID3D12Resource* directionalLightResource_ = nullptr;

    // ミニマップ外周の灰色枠
    std::unique_ptr<cg2Engine::Sprite> borderSprite_;

    // ミニマップ内部の黒背景
    std::unique_ptr<cg2Engine::Sprite> backgroundSprite_;

    // JSONから作成した床と壁
    std::vector<std::unique_ptr<cg2Engine::Sprite>> mapSprites_;

    // 発電機とドアは壁より手前へ、黒い縁取りと色付きマーカーを重ねて描画する
    struct ObjectMarker {
        MinimapObjectData data;
        std::unique_ptr<cg2Engine::Sprite> outline;
        std::unique_ptr<cg2Engine::Sprite> sprite;
    };
    std::vector<ObjectMarker> objectMarkers_;
    bool doorsOpen_ = false;
    // テレポーターのマーカーを表示するか
    bool teleportersActive_ = false;

    // 現在のプレイヤー位置
    std::unique_ptr<cg2Engine::Sprite> playerMarker_;

    // プレイヤー中心に表示する銃声の届く範囲円
    std::unique_ptr<cg2Engine::Sprite> soundRangeSprite_;

    // 銃声が届く範囲(ワールド座標の半径)
    float soundRangeWorldRadius_ = 0.0f;

    // 発砲直後に範囲円を明るくする残りフレーム
    float gunshotFlashTimer_ = 0.0f;

    // 現在の敵位置
    std::vector<std::unique_ptr<cg2Engine::Sprite>> enemyMarkers_;
    // 敵ごとの視界の扇形。マーカーと同じ数だけ確保する
    std::vector<std::unique_ptr<cg2Engine::Sprite>> visionCones_;
    std::vector<bool> visionConeVisible_;
    size_t visibleEnemyCount_ = 0;

    // JSONに保存されているマップ範囲
    cg2Engine::Vector2 boundsMin_ = { 0.0f, 0.0f };
    cg2Engine::Vector2 boundsSize_ = { 1.0f, 1.0f };

    // ミニマップの左上座標と拡大率
    cg2Engine::Vector2 minimapOrigin_ = { 0.0f, 0.0f };
    float minimapScale_ = 1.0f;

    bool initialized_ = false;

    // 現在ミニマップを拡大表示しているか
    bool isExpanded_ = false;
};
