#include <cstdint>
#include "GamePlayScene.h"
#include "../../Engine/Utils/FrameTiming.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "../../Engine/Base/Offscreen/OffscreenRenderer.h"
#include "../../Engine/Particle/Particle.h"
#include "../../Engine/Utils/Logger.h"
#include "../../Game/Camera/Camera.h"
#include "../../Game/Collision/BodyContact.h"
#include "../../Game/Player/PlayerBullet.h"
#include "../../Game/Player/ShootingBloom.h"

namespace {
    // ナイフの斬撃の形と、グレネードの爆発で起こる画面の歪み。
    const float kSlashThinAxis = 0.28f;
    const float kSlashLongAxis = 1.95f;
    const float kGrenadeShockwaveDuration = 0.28f;
    const float kGrenadeShockwaveRadius = 0.22f;

    // ボス戦でプレイヤーが被弾した際のカメラ揺れ。
    const float kBossHitShakePower = 0.40f;
    const std::int32_t kBossHitShakeFrames = 12;

    // 一度の更新で接触を解消する反復回数の上限。
    const std::int32_t kBodyContactPassCount = 4;
}

// 近接攻撃の位置に縦または横の斬撃エフェクトを出す。
void GamePlayScene::EmitMeleeSlashEffect(const cg2Engine::Vector3& position) {
    if (!particleSystem_) {
        return;
    }

    static std::mt19937 sRandomEngine{ std::random_device{}() };
    std::uniform_int_distribution<std::int32_t> randomDirection(0, 1);
    const bool isVerticalSlash = randomDirection(sRandomEngine) == 0;
    const cg2Engine::Vector3 slashScale = isVerticalSlash
        ? cg2Engine::Vector3{ kSlashThinAxis, kSlashLongAxis, kSlashThinAxis }
        : cg2Engine::Vector3{ kSlashLongAxis, kSlashThinAxis, kSlashThinAxis };

    // エンジン側を変えず、縦長か横長かをランダムに切り替える
    particleSystem_->Emit(
        position,
        slashScale,
        { 0.0f, 0.0f, 0.0f },
        { 0.95f, 0.98f, 1.0f, 0.90f },
        0.11f);
}

// ナイフ攻撃の範囲を調べ、当たった敵や木箱にダメージを与える。
void GamePlayScene::UpdateMeleeAttack() {
    if (!player_ || player_->IsDead()) {
        return;
    }

    // 入力を押した時点ではなく、刃が正面を通ったフレームにだけ判定する。
    const auto impactDirection = player_->ConsumeKnifeImpactDirection();
    if (!impactDirection) { return; }
    const cg2Engine::Vector3& slashDirection = *impactDirection;
    const cg2Engine::Vector3 playerPosition = player_->GetWorldPosition();

    // 空振りではこれまで通り、斬撃範囲の中央の高さに表示する。
    const float normalMeleeEffectDistance = normalMeleeAttackRange_ * 0.5f;
    cg2Engine::Vector3 slashEffectPosition = {
        playerPosition.x + slashDirection.x * normalMeleeEffectDistance,
        playerPosition.y + 1.0f,
        playerPosition.z + slashDirection.z * normalMeleeEffectDistance
    };

    Enemy* normalMeleeHitTarget = nullptr;
    float nearestNormalHitForward = normalMeleeAttackRange_;
    constexpr float kNormalMeleeHalfWidth = 1.25f;

    for (auto& enemy : enemies_) {
        // 死んでいる敵には通常近接を当てない
        if (enemy->IsDead()) {
            continue;
        }

        const cg2Engine::Vector3 enemyPosition = enemy->GetWorldPosition();
        cg2Engine::Vector3 toEnemy = {
            enemyPosition.x - playerPosition.x,
            0.0f,
            enemyPosition.z - playerPosition.z
        };

        const float forwardDistance =
            toEnemy.x * slashDirection.x +
            toEnemy.z * slashDirection.z;
        if (forwardDistance < 0.0f || forwardDistance > normalMeleeAttackRange_) {
            continue;
        }

        const float sideX = toEnemy.x - slashDirection.x * forwardDistance;
        const float sideZ = toEnemy.z - slashDirection.z * forwardDistance;
        const float sideDistanceSq = sideX * sideX + sideZ * sideZ;
        if (sideDistanceSq > kNormalMeleeHalfWidth * kNormalMeleeHalfWidth) {
            continue;
        }

        // 斬撃の帯に入った一番手前の敵だけに1ダメージを与える
        if (forwardDistance <= nearestNormalHitForward) {
            nearestNormalHitForward = forwardDistance;
            normalMeleeHitTarget = enemy.get();
        }
    }

    if (normalMeleeHitTarget) {
        // 攻撃元に近い胴体の面を選び、白い斬撃と血しぶきを同じ面の外へ出す。
        const BoxCollider hitBox = normalMeleeHitTarget->GetBulletCollider();
        const cg2Engine::Vector3 attackSide{ playerPosition.x, hitBox.center.y + hitBox.halfSize.y * 0.35f,
            playerPosition.z };
        const SurfaceContact surface = Collision::GetBoxSurfaceContact(attackSide, hitBox,
            { -slashDirection.x, 0.0f, -slashDirection.z });
        slashEffectPosition = surface.Offset(0.45f);
        normalMeleeHitTarget->OnHit(surface, playerPosition);
    }
    EmitMeleeSlashEffect(slashEffectPosition);

    // 弾切れでも補給できるよう、近くで正面を向いて切れば木箱を壊せる。
    for (size_t index = 0; index < ammoCrates_.size(); ++index) {
        const auto& crate = ammoCrates_[index];
        if (crate.hp <= 0) { continue; }
        const float dx = crate.collider.center.x - playerPosition.x;
        const float dz = crate.collider.center.z - playerPosition.z;
        const float forward = dx * slashDirection.x + dz * slashDirection.z;
        const float side = std::abs(dx * slashDirection.z - dz * slashDirection.x);
        if (forward >= 0.0f && forward <= normalMeleeAttackRange_ + crate.collider.halfSize.z &&
            side <= kNormalMeleeHalfWidth + crate.collider.halfSize.x &&
            std::abs(crate.collider.center.y - playerPosition.y) <= crate.collider.halfSize.y + 1.0f) {
            DamageAmmoCrate(index, 2);
        }
    }
}

// 弾が発射された位置に画面を歪ませる衝撃波を出す。
void GamePlayScene::StartBulletShockwaves() {
    if (!player_ || !GetContext().camera || !GetContext().offscreenRenderer) {
        return;
    }

    // Playerが撃った弾の発射位置を受け取り、Scene側で画面UVへ変換する
    const std::vector<cg2Engine::Vector3> shotPositions =
        player_->ConsumeBulletShockwavePositions();

    for (const cg2Engine::Vector3& shotPosition : shotPositions) {
        cg2Engine::Vector2 shockwaveUV{};
        if (!TryConvertWorldToScreenUV(
            shotPosition,
            GetContext().camera->GetViewProjectionMatrix(),
            shockwaveUV)) {
            continue;
        }

        // 画面上の弾の発射位置を中心にポストエフェクトの歪みを始める
        // 銃の衝撃波は短い時間で広げて、前より速く見せる
        GetContext().offscreenRenderer->SetShockwaveDuration(ShootingBloom::kShotShockwaveSeconds);
        GetContext().offscreenRenderer->StartShockwave(shockwaveUV);
    }
}

// 手榴弾の爆発範囲を調べ、敵と木箱への効果や画面の衝撃波を処理する。
void GamePlayScene::CheckGrenadeExplosions() {
    if (!player_) {
        return;
    }

    // このフレームに発生した全爆発位置をPlayerから受け取る
    const std::vector<cg2Engine::Vector3> explosionPositions =
        player_->ConsumeGrenadeExplosions();
    const float explosionRadiusSq =
        grenadeExplosionRadius_ * grenadeExplosionRadius_;

    for (const cg2Engine::Vector3& explosionPosition : explosionPositions) {
        // グレネードの爆発位置を画面UVに変換して、大きめの衝撃波を出す
        if (GetContext().camera && GetContext().offscreenRenderer) {
            cg2Engine::Vector2 grenadeShockwaveUV{};
            if (TryConvertWorldToScreenUV(
                explosionPosition,
                GetContext().camera->GetViewProjectionMatrix(),
                grenadeShockwaveUV)) {
                // グレネードの衝撃波は通常時間に戻して、大きさだけ個別に変える
                GetContext().offscreenRenderer->SetShockwaveDuration(kGrenadeShockwaveDuration);
                GetContext().offscreenRenderer->StartShockwave(grenadeShockwaveUV, kGrenadeShockwaveRadius);
            }
        }

        for (auto& enemy : enemies_) {
            if (enemy->IsDead()) {
                continue;
            }

            const cg2Engine::Vector3 enemyPosition = enemy->GetWorldPosition();
            const float diffX = enemyPosition.x - explosionPosition.x;
            const float diffY = enemyPosition.y - explosionPosition.y;
            const float diffZ = enemyPosition.z - explosionPosition.z;
            const float distanceSq =
                diffX * diffX + diffY * diffY + diffZ * diffZ;

            // 爆発半径内なら残りHPに関係なく即死させる
            if (distanceSq <= explosionRadiusSq) {
                enemy->OnExplosionHit();
            }
        }
        // グレネードの爆発でも木箱を壊し、補給を取り出せるようにする。
        for (size_t index = 0; index < ammoCrates_.size(); ++index) {
            const auto& crate = ammoCrates_[index];
            if (crate.hp <= 0) { continue; }
            const cg2Engine::Vector3 nearest = Collision::ClosestPointOnBox(explosionPosition, crate.collider);
            const float dx = nearest.x - explosionPosition.x;
            const float dy = nearest.y - explosionPosition.y;
            const float dz = nearest.z - explosionPosition.z;
            if (dx * dx + dy * dy + dz * dz <= explosionRadiusSq) { DamageAmmoCrate(index, 2); }
        }
    }
}
// プレイヤーの被弾が成立したときに回数を記録し、画面の揺れとノイズを出す。
void GamePlayScene::ApplyPlayerDamage(const cg2Engine::Vector3& attackerPosition, float shakePower, std::int32_t shakeFrames) {
    // クリアデモは射撃と撃破の流れを毎周必ず再生できるようにする。
    if (demoMode_ == DemoMode::kClear) { return; }
    if (!player_ || !player_->OnHit(attackerPosition)) { return; }
    // 無敵時間で弾かれた接触は、被弾回数に加えない。
    ++runStats_.damageTakenCount;
    // 展示の確認ログには、通常攻撃で減った体力を残す。
    if (demoMode_ == DemoMode::kGameOver) { cg2Engine::logger::Log("[GameOverDemo] Enemy hit, HP: " + std::to_string(player_->GetHp())); }
    // 無敵時間で弾かれた接触では、画面エフェクトの時間を再開しない。
    if (followCamera_) { followCamera_->StartShake(shakePower,shakeFrames); }
    // ボス撃破までの戦闘中だけ被弾ノイズを出す。
    if (!completedRun_ && GetContext().offscreenRenderer) { GetContext().offscreenRenderer->StartDamageNoise(); }
}

// 敵との接触、銃弾の命中、ボスの攻撃を判定し、撃破後の処理を進める。
void GamePlayScene::CheckCollisions() {
    if (!player_) {
        return;
    }

    // テレポートでレベルを作り直したフレームは、古い敵や弾との判定を続けない
    if (!IsDemo() && CheckBossTeleport()) {
        return;
    }

    // 無敵時間中も接触補正を続け、複数の敵との重なりを反復して解消する。
    for (std::int32_t pass = 0; pass < kBodyContactPassCount; ++pass) {
        for (auto& enemy : enemies_) {
            if (enemy->IsDead() || player_->IsDead()) { continue; }
            SphereCollider playerCollider = player_->GetCollider();
            SphereCollider enemyCollider = enemy->GetCollider();
            if (!Collision::IsHit(playerCollider, enemyCollider)) { continue; }

            // 練習用の敵とひるみ中の敵からはダメージを受けず、重なりだけを解消する。
            if (!enemy->IsPassive() && !enemy->IsStaggering()) { ApplyPlayerDamage(enemyCollider.center); }
            bodyContact::Separate(playerCollider, enemyCollider, &wallColliders_, &floorColliders_);
            player_->SetPosition(playerCollider.center);
            enemy->SetPosition(enemyCollider.center);
        }
    }

    // 弾は読み取り専用で判定し、状態の変更はPlayerの専用関数へ任せる。
    for (size_t bulletIndex = 0; bulletIndex < player_->GetBulletCount(); ++bulletIndex) {
        const PlayerBullet* bullet = player_->GetBullet(bulletIndex);
        if (!bullet || bullet->IsDead()) { continue; }
        // 判定の選択規則も共通化し、通常の敵とボスを同じ入口へ渡す。
        BulletTargetQuery query(*bullet);
        for (auto& enemy : enemies_) { query.Consider(*enemy); }
        for (auto& boss : bosses_) { query.Consider(*boss); }
        IBulletTarget* hitTarget = query.GetTarget();
        float nearestTime = query.GetHitTime();
        size_t hitCrate = ammoCrates_.size();
        // 敵やボスより手前にある木箱へ最初に当たった弾だけを消費する。
        for (size_t index = 0; index < ammoCrates_.size(); ++index) {
            if (ammoCrates_[index].hp <= 0) { continue; }
            float hitTime = 0.0f;
            if (bullet->CheckHit(wallColliders_[ammoCrates_[index].wallColliderIndex], hitTime) &&
                ((!hitTarget && hitCrate == ammoCrates_.size()) || hitTime < nearestTime)) {
                nearestTime = hitTime;
                hitTarget = nullptr;
                hitCrate = index;
            }
        }
        if (hitTarget) {
            player_->ResolveBulletHit(bulletIndex, nearestTime, true);
            const BulletHitFeedback feedback = hitTarget->ApplyBulletHit(*bullet, nearestTime);
            if (feedback.defeatFocus) { bossDefeatFocus_ = *feedback.defeatFocus; }
        } else if (hitCrate < ammoCrates_.size()) {
            player_->ResolveBulletHit(bulletIndex, nearestTime, false);
            DamageAmmoCrate(hitCrate, 1);
        }
        // 敵に当たらなかった場合は壁への命中を確定し、軌跡を生成する。
        player_->FinishBulletUpdate(bulletIndex);
    }

    // 弾によるボス撃破を先に処理し、生きているボスの着地攻撃だけを当てる
    for (const auto& boss : bosses_) {
        if (!player_->IsDead() && boss->IsAttackHit(player_->GetCollider())) {
            // ボスの攻撃も、通常の被弾と同じノイズを使う。
            ApplyPlayerDamage(boss->GetCollider().center,kBossHitShakePower,kBossHitShakeFrames);
        }
    }

    // 銃・ナイフ・爆発のいずれで撃破しても、敵を削除する前にドロップを出す。
    if (demoMode_ != DemoMode::kGameOver) { UpdateAmmoDrops(); }

    UpdateEnemyCorpses();
}

void GamePlayScene::UpdateEnemyCorpses() {
    for (const auto& enemy : enemies_) {
        if (auto bloodPool = enemy->TakeCorpseBloodPool()) {
            enemyBloodPools_.push_back(std::move(bloodPool));
        }
    }

    // 死体の有無にかかわらず、床へ移した血だまりを広げる。
    constexpr float kDeltaTime = cg2Engine::frameTiming::kSecondsPerFrame;
    for (const auto& bloodPool : enemyBloodPools_) { bloodPool->Update(kDeltaTime); }

    // 血だまりをシーンに移してから、画面外に出た古い死体を削除する。
    std::erase_if(enemies_, [](const auto& enemy) { return enemy->IsReadyToRemove(); });
}

// 重なった敵同士を水平方向に押し戻す。
void GamePlayScene::ResolveEnemyOverlap() {
    for (size_t i = 0; i < enemies_.size(); ++i) {
        // 倒れた敵の位置は、敵同士の押し戻しで動かさない。
        if (enemies_[i]->IsDead()) { continue; }

        for (size_t j = i + 1; j < enemies_.size(); ++j) {
            if (enemies_[j]->IsDead()) { continue; }

            cg2Engine::Vector3 posA = enemies_[i]->GetWorldPosition();
            cg2Engine::Vector3 posB = enemies_[j]->GetWorldPosition();

            cg2Engine::Vector3 diff = {
                posB.x - posA.x,
                0.0f,
                posB.z - posA.z
            };

            float distanceSq = diff.x * diff.x + diff.z * diff.z;
            float radiusSum = enemies_[i]->GetBodyRadius() + enemies_[j]->GetBodyRadius();

            // 敵の中心が重なったときは、決めた軸で押し戻す。
            const float kEnemyContactEpsilonSquared = 0.0001f;

            if (distanceSq <= kEnemyContactEpsilonSquared) {
                diff = { 1.0f, 0.0f, 0.0f };
                distanceSq = 1.0f;
            }

            float distance = std::sqrt(distanceSq);

            if (distance < radiusSum) {
                float overlap = radiusSum - distance;

                cg2Engine::Vector3 push = {
                    diff.x / distance,
                    0.0f,
                    diff.z / distance
                };

                posA.x -= push.x * overlap * 0.5f;
                posA.z -= push.z * overlap * 0.5f;

                posB.x += push.x * overlap * 0.5f;
                posB.z += push.z * overlap * 0.5f;

                enemies_[i]->SetPosition(posA);
                enemies_[j]->SetPosition(posB);
            }
        }
    }
}
