#include "Minimap.h"

#include <algorithm>
#include <cmath>
#include <fstream>

#include "../../engine/2d/sprite/Sprite.h"
#include "../../engine/2d/sprite/SpriteCommon.h"
#include "../../engine/base/winapp/WinApp.h"
#include "../../externals/nlohmann/json.hpp"

using json = nlohmann::json;

namespace
{
    // ミニマップを配置する最大サイズ
    constexpr float kMinimapAreaSize = 200.0f;
    // Mキーで拡大したときのミニマップサイズ
    constexpr float kExpandedMinimapAreaSize = 600.0f;

    // 画面端から離す距離
    constexpr float kMinimapMargin = 20.0f;

    // 度数法をラジアンへ変換する
    constexpr float kDegreeToRadian = 3.1415926535f / 180.0f;

    // 発砲後に音の範囲円を光らせるフレーム数
    constexpr float kGunshotFlashFrames = 40.0f;

    // 設置物の表示色と最小サイズをコード側で統一する
    constexpr Vector4 kGeneratorMarkerColor = { 1.0f, 0.9f, 0.0f, 1.0f };
    constexpr Vector4 kDoorMarkerColor = { 1.0f, 0.1f, 0.1f, 1.0f };
    constexpr Vector4 kTeleporterMarkerColor = { 0.15f, 0.55f, 1.0f, 1.0f };
    constexpr float kTeleporterMarkerDiameter = 14.0f;
    constexpr float kGeneratorMarkerDiameter = 12.0f;
    constexpr float kDoorMarkerMinWidth = 8.0f;
    constexpr float kDoorMarkerMinThickness = 4.0f;
    constexpr float kObjectMarkerOutline = 2.0f;
}

Minimap::~Minimap() = default;

void Minimap::Initialize(
    SpriteCommon* spriteCommon,
    ID3D12Resource* directionalLightResource,
    const std::string& filePath)
{
    spriteCommon_ = spriteCommon;
    directionalLightResource_ = directionalLightResource;

    mapSprites_.clear();
    objectMarkers_.clear();
    doorsOpen_ = false;
    teleportersActive_ = false;
    enemyMarkers_.clear();
    visibleEnemyCount_ = 0;
    initialized_ = false;
    isExpanded_ = false;

    std::ifstream file(filePath);

    // JSONが開けない場合はミニマップを無効にする
    if (!file.is_open()) {
        return;
    }

    json rootJson;
    file >> rootJson;

    // boundsが無いJSONは読み込まない
    if (!rootJson.contains("bounds") ||
        !rootJson.contains("objects")) {
        return;
    }

    const json& boundsJson = rootJson["bounds"];

    boundsMin_ = {
        boundsJson["min"][0].get<float>(),
        boundsJson["min"][1].get<float>()
    };

    boundsSize_ = {
        boundsJson["size"][0].get<float>(),
        boundsJson["size"][1].get<float>()
    };

    // 0除算を防ぐ
    if (boundsSize_.x <= 0.0f || boundsSize_.y <= 0.0f) {
        return;
    }

    // 縦横比を維持したまま200ピクセル以内へ収める
    const float scaleX = kMinimapAreaSize / boundsSize_.x;
    const float scaleY = kMinimapAreaSize / boundsSize_.y;
    minimapScale_ = std::min(scaleX, scaleY);

    const float minimapWidth = boundsSize_.x * minimapScale_;
    const float minimapHeight = boundsSize_.y * minimapScale_;

    // ミニマップを画面右上へ配置する
    minimapOrigin_.x =
        static_cast<float>(WinApp::kClientWidth) -
        kMinimapMargin -
        minimapWidth;

    minimapOrigin_.y =
        kMinimapMargin +
        (kMinimapAreaSize - minimapHeight) * 0.5f;

    // ミニマップ外周の灰色枠を作成する
    borderSprite_ = std::make_unique<Sprite>();
    borderSprite_->Initialize(
        spriteCommon_,
        directionalLightResource_,
        "Resources/white2x2.png");

    borderSprite_->SetAnchorPoint({ 0.5f, 0.5f });
    borderSprite_->SetPosition({
        minimapOrigin_.x + minimapWidth * 0.5f,
        minimapOrigin_.y + minimapHeight * 0.5f
        });
    borderSprite_->SetSize({
        minimapWidth + 8.0f,
        minimapHeight + 8.0f
        });
    borderSprite_->SetColor({
        0.45f,
        0.45f,
        0.45f,
        1.0f
        });
    borderSprite_->Update();

    // 灰色枠の内側に黒背景を作成する
    backgroundSprite_ = std::make_unique<Sprite>();
    backgroundSprite_->Initialize(
        spriteCommon_,
        directionalLightResource_,
        "Resources/white2x2.png");

    backgroundSprite_->SetAnchorPoint({ 0.5f, 0.5f });
    backgroundSprite_->SetPosition({
        minimapOrigin_.x + minimapWidth * 0.5f,
        minimapOrigin_.y + minimapHeight * 0.5f
        });
    backgroundSprite_->SetSize({
        minimapWidth,
        minimapHeight
        });
    backgroundSprite_->SetColor({
        0.0f,
        0.0f,
        0.0f,
        1.0f
        });
    backgroundSprite_->Update();

    // JSONから床と壁のSpriteを作成する
    for (const json& objectJson : rootJson["objects"]) {
        const std::string kind =
            objectJson["kind"].get<std::string>();

        // 動くプレイヤーと敵はUpdateで描画する
        // 黒背景を別に描画しているので、壁だけを処理する
        if (kind != "wall") {
            continue;
        }
        const float worldX =
            objectJson["position"][0].get<float>();

        const float worldZ =
            objectJson["position"][1].get<float>();

        const float worldWidth =
            objectJson["size"][0].get<float>();

        const float worldHeight =
            objectJson["size"][1].get<float>();

        const float rotationDegree =
            objectJson["rotation"].get<float>();

        // 大きさが無いオブジェクトは描画しない
        if (worldWidth <= 0.0f || worldHeight <= 0.0f) {
            continue;
        }

        // 壁を塗りつぶさず、4本の線による輪郭として作成する
        CreateWallOutline(
            worldX,
            worldZ,
            worldWidth,
            worldHeight,
            rotationDegree);
    }

    // 銃声の届く範囲を示す円を作成する
    soundRangeSprite_ = std::make_unique<Sprite>();
    soundRangeSprite_->Initialize(
        spriteCommon_,
        directionalLightResource_,
        "Resources/circle2.png");

    soundRangeSprite_->SetAnchorPoint({ 0.5f, 0.5f });
    soundRangeSprite_->SetColor({ 1.0f, 0.85f, 0.3f, 0.15f });
    soundRangeSprite_->Update();

    // プレイヤーマーカーを作成する
    playerMarker_ = std::make_unique<Sprite>();
    playerMarker_->Initialize(
        spriteCommon_,
        directionalLightResource_,
        "Resources/circle2.png");

    playerMarker_->SetAnchorPoint({ 0.5f, 0.5f });
    playerMarker_->SetSize({ 14.0f, 14.0f });
    playerMarker_->SetColor({
        0.2f,
        1.0f,
        0.3f,
        1.0f
        });
    playerMarker_->Update();

    initialized_ = true;
}

Vector2 Minimap::ConvertWorldToScreen(
    float worldX,
    float worldZ) const
{
    // X座標をミニマップの横方向へ変換する
    const float screenX =
        minimapOrigin_.x +
        (worldX - boundsMin_.x) * minimapScale_;

    // ゲームのZ座標を画面の上方向へ表示する
    const float screenY =
        minimapOrigin_.y +
        (boundsSize_.y - (worldZ - boundsMin_.y)) *
        minimapScale_;

    return { screenX, screenY };
}

void Minimap::EnsureEnemyMarkerCount(size_t requiredCount)
{
    while (enemyMarkers_.size() < requiredCount) {
        auto marker = std::make_unique<Sprite>();
        marker->Initialize(
            spriteCommon_,
            directionalLightResource_,
            "Resources/circle2.png");

        marker->SetAnchorPoint({ 0.5f, 0.5f });
        marker->SetSize({ 10.0f, 10.0f });
        marker->SetColor({
            1.0f,
            0.15f,
            0.15f,
            1.0f
            });
        marker->Update();

        enemyMarkers_.push_back(std::move(marker));
    }

    // 視界の扇形は、頂点（画像の下辺の中央）を敵の位置に合わせて回す
    while (visionCones_.size() < requiredCount) {
        auto cone = std::make_unique<Sprite>();
        cone->Initialize(
            spriteCommon_,
            directionalLightResource_,
            "Resources/minimap/vision_cone.png");
        cone->SetAnchorPoint({ 0.5f, 1.0f });
        cone->Update();
        visionCones_.push_back(std::move(cone));
    }
}

void Minimap::Update(
    const Vector3& playerPosition,
    const std::vector<MinimapEnemyData>& enemies)
{
    if (!initialized_) {
        return;
    }

    // プレイヤーの現在位置を反映する
    playerMarker_->SetPosition(
        ConvertWorldToScreen(
            playerPosition.x,
            playerPosition.z));

    playerMarker_->Update();

    // 音が鳴っている間だけ、銃声の届く範囲円をプレイヤー中心へ表示する
    if (soundRangeSprite_ &&
        soundRangeWorldRadius_ > 0.0f &&
        gunshotFlashTimer_ > 0.0f) {
        gunshotFlashTimer_ -= 1.0f;

        const float diameter =
            soundRangeWorldRadius_ * 2.0f * minimapScale_;

        soundRangeSprite_->SetPosition(
            ConvertWorldToScreen(
                playerPosition.x,
                playerPosition.z));

        soundRangeSprite_->SetSize({ diameter, diameter });

        // 鳴った瞬間が一番濃く、時間経過でどんどん薄くなって消える
        const float alpha =
            0.5f * (gunshotFlashTimer_ / kGunshotFlashFrames);

        soundRangeSprite_->SetColor({ 1.0f, 0.85f, 0.3f, alpha });
        soundRangeSprite_->Update();
    }

    // 現在の敵数に合わせてマーカーを確保する
    EnsureEnemyMarkerCount(enemies.size());
    visibleEnemyCount_ = enemies.size();

    // 扇形の画像は幅が高さの約1.41倍（半角45度）。高さを視界の距離に合わせる
    constexpr float kConeAspect = 362.0f / 256.0f;
    visionConeVisible_.assign(enemies.size(), false);
    for (size_t index = 0;
        index < enemies.size();
        ++index) {
        const MinimapEnemyData& enemy = enemies[index];
        const Vector2 screenPosition = ConvertWorldToScreen(enemy.position.x, enemy.position.z);
        enemyMarkers_[index]->SetPosition(screenPosition);
        enemyMarkers_[index]->Update();

        // ワールドのZ+は画面の上。Spriteの正の回転は上向きの扇形を右へ回すため、
        // 敵の角度をそのまま使うと、画面上の前方は (sin(yaw), -cos(yaw)) になる。
        const float coneLength = enemy.sightRange * minimapScale_;
        visionConeVisible_[index] = coneLength > 0.0f;
        Sprite& cone = *visionCones_[index];
        cone.SetPosition(screenPosition);
        cone.SetSize({ coneLength * kConeAspect, coneLength });
        cone.SetRotation(enemy.yaw);
        cone.SetColor(enemy.isAlerted ? Vector4{ 1.0f, 0.25f, 0.2f, 0.55f } : Vector4{ 1.0f, 0.85f, 0.35f, 0.35f });
        cone.Update();
    }
}

void Minimap::Draw()
{
    if (!initialized_) {
        return;
    }

    // 灰色の外枠を最初に描画する
    borderSprite_->Draw();

    // 灰色枠の内側へ黒背景を描画する
    backgroundSprite_->Draw();

    // 床と壁を描画する
    for (const auto& sprite : mapSprites_) {
        sprite->Draw();
    }

    // 音が鳴っている間だけ範囲円をマーカーより奥へ描画する
    if (soundRangeSprite_ &&
        soundRangeWorldRadius_ > 0.0f &&
        gunshotFlashTimer_ > 0.0f) {
        soundRangeSprite_->Draw();
    }

    // 敵の視界の扇形を、壁より手前・マーカーより奥へ描画する
    for (size_t index = 0;
        index < visibleEnemyCount_ && index < visionCones_.size();
        ++index) {
        // 練習用の敵など、視界を持たない敵の扇形は描かない
        if (visionConeVisible_[index]) { visionCones_[index]->Draw(); }
    }

    // 設置物を壁や音の範囲円より手前へ描画し、位置を強調する
    for (const auto& marker : objectMarkers_) {
        // テレポーターは踏めるようになるまで表示しない
        if (marker.data.kind == MinimapObjectData::Kind::Teleporter && !teleportersActive_) {
            continue;
        }
        marker.outline->Draw();
        marker.sprite->Draw();
    }

    // プレイヤーを描画する
    playerMarker_->Draw();

    // 生存中の敵だけを描画する
    for (size_t index = 0;
        index < visibleEnemyCount_;
        ++index) {
        enemyMarkers_[index]->Draw();
    }
}

void Minimap::CreateWallOutline(
    float worldX,
    float worldZ,
    float worldWidth,
    float worldHeight,
    float rotationDegree)
{
    // 壁の中心を画面座標へ変換する
    const Vector2 center =
        ConvertWorldToScreen(worldX, worldZ);

    // ワールド上の壁サイズをピクセルへ変換する
    const float width =
        worldWidth * minimapScale_;

    const float height =
        worldHeight * minimapScale_;

    // 壁の輪郭線の太さ
    constexpr float lineThickness = 1.0f;

    // 画面のY方向が反転しているため回転方向も反転する
    const float rotation =
        -rotationDegree * kDegreeToRadian;

    const float cosRotation = std::cos(rotation);
    const float sinRotation = std::sin(rotation);

    // ローカル座標の位置を壁の回転に合わせて変換する
    auto rotateOffset =
        [cosRotation, sinRotation](
            float offsetX,
            float offsetY) -> Vector2
        {
            return {
                offsetX * cosRotation -
                offsetY * sinRotation,

                offsetX * sinRotation +
                offsetY * cosRotation
            };
        };

    // 輪郭線用のSpriteを1本作成する
    auto createLine =
        [this, &center, rotation, &rotateOffset](
            float offsetX,
            float offsetY,
            float lineWidth,
            float lineHeight)
        {
            const Vector2 rotatedOffset =
                rotateOffset(offsetX, offsetY);

            auto lineSprite =
                std::make_unique<Sprite>();

            lineSprite->Initialize(
                spriteCommon_,
                directionalLightResource_,
                "Resources/white2x2.png");

            lineSprite->SetAnchorPoint({
                0.5f,
                0.5f
                });

            lineSprite->SetPosition({
                center.x + rotatedOffset.x,
                center.y + rotatedOffset.y
                });

            lineSprite->SetSize({
                lineWidth,
                lineHeight
                });

            lineSprite->SetRotation(rotation);

            // 壁の輪郭を緑色にする
            lineSprite->SetColor({
                0.1f,
                0.85f,
                0.2f,
                1.0f
                });

            lineSprite->Update();
            mapSprites_.push_back(
                std::move(lineSprite));
        };

    // 上側の線を作成する
    createLine(
        0.0f,
        -height * 0.5f,
        width,
        lineThickness);

    // 下側の線を作成する
    createLine(
        0.0f,
        height * 0.5f,
        width,
        lineThickness);

    // 左側の線を作成する
    createLine(
        -width * 0.5f,
        0.0f,
        lineThickness,
        height);

    // 右側の線を作成する
    createLine(
        width * 0.5f,
        0.0f,
        lineThickness,
        height);
}

void Minimap::SetObjectMarkers(const std::vector<MinimapObjectData>& objects)
{
    // 再読み込みやステージ移動時に以前のマーカーを残さない
    objectMarkers_.clear();
    doorsOpen_ = false;
    teleportersActive_ = false;
    if (!initialized_) {
        return;
    }

    for (const auto& object : objects) {
        ObjectMarker marker;
        marker.data = object;
        const bool isGenerator = object.kind == MinimapObjectData::Kind::Generator;
        const bool isTeleporter = object.kind == MinimapObjectData::Kind::Teleporter;
        const char* texture = (isGenerator || isTeleporter) ? "Resources/circle2.png" : "Resources/white2x2.png";

        // 発電機は黄色の丸、ドアは赤い四角にし、黒い縁取りで背景と区別する
        marker.outline = std::make_unique<Sprite>();
        marker.outline->Initialize(spriteCommon_, directionalLightResource_, texture);
        marker.outline->SetAnchorPoint({ 0.5f, 0.5f });
        marker.outline->SetColor({ 0.0f, 0.0f, 0.0f, 1.0f });

        marker.sprite = std::make_unique<Sprite>();
        marker.sprite->Initialize(spriteCommon_, directionalLightResource_, texture);
        marker.sprite->SetAnchorPoint({ 0.5f, 0.5f });
        // テレポーターは青い丸で表示する
        marker.sprite->SetColor(isTeleporter ? kTeleporterMarkerColor
            : (isGenerator ? kGeneratorMarkerColor : kDoorMarkerColor));
        objectMarkers_.push_back(std::move(marker));
    }
    UpdateObjectMarkers();
}

void Minimap::SetDoorsOpen(bool open)
{
    if (doorsOpen_ == open) {
        return;
    }
    doorsOpen_ = open;
    for (auto& marker : objectMarkers_) {
        if (marker.data.kind != MinimapObjectData::Kind::Door) {
            continue;
        }
        // 赤色は維持し、開き切ったドアだけ透明度を下げる
        Vector4 color = kDoorMarkerColor;
        color.w = open ? 0.25f : 1.0f;
        marker.sprite->SetColor(color);
        marker.outline->SetColor({ 0.0f, 0.0f, 0.0f, color.w });
        marker.sprite->Update();
        marker.outline->Update();
    }
}

void Minimap::UpdateObjectMarkers()
{
    for (auto& marker : objectMarkers_) {
        const bool isGenerator = marker.data.kind == MinimapObjectData::Kind::Generator;
        const bool isTeleporter = marker.data.kind == MinimapObjectData::Kind::Teleporter;
        const Vector2 position = ConvertWorldToScreen(marker.data.position.x, marker.data.position.z);

        // 発電機とテレポーターは見やすい一定径にし、ドアは実際の幅と厚さを最小サイズ付きで表示する
        const Vector2 size = isTeleporter
            ? Vector2{ kTeleporterMarkerDiameter, kTeleporterMarkerDiameter }
            : isGenerator
            ? Vector2{ kGeneratorMarkerDiameter, kGeneratorMarkerDiameter }
            : Vector2{
                std::max(marker.data.size.x * minimapScale_, kDoorMarkerMinWidth),
                std::max(marker.data.size.y * minimapScale_, kDoorMarkerMinThickness)
            };
        const float rotation = (isGenerator || isTeleporter) ? 0.0f : marker.data.rotation;
        marker.sprite->SetPosition(position);
        marker.sprite->SetSize(size);
        marker.sprite->SetRotation(rotation);
        marker.sprite->Update();

        // 縁取りは拡大表示でも同じ太さを保つ
        marker.outline->SetPosition(position);
        marker.outline->SetSize({ size.x + kObjectMarkerOutline * 2.0f, size.y + kObjectMarkerOutline * 2.0f });
        marker.outline->SetRotation(rotation);
        marker.outline->Update();
    }
}

void Minimap::SetSoundRange(float worldRadius)
{
    // 銃声が届く範囲の半径を保存する
    soundRangeWorldRadius_ = worldRadius;
}

void Minimap::NotifyGunshot()
{
    // 発砲した瞬間から光らせ始める
    gunshotFlashTimer_ = kGunshotFlashFrames;
}

void Minimap::ToggleExpanded()
{
    if (!initialized_) {
        return;
    }

    // 変更前の配置情報を保存する
    const Vector2 oldOrigin = minimapOrigin_;
    const float oldScale = minimapScale_;

    // 通常表示と拡大表示を切り替える
    isExpanded_ = !isExpanded_;

    const float targetAreaSize =
        isExpanded_
        ? kExpandedMinimapAreaSize
        : kMinimapAreaSize;

    // マップ全体が指定サイズ内へ収まる倍率を計算する
    const float scaleX =
        targetAreaSize / boundsSize_.x;

    const float scaleY =
        targetAreaSize / boundsSize_.y;

    minimapScale_ =
        (std::min)(scaleX, scaleY);

    const float minimapWidth =
        boundsSize_.x * minimapScale_;

    const float minimapHeight =
        boundsSize_.y * minimapScale_;

    if (isExpanded_) {
        // 拡大時はミニマップを画面中央へ配置する
        minimapOrigin_.x =
            (static_cast<float>(WinApp::kClientWidth) -
                minimapWidth) *
            0.5f;

        minimapOrigin_.y =
            (static_cast<float>(WinApp::kClientHeight) -
                minimapHeight) *
            0.5f;
    } else {
        // 通常時はミニマップを画面右上へ戻す
        minimapOrigin_.x =
            static_cast<float>(WinApp::kClientWidth) -
            kMinimapMargin -
            minimapWidth;

        minimapOrigin_.y =
            kMinimapMargin +
            (targetAreaSize - minimapHeight) *
            0.5f;
    }

    // 古い表示倍率から新しい表示倍率への比率
    const float scaleRatio =
        minimapScale_ / oldScale;

    // 灰色の外枠を新しい大きさへ更新する
    borderSprite_->SetPosition({
        minimapOrigin_.x + minimapWidth * 0.5f,
        minimapOrigin_.y + minimapHeight * 0.5f
        });

    borderSprite_->SetSize({
        minimapWidth + 8.0f,
        minimapHeight + 8.0f
        });

    borderSprite_->Update();

    // 黒背景を新しい大きさへ更新する
    backgroundSprite_->SetPosition({
        minimapOrigin_.x + minimapWidth * 0.5f,
        minimapOrigin_.y + minimapHeight * 0.5f
        });

    backgroundSprite_->SetSize({
        minimapWidth,
        minimapHeight
        });

    backgroundSprite_->Update();

    // 壁の位置と大きさを新しい倍率へ更新する
    for (auto& sprite : mapSprites_) {
        const Vector2 oldPosition =
            sprite->GetPosition();

        const Vector2 oldSize =
            sprite->GetSize();

        const Vector2 newPosition = {
            minimapOrigin_.x +
            (oldPosition.x - oldOrigin.x) *
            scaleRatio,

            minimapOrigin_.y +
            (oldPosition.y - oldOrigin.y) *
            scaleRatio
        };

        sprite->SetPosition(newPosition);

        sprite->SetSize({
            oldSize.x * scaleRatio,
            oldSize.y * scaleRatio
            });

        sprite->Update();
    }

    // ワールド座標から再計算し、拡大切り替えを繰り返しても位置をずらさない
    UpdateObjectMarkers();
}
