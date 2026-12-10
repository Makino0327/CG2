#pragma once
#include "../../engine/math/Math.h"
#include "../collision/Collision.h"
#include <cmath>
#include <vector>

namespace BulletAimDetail {
    // 銃口と目標が近すぎるときの正規化を避けるための距離。
    inline constexpr float kMinDirectionLength = 0.0001f;
}

// マウスの線または弾の射線が最初に触れる敵の表面と、胴体の中心を返す。
inline bool FindBulletAimTarget(const CG2Engine::Vector3& rayStart, const CG2Engine::Vector3& rayEnd,
    const std::vector<BoxCollider>& boxes, const std::vector<SphereCollider>& spheres,
    CG2Engine::Vector3& target, float& nearestTime, CG2Engine::Vector3* bodyCenter = nullptr, float radius = 0.0f)
{
    nearestTime = 1.0f;
    bool found = false;
    CG2Engine::Vector3 selectedCenter{};
    for (const BoxCollider& box : boxes) {
        float time = 0.0f;
        if (Collision::SweepSphereBox(rayStart, rayEnd, radius, box, time) && time <= nearestTime) {
            nearestTime = time;
            selectedCenter = box.center;
            found = true;
        }
    }
    for (const SphereCollider& sphere : spheres) {
        float time = 0.0f;
        if (Collision::SweepSphere(rayStart, rayEnd, radius, sphere, time) && time <= nearestTime) {
            nearestTime = time;
            selectedCenter = sphere.center;
            found = true;
        }
    }
    if (found) {
        if (bodyCenter) { *bodyCenter = selectedCenter; }
        target = { rayStart.x+(rayEnd.x-rayStart.x)*nearestTime,
            rayStart.y+(rayEnd.y-rayStart.y)*nearestTime,
            rayStart.z+(rayEnd.z-rayStart.z)*nearestTime };
    }
    return found;
}

// 敵を直接狙っている場合は、敵が銃口より手前でも狙い位置を遠ざけない。
inline CG2Engine::Vector3 CalculateDirectBulletAimDirection(const CG2Engine::Vector3& muzzle, const CG2Engine::Vector3& target)
{
    const CG2Engine::Vector3 direction{ target.x-muzzle.x, target.y-muzzle.y, target.z-muzzle.z };
    const float length = std::sqrt(direction.x*direction.x+direction.y*direction.y+direction.z*direction.z);
    if (length <= BulletAimDetail::kMinDirectionLength) { return { 0, 0, 0 }; }
    return { direction.x/length, direction.y/length, direction.z/length };
}

// 狙う高さへ投影した目標を使い、近い敵の上へ弾が通り抜けない方向を求める。
inline CG2Engine::Vector3 CalculateBulletAimDirection(const CG2Engine::Vector3& muzzle, const CG2Engine::Vector3& player,
    const CG2Engine::Vector3& target, float targetHeight)
{
    const float dx = target.x-player.x, dz = target.z-player.z;
    const float targetDistance = std::sqrt(dx*dx+dz*dz);
    if (targetDistance <= BulletAimDetail::kMinDirectionLength) { return { 0, 0, 0 }; }
    const float muzzleX = muzzle.x-player.x, muzzleZ = muzzle.z-player.z;
    const float muzzleDistance = std::sqrt(muzzleX*muzzleX+muzzleZ*muzzleZ);
    // 目標を大きく遠ざけず、銃口より後ろへ撃たないための最小限の余白だけ取る。
    constexpr float kMuzzleClearance = 0.10f;
    const float minimumDistance = muzzleDistance+kMuzzleClearance;
    // 近すぎる場合は、補正に使う水平座標だけを更新する。
    float targetX = target.x;
    float targetZ = target.z;
    if (targetDistance < minimumDistance) {
        targetX = player.x+dx/targetDistance*minimumDistance;
        targetZ = player.z+dz/targetDistance*minimumDistance;
    }
    const CG2Engine::Vector3 direction{ targetX-muzzle.x, targetHeight-muzzle.y, targetZ-muzzle.z };
    const float length = std::sqrt(direction.x*direction.x+direction.y*direction.y+direction.z*direction.z);
    if (length <= BulletAimDetail::kMinDirectionLength) { return { 0, 0, 0 }; }
    return { direction.x/length, direction.y/length, direction.z/length };
}
