#pragma once
#include <cstdint>
#include <memory>
#include <vector>
#include <optional>
#include "../../Engine/Graphics3D/Object3d/Object3d.h"
#include "../../Engine/Math/Math.h"
#include "../Collision/Collision.h"
#include "../../Scene/LevelLoader.h"
namespace cg2Engine {
class Camera;
class Input;
class ParticleSystem;
} // cg2Engine 名前空間の終わり

class PlayerBullet {
public:
    // 読み込み中に描画用リソースを準備し、再発射時には作り直さない。
    void PrepareResources(cg2Engine::Object3dCommon* object3dCommon);
    // 狙い位置の選択と実際の命中判定で、同じ弾の半径を使う。
    static constexpr float kColliderRadius = 0.4f;
    void Initialize(
        cg2Engine::Object3dCommon* object3dCommon,
        const cg2Engine::Vector3& position,
        const cg2Engine::Vector3& velocity,
        const std::vector<LevelColliderData>* wallColliders,
        cg2Engine::ParticleSystem* particleSystem,
        std::optional<float> flightHeight = std::nullopt,
        size_t shotNumber = 0);

    // 敵の判定がある場合は、命中先が決まるまで軌跡と壁の命中演出を待つ。
    void Update(bool deferEffects = false);
    void FinishUpdate();
    void Draw();

    // 弾の当たり判定を返す
    SphereCollider GetCollider() const;

    // 弾が何かに当たった時に消す
    void OnHit(float hitTime = 1.0f);

    // このフレームの移動区間全体で敵への命中を判定する。
    bool CheckHit(const SphereCollider& target, float& hitTime) const;
    // 壊せる木箱は壁と同じ計算で調べ、自分の壁判定に弾かれないようにする。
    bool CheckHit(const LevelColliderData& target, float& hitTime) const;
    // 通常敵の箱にも、同じ移動区間で当たり判定を行う。
    bool CheckHit(const BoxCollider& target, float& hitTime) const;
    // 敵の移動前の位置も使い、追いかけながら撃つ場合の接触を見逃さない。
    bool CheckHit(const BoxCollider& target, const cg2Engine::Vector3& previousCenter, float& hitTime) const;

    bool IsDead() const { return isDead_; }

    // 同じ発砲で出た弾には、同じ番号を付けて命中率の集計に使う。
    void SetShotNumber(size_t number) { shotNumber_ = number; }
    size_t GetShotNumber() const { return shotNumber_; }

    // 命中エフェクトへ弾の進行方向を渡すため速度を返す
    const cg2Engine::Vector3& GetVelocity() const { return velocity_; }
    // 命中した敵が、弾の飛んできた側を向くために使う。
    const cg2Engine::Vector3& GetLaunchPosition() const { return launchPosition_; }

    // 画面上のマウスから、カメラの手前と奥を結ぶ線を取得する。
    static bool GetMouseRay(cg2Engine::Camera* camera, cg2Engine::Input* input, cg2Engine::Vector3& start, cg2Engine::Vector3& end);

    // プレイヤーの向きと近距離の射撃判定で、同じ地面上のマウス位置を共有する。
    static cg2Engine::Vector3 GetMousePositionOnGround(cg2Engine::Camera* camera, cg2Engine::Input* input);

    static cg2Engine::Vector3 CalcDirectionToMouseGround(
        const cg2Engine::Vector3& startPosition,
        cg2Engine::Camera* camera,
        cg2Engine::Input* input);

    // プレイヤーの中心も使い、近くを狙った時の発射方向を安定させる。
    static cg2Engine::Vector3 CalcDirectionToMouseAtHeight(
        const cg2Engine::Vector3& startPosition,
        const cg2Engine::Vector3& playerPosition,
        cg2Engine::Camera* camera,
        cg2Engine::Input* input,
        float targetHeight);

private:
    // 床ではなく、弾が狙う高さの平面へマウス位置を投影する。
    static cg2Engine::Vector3 GetMousePositionOnPlane(cg2Engine::Camera* camera, cg2Engine::Input* input, float height);

    // 1フレームの移動区間へ、少し小さくした多層の発光粒子を並べる。
    void EmitTrail(const cg2Engine::Vector3& start, const cg2Engine::Vector3& end);

    // 弾の周囲へ短時間で消える火花を生成する
    void EmitSparks();

    // 壁の命中演出は、手前の敵に当たらなかった場合だけ生成する。
    void EmitWallImpact();

private:
    std::unique_ptr<cg2Engine::Object3d> object_;
    cg2Engine::Object3dCommon* resourceCommon_ = nullptr; // 異なる描画環境へ移る場合だけ作り直す。
    size_t shotNumber_ = 0;

    // 弾が通過した位置へ軌跡を生成する共有パーティクルシステム
    cg2Engine::ParticleSystem* particleSystem_ = nullptr;

    // 火花の生成間隔を管理するフレームカウンター
    std::int32_t sparkFrame_ = 0;

    // 弾の位置
    cg2Engine::Vector3 position_ = { 0.0f, 0.0f, 0.0f };
    cg2Engine::Vector3 launchPosition_{}; // 発射位置はプールで再利用するたびに更新する。
    // 前の位置を残し、当たり判定と軌跡で同じ移動区間を使う。
    cg2Engine::Vector3 previousPosition_ = { 0.0f, 0.0f, 0.0f };
    // 壁で止まる前の終点と時刻を保存し、敵と壁を同じ時間軸で比べる。
    cg2Engine::Vector3 movementEnd_ = { 0.0f, 0.0f, 0.0f };
    float wallHitTime_ = 1.0f;
    SurfaceContact wallImpactSurface_{}; // 敵との命中順を確定するまで、壁の命中面を保存する。
    // 壁への命中と軌跡は、敵の判定が終わった後に一度だけ確定する。
    bool wallHitPending_ = false;
    bool effectsPending_ = false;

    // 弾の速度
    cg2Engine::Vector3 velocity_ = { 0.0f, 0.0f, 0.0f };
    // 狙う高さへ到達した後は、この高さを保って進む。床の下へ弾を落とさない。
    std::optional<float> flightHeight_;

    // 弾の大きさ
    cg2Engine::Vector3 scale_ = { 0.5f, 0.5f, 0.5f };

    // 弾の当たり判定半径
    float colliderRadius_ = kColliderRadius;

    // 生存フレーム
    // 飛行を打ち切るまでのフレーム数。再利用時も同じ寿命へ戻す。
    static constexpr std::int32_t kLifetimeFrames = 120;
    std::int32_t lifeTime_ = kLifetimeFrames;

    // 消すかどうか
    bool isDead_ = false;

    // 弾が参照するマップ情報
    const std::vector<LevelColliderData>* wallColliders_ = nullptr;

    // 1マスの大きさ
};
