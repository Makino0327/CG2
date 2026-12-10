#include <cstdint>
#include "GamePlayScene.h"
#include "../../Engine/Utils/FrameTiming.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>
#include <vector>

#include "../../Engine/Graphics2D/Sprite/Sprite.h"
#include "../../Engine/Graphics2D/Sprite/SpriteCommon.h"
#include "../../Engine/Graphics3D/Model/ModelManager.h"
#include "../../Engine/Graphics3D/Object3d/Object3d.h"
#include "../../Engine/Base/WinApp/WinApp.h"
#include "../../Engine/Input/Input.h"
#include "../../Engine/Particle/Particle.h"
#include "../../Engine/Utils/Logger.h"
#include "../../Game/Camera/Camera.h"

namespace {
    // 画面に配置するスプライトやモデルの大きさ・色・姿勢。
    const cg2Engine::Vector4 kGeneratorUiPanelColor{ 0.02f, 0.025f, 0.03f, 0.88f };
    const cg2Engine::Vector4 kGeneratorGaugeFrameColor{ 0.75f, 0.75f, 0.65f, 1.0f };
    const cg2Engine::Vector4 kGeneratorGaugeBackgroundColor{ 0.08f, 0.09f, 0.1f, 1.0f };

    // 画像に並ぶ発電機ラベルの1行分。
    constexpr cg2Engine::Vector2 kGeneratorLabelTextureSize{ 512.0f, 64.0f };


    // Eキーの受付、進捗の判定、円の描画に同じ半径を使う。
    constexpr float kGeneratorRangeRadius = 8.0f;
    constexpr float kGeneratorRangeRadiusSq = kGeneratorRangeRadius * kGeneratorRangeRadius;
    // 起動が完了した後、満タンのメーターを表示しておく秒数
    constexpr double kGeneratorCompleteNoticeSeconds = 3.0;

    // 音声の再生とは独立した、敵の聴覚AIが発電機へ反応する距離。
    constexpr float kGeneratorSoundRadius = 25.0f;

    // 発電機の状態ごとに、案内画像の行、パネルの高さ、案内とゲージの色をまとめる。
    struct GeneratorUiStyle {
        float labelRow;
        float panelHeight;
        cg2Engine::Vector4 labelColor;
        cg2Engine::Vector4 gaugeColor;
    };

    // GeneratorActivation::State の順に並べる。一時停止中は起動中の配色で案内だけ差し替える。
    constexpr std::array<GeneratorUiStyle, 3> kGeneratorUiStyles{{
        { 0.0f, 64.0f, { 1.0f, 0.9f, 0.2f, 1.0f }, {} },
        { 1.0f, 100.0f, { 1.0f, 0.9f, 0.2f, 1.0f }, { 1.0f, 0.85f, 0.1f, 1.0f } },
        { 2.0f, 100.0f, { 0.3f, 1.0f, 0.45f, 1.0f }, { 0.2f, 0.9f, 0.35f, 1.0f } },
    }};
    constexpr float kGeneratorPausedLabelRow = 3.0f;

    // 発電機を中心とした円の判定には、床に沿った水平距離を使う。
    float GetGeneratorDistanceSqXZ(const cg2Engine::Vector3& position, const cg2Engine::Vector3& center) {
        const float dx = position.x - center.x;
        const float dz = position.z - center.z;
        return dx * dx + dz * dz;
    }

    // 球と箱の当たり判定を調べる
    bool IsSphereHitBox(const SphereCollider& sphere, const cg2Engine::Vector3& boxCenter, const cg2Engine::Vector3& boxSize) {
        const cg2Engine::Vector3 halfSize = {
            boxSize.x * 0.5f,
            boxSize.y * 0.5f,
            boxSize.z * 0.5f
        };

        const float closestX = std::clamp(sphere.center.x, boxCenter.x - halfSize.x, boxCenter.x + halfSize.x);
        const float closestY = std::clamp(sphere.center.y, boxCenter.y - halfSize.y, boxCenter.y + halfSize.y);
        const float closestZ = std::clamp(sphere.center.z, boxCenter.z - halfSize.z, boxCenter.z + halfSize.z);

        const float dx = sphere.center.x - closestX;
        const float dy = sphere.center.y - closestY;
        const float dz = sphere.center.z - closestZ;

        return dx * dx + dy * dy + dz * dz <= sphere.radius * sphere.radius;
    }

}

// ワープへの接触を調べ、ステージ移動またはチュートリアルの完了を処理する。
bool GamePlayScene::CheckBossTeleport() {
    if (!player_) {
        return false;
    }

    const SphereCollider playerCollider = player_->GetCollider();

    for (const BossTeleportData& teleport : bossTeleports_) {
        if (teleport.targetLevel.empty()) {
            continue;
        }

        if (!IsSphereHitBox(playerCollider, teleport.center, teleport.size)) {
            continue;
        }

        // チュートリアルのポータルは別のステージへ移らず、完了の表示を出す
        if (tutorialMode_) {
            if (IsBossTeleportUsable()) { tutorial_.Finish(); }
            return false;
        }

        // 指定されたJSONを監視対象にしてレベルを読み直す
        levelFilePath_ = teleport.targetLevel;
        levelHotReload_.Initialize(levelFilePath_);
        ReloadLevel(false);

        reloadNoticeText_ = "Teleported to " + levelFilePath_;
        reloadNoticeFrameCount_ = kReloadNoticeFrames;
        return true;
    }

    return false;
}

// 発電機の操作案内と進捗ゲージに使うスプライトを用意する。
void GamePlayScene::InitializeGeneratorUi() {
    // 白い画像に色を付けて、パネルとメーターの各部品を作る
    auto createSprite = [this](const char* texture) {
        auto sprite = std::make_unique<cg2Engine::Sprite>();
        sprite->Initialize(GetContext().spriteCommon, directionalLightResource_.Get(), texture);
        sprite->SetAnchorPoint({ 0.0f, 0.0f });
        return sprite;
    };
    generatorUiPanel_ = createSprite("Resources/white2x2.png");
    generatorUiPanel_->SetColor(kGeneratorUiPanelColor);
    generatorGaugeFrame_ = createSprite("Resources/white2x2.png");
    generatorGaugeFrame_->SetColor(kGeneratorGaugeFrameColor);
    generatorGaugeBackground_ = createSprite("Resources/white2x2.png");
    generatorGaugeBackground_->SetColor(kGeneratorGaugeBackgroundColor);
    generatorGaugeFill_ = createSprite("Resources/white2x2.png");

    // 日本語ラベルは画像から切り出し、ImGuiを使わない構成でも表示する
    generatorUiLabel_ = createSprite("Resources/generator/interaction_labels.png");
    generatorUiLabel_->SetTextureSize(kGeneratorLabelTextureSize);
}

// 操作できる発電機を探し、起動操作と進捗の表示を更新する。
void GamePlayScene::UpdateGeneratorInteraction(double deltaSeconds) {
    // 死亡中は入力と進捗を停止する。デバッグカメラ中は呼び出し元で更新を止める
    if (!player_ || player_->IsDead()) {
        return;
    }

    const cg2Engine::Vector3 playerPosition = player_->GetWorldPosition();

    // Eで開始した発電機は、円の外に出ても進捗を保持する。
    if (interactingGeneratorIndex_ >= 0) {
        auto& generator = generators_[interactingGeneratorIndex_];
        const bool isInside = GetGeneratorDistanceSqXZ(playerPosition, generator.rangeCenter)
            <= kGeneratorRangeRadiusSq;

        // 円内にいる時間だけを足す。戻ったときは自動で再開する。
        if (isInside && generator.activation.Update(deltaSeconds)) {
            generatorCompleteNoticeSeconds_ = kGeneratorCompleteNoticeSeconds;
        } else if (generator.activation.GetState() == GeneratorActivation::State::kActive) {
            generatorCompleteNoticeSeconds_ = std::max(0.0, generatorCompleteNoticeSeconds_ - deltaSeconds);
        }

        const bool isStarting = generator.activation.GetState() == GeneratorActivation::State::kStarting;
        // 進捗に応じた増援は、円の中で起動が進んでいる間に確認する。
        if (isStarting && isInside) {
            UpdateGeneratorReinforcements(generator);
        }
        if (isStarting || generatorCompleteNoticeSeconds_ > 0.0) {
            generatorUiIndex_ = interactingGeneratorIndex_;
            return;
        }
        interactingGeneratorIndex_ = -1;
    }

    // 円内にある発電機だけを操作候補にする。重なった場合は中心が近い方を選ぶ。
    float nearestDistanceSq = kGeneratorRangeRadiusSq;
    std::int32_t nearestActiveIndex = -1;
    float nearestActiveDistanceSq = nearestDistanceSq;
    for (size_t index = 0; index < generators_.size(); ++index) {
        const auto& generator = generators_[index];
        const float distanceSq = GetGeneratorDistanceSqXZ(playerPosition, generator.rangeCenter);

        // 起動済みの発電機より、操作できる未起動の発電機を優先する
        if (generator.activation.GetState() == GeneratorActivation::State::kIdle) {
            if (distanceSq <= nearestDistanceSq) {
                nearestDistanceSq = distanceSq;
                generatorUiIndex_ = static_cast<std::int32_t>(index);
            }
        } else if (distanceSq <= nearestActiveDistanceSq) {
            nearestActiveDistanceSq = distanceSq;
            nearestActiveIndex = static_cast<std::int32_t>(index);
        }
    }

    if (generatorUiIndex_ < 0) {
        // 起動済みの発電機に近づいたときは完了表示だけを出す
        generatorUiIndex_ = nearestActiveIndex;
        return;
    }
    // 円に入ってからEを押した瞬間にだけ起動を開始する。
    if (GetContext().input && GetContext().input->TriggerKey(DIK_E) &&
        generators_[generatorUiIndex_].activation.TryStart()) {
        interactingGeneratorIndex_ = generatorUiIndex_;
        generatorCompleteNoticeSeconds_ = 0.0;
    }
}

// 発電機の起動進捗に合わせて、出現条件を満たした増援を配置する。
void GamePlayScene::UpdateGeneratorReinforcements(GeneratorData& generator) {
    const auto entry = generatorReinforcementSpawns_.find(generator.name);
    if (entry == generatorReinforcementSpawns_.end()) { return; }
    const float progress = generator.activation.GetProgress();
    if (progress < generator.nextReinforcementCheck) { return; }
    // 見えている地点や塞がれた地点は、毎フレーム調べず少し待ってから確認する。
    constexpr float kCheckInterval = 0.25f / static_cast<float>(GeneratorActivation::kActivationSeconds);
    generator.nextReinforcementCheck = progress + kCheckInterval;

    auto& spawns = entry->second;
    for (size_t index = 0; index < spawns.size(); ++index) {
        auto& spawn = spawns[index];
        // 登録数に応じて起動時間の中に均等に割り振る。各地点は一度だけ使う。
        const float spawnProgress = static_cast<float>(index + 1) / static_cast<float>(spawns.size() + 1);
        if (spawn.processed || progress < spawnProgress) { continue; }

        auto enemy = std::make_unique<Enemy>();
        ConfigureEnemyForLevel(*enemy);
        cg2Engine::Vector3 position;
        if (!enemy->TryGetReinforcementPosition(spawn.marker, position)) {
            spawn.processed = true;
            cg2Engine::logger::Log("[GeneratorReinforcement] Invalid spawn position: " + spawn.name);
            continue;
        }

        cg2Engine::Vector2 screenUv;
        if (TryConvertWorldToScreenUV(position, GetContext().camera->GetViewProjectionMatrix(), screenUv)) {
            continue;
        }
        const SphereCollider spawnCollider{ position, enemy->GetCollider().radius };
        const bool occupied = std::any_of(enemies_.begin(), enemies_.end(), [&](const auto& other) {
            return !other->IsDead() && Collision::IsHit(spawnCollider, other->GetCollider());
        });
        if (occupied || Collision::IsHit(spawnCollider, player_->GetCollider())) { continue; }

        // 到着済みの敵や、すでに発電機へ向かう敵とは停止位置をずらす。
        std::vector<cg2Engine::Vector3> reservedPositions;
        for (const auto& other : enemies_) {
            cg2Engine::Vector3 destination;
            if (other->GetGeneratorDestination(destination)) { reservedPositions.push_back(destination); }
        }

        enemy->Initialize(GetContext().object3dCommon, GetContext().camera, position);
        enemy->SetWaypoints({ position });
        enemy->OnHearGenerator(generator.collider.center, generator.collider.size, reservedPositions);
        spawn.processed = true;
        cg2Engine::Vector3 destination;
        if (!enemy->GetGeneratorDestination(destination)) {
            cg2Engine::logger::Log("[GeneratorReinforcement] No generator approach: " + spawn.name);
            continue;
        }

        // 経路が見つかった敵を通常の敵として追加し、次の更新から発電機へ向かわせる。
        enemy->SetTargetPosition(player_->GetWorldPosition());
        enemies_.push_back(std::move(enemy));
        return;
    }
}

// 発電機の起動状態に合わせてドアを動かし、近くの敵に発電機の位置を知らせる。
void GamePlayScene::UpdateGeneratorWorld(double deltaSeconds) {
    // 起動済みの発電機を数え、全台起動したときのドア開放へ渡す。
    size_t activeCount = 0;
    for (const auto& generator : generators_) {
        const auto state = generator.activation.GetState();
        if (state == GeneratorActivation::State::kActive) {
            ++activeCount;
        }
    }

    // 全台のメーターが満タンになった時だけ、ステージ内のドアを開く
    generatorDoorLink_.Update(generators_.size(), activeCount, deltaSeconds);
    for (auto& door : doors_) {
        float openProgress = generatorDoorLink_.GetOpenProgress();
        bool isOpen = generatorDoorLink_.IsOpen();
        if (door.tutorialStep > 0) {
            // チュートリアルのドアは、対応する課題を達成した時に1枚ずつ開く
            if (tutorialMode_ && tutorial_.IsDoorOpen(door.tutorialStep) && deltaSeconds > 0.0) {
                door.tutorialOpenSeconds = (std::min)(door.tutorialOpenSeconds + deltaSeconds,
                    GeneratorDoorLink::kOpenSeconds);
            }
            openProgress = static_cast<float>(door.tutorialOpenSeconds / GeneratorDoorLink::kOpenSeconds);
            isOpen = door.tutorialOpenSeconds >= GeneratorDoorLink::kOpenSeconds;
        }
        cg2Engine::Vector3 position = door.closedPosition;
        position.y += door.liftDistance * openProgress;
        door.object->SetTranslate(position);
        door.object->Update();
        // 配列要素は消さず、開き切ったら当たり判定を無効にする
        auto& collider = wallColliders_[door.colliderIndex];
        collider.center = door.closedColliderCenter;
        collider.center.y += door.liftDistance * openProgress;
        collider.hasCollider = !isOpen;
    }
    if (minimap_) {
        minimap_->SetDoorsOpen(tutorialMode_ ? tutorial_.IsFinished() : generatorDoorLink_.IsOpen());
    }

    // 聞こえる中で最も近い発電機を知らせ、音声出力の有無によらず敵が反応する
    std::vector<cg2Engine::Vector3> reservedGeneratorPositions;
    for (const auto& enemy : enemies_) {
        cg2Engine::Vector3 destination;
        if (enemy->GetGeneratorDestination(destination)) {
            reservedGeneratorPositions.push_back(destination);
        }
    }
    for (const auto& enemy : enemies_) {
        cg2Engine::Vector3 destination;
        if (enemy->IsDead() || enemy->GetGeneratorDestination(destination)) {
            continue;
        }
        const cg2Engine::Vector3 position = enemy->GetWorldPosition();
        const GeneratorData* nearestGenerator = nullptr;
        float nearestDistanceSq = kGeneratorSoundRadius * kGeneratorSoundRadius;
        for (const auto& generator : generators_) {
            if (generator.activation.GetState() == GeneratorActivation::State::kIdle) {
                continue;
            }
            const float dx = position.x - generator.collider.center.x;
            const float dz = position.z - generator.collider.center.z;
            const float distanceSq = dx * dx + dz * dz;
            if (distanceSq <= nearestDistanceSq) {
                nearestDistanceSq = distanceSq;
                nearestGenerator = &generator;
            }
        }
        if (nearestGenerator) {
            enemy->OnHearGenerator(nearestGenerator->collider.center, nearestGenerator->collider.size,
                reservedGeneratorPositions);
            if (enemy->GetGeneratorDestination(destination)) {
                reservedGeneratorPositions.push_back(destination);
            }
        }
    }
}

// ドアの開放状況やチュートリアルの進行からワープの利用条件を調べる。
bool GamePlayScene::IsBossTeleportUsable() const {
    // チュートリアルでは、発電機の課題を達成した後から踏める
    if (tutorialMode_) {
        return tutorial_.GetClearedStep() >= TutorialFlow::kStepCount - 1;
    }
    // ドアも発電機も無いステージでは最初から踏める。ある場合は全ドアが開き切ってから
    if (doors_.empty() && generators_.empty()) {
        return true;
    }
    return generatorDoorLink_.IsOpen();
}

// 利用可能なワープの演出とミニマップの表示を更新する。
void GamePlayScene::UpdateTeleporterEffects() {
    const bool isUsable = !bossTeleports_.empty() && IsBossTeleportUsable();
    if (minimap_) {
        minimap_->SetTeleportersActive(isUsable);
    }
    if (!isUsable || !particleSystem_) {
        teleporterEffectTime_ = 0.0f;
        return;
    }

    constexpr float kDeltaTime = cg2Engine::frameTiming::kSecondsPerFrame;
    constexpr float kTwoPi = 6.28318530f;
    // 螺旋の本数・回転速度・上昇速度
    constexpr std::int32_t kSpiralArmCount = 3;
    constexpr float kSpinSpeed = 4.0f;
    constexpr float kRiseSpeed = 1.6f;
    constexpr float kLifeTime = 1.1f;
    teleporterEffectTime_ += kDeltaTime;

    // テレポーターのリングを床から浮かせて周囲を回転させる。
    const float kTeleportRingPadding = 0.3f;
    const float kTeleportRingFloorOffset = 0.1f;
    const float kTeleportTangentSpeed = 1.2f;
    const float kTeleportOuterParticleSize = 0.45f;
    const cg2Engine::Vector4 kTeleportOuterColor{ 0.2f, 0.6f, 1.0f, 0.85f };
    const float kTeleportInnerParticleSize = 0.2f;
    const cg2Engine::Vector4 kTeleportInnerColor{ 0.85f, 0.95f, 1.0f, 1.0f };
    const float kTeleportInnerLifetimeScale = 0.8f;

    for (const BossTeleportData& teleport : bossTeleports_) {
        // テレポーターの外周を回る半径と、足元の高さ
        const float radius = std::max(teleport.size.x, teleport.size.z) * 0.5f + kTeleportRingPadding;
        const float baseY = teleport.center.y - teleport.size.y * 0.5f + kTeleportRingFloorOffset;

        for (std::int32_t arm = 0; arm < kSpiralArmCount; ++arm) {
            // 発生位置を毎フレーム回転させ、上へ昇るくるくるした螺旋を作る
            const float angle = teleporterEffectTime_ * kSpinSpeed +
                kTwoPi * static_cast<float>(arm) / static_cast<float>(kSpiralArmCount);
            const float c = std::cos(angle);
            const float s = std::sin(angle);
            const cg2Engine::Vector3 position{ teleport.center.x + c * radius, baseY, teleport.center.z + s * radius };
            // 回転方向(接線)へ少し流しながら上昇させる
            const cg2Engine::Vector3 velocity{ -s * radius * kTeleportTangentSpeed, kRiseSpeed, c * radius * kTeleportTangentSpeed };

            particleSystem_->Emit(position, { kTeleportOuterParticleSize, kTeleportOuterParticleSize, kTeleportOuterParticleSize }, velocity,
                kTeleportOuterColor, kLifeTime);
            // 中心に白い光を重ねて青い粒を目立たせる
            particleSystem_->Emit(position, { kTeleportInnerParticleSize, kTeleportInnerParticleSize, kTeleportInnerParticleSize }, velocity,
                kTeleportInnerColor, kLifeTime * kTeleportInnerLifetimeScale);
        }
    }
}

// 床用に半透明の円を用意する。照明や影の中でも同じ黄色で表示する。
void GamePlayScene::InitializeGeneratorRange(GeneratorData& generator) {
    constexpr char kModelPath[] = "generator/activation_range.obj";
    auto* models = cg2Engine::ModelManager::GetInstance();
    models->LoadModel(kModelPath);
    auto* model = models->FindModel(kModelPath);
    model->SetLightingType(cg2Engine::LightingType::kNone);

    auto& rangeObject = generator.rangeObject;
    rangeObject = std::make_unique<cg2Engine::Object3d>();
    rangeObject->Initialize(GetContext().object3dCommon);
    rangeObject->SetModel(model);
    rangeObject->SetCamera(GetContext().camera);
    rangeObject->SetColor({ 1.0f, 0.83f, 0.04f, 0.34f });

    // 半径1の円を起動判定と同じ大きさにし、床と重ならない高さに置く。
    rangeObject->SetScale({ kGeneratorRangeRadius, 1.0f, kGeneratorRangeRadius });
    cg2Engine::Vector3 center = generator.rangeCenter;
    center.y += 0.05f;
    rangeObject->SetTranslate(center);
}

// 起動が完了するまで円の内側を塗り、床の模様は透かして見せる。
void GamePlayScene::DrawGeneratorRanges() {
    if (!player_ || player_->IsDead() || IsDemo()) {
        return;
    }

    for (const auto& generator : generators_) {
        if (generator.activation.GetState() == GeneratorActivation::State::kActive) {
            continue;
        }
        generator.rangeObject->UpdateTransform();
        generator.rangeObject->Draw();
    }
}

// 発電機の操作案内と起動進捗のゲージを描画する。
void GamePlayScene::DrawGeneratorUi() {
    if (generatorUiIndex_ < 0 || !player_ || player_->IsDead() ||
        (GetContext().isDebugMode && *GetContext().isDebugMode)) {
        return;
    }

    const auto& generator = generators_[generatorUiIndex_];
    const auto& activation = generator.activation;
    const auto state = activation.GetState();
    const auto& style = kGeneratorUiStyles[static_cast<size_t>(state)];
    // 起動途中で円から出た場合は、ゲージの上に再開方法を表示する。
    const bool isPaused = state == GeneratorActivation::State::kStarting &&
        GetGeneratorDistanceSqXZ(player_->GetWorldPosition(), generator.rangeCenter)
            > kGeneratorRangeRadiusSq;
    const float centerX = static_cast<float>(cg2Engine::WinApp::kClientWidth) * 0.5f;
    // 発電機の操作パネルと進捗ゲージの表示寸法。
    const float kGeneratorPanelBottomOffset = 150.0f;
    const float kGeneratorPanelWidth = 400.0f;
    const float kGeneratorLabelTopOffset = 10.0f;
    const float kGeneratorGaugeFrameTop = 66.0f;
    const float kGeneratorGaugeTop = 68.0f;
    const float kGeneratorGaugeWidth = 320.0f;
    const float kGeneratorGaugeHeight = 14.0f;
    const float kGeneratorGaugeFrameWidth = 324.0f;
    const float kGeneratorGaugeFrameHeight = 18.0f;

    const cg2Engine::Vector2 kGeneratorLabelSize{ 360.0f, 45.0f };

    const float topY = static_cast<float>(cg2Engine::WinApp::kClientHeight) - kGeneratorPanelBottomOffset;

    // 画面下中央に操作案内を表示し、起動を始めたらその下へメーターを出す
    GetContext().spriteCommon->CommonDrawSetting();
    generatorUiPanel_->SetPosition({ centerX - kGeneratorPanelWidth * 0.5f, topY });
    generatorUiPanel_->SetSize({ kGeneratorPanelWidth, style.panelHeight });
    generatorUiPanel_->Update();
    generatorUiPanel_->Draw();

    const float labelRow = isPaused ? kGeneratorPausedLabelRow : style.labelRow;
    generatorUiLabel_->SetTextureLeftTop({ 0.0f, labelRow * kGeneratorLabelTextureSize.y });
    generatorUiLabel_->SetPosition({ centerX - kGeneratorLabelSize.x * 0.5f, topY + kGeneratorLabelTopOffset });
    generatorUiLabel_->SetSize(kGeneratorLabelSize);
    generatorUiLabel_->SetColor(style.labelColor);
    generatorUiLabel_->Update();
    generatorUiLabel_->Draw();

    if (state != GeneratorActivation::State::kIdle) {
        // メーターは左から右へ伸び、起動完了時は満タンの緑色にする
        generatorGaugeFrame_->SetPosition({ centerX - kGeneratorGaugeFrameWidth * 0.5f, topY + kGeneratorGaugeFrameTop });
        generatorGaugeFrame_->SetSize({ kGeneratorGaugeFrameWidth, kGeneratorGaugeFrameHeight });
        generatorGaugeFrame_->Update();
        generatorGaugeFrame_->Draw();
        generatorGaugeBackground_->SetPosition({ centerX - kGeneratorGaugeWidth * 0.5f, topY + kGeneratorGaugeTop });
        generatorGaugeBackground_->SetSize({ kGeneratorGaugeWidth, kGeneratorGaugeHeight });
        generatorGaugeBackground_->Update();
        generatorGaugeBackground_->Draw();
        if (activation.GetProgress() > 0.0f) {
            generatorGaugeFill_->SetPosition({ centerX - kGeneratorGaugeWidth * 0.5f, topY + kGeneratorGaugeTop });
            generatorGaugeFill_->SetSize({ kGeneratorGaugeWidth * activation.GetProgress(), kGeneratorGaugeHeight });
            generatorGaugeFill_->SetColor(style.gaugeColor);
            generatorGaugeFill_->Update();
            generatorGaugeFill_->Draw();
        }
    }
}
