#pragma once

#include "../../engine/3d/obj3d/Object3d.h"
#include "../../engine/math/Math.h"

// 右手首に取り付ける長物（アサルトライフル・ショットガン）の配置と銃口。
// 本編のプレイヤーとタイトルの自動射撃で同じ値を使い、見た目と発射位置をそろえる。
namespace HeldWeapon {
    struct Spec {
        const char* model;
        // 右手首の骨から見た銃の変換（tools/blender の build_*_animations.py が出力した値）。
        CG2Engine::Matrix4x4 gripLocal;
        // ゲーム内のローカル座標での銃口の中心（ゲーム内では -Z が前方）。
        float muzzleY;
        float muzzleZ;
    };

    // 構えデータに合わせ、0.70倍のモデルのグリップを右手のひらへ置く。
    inline constexpr Spec kAssaultRifle{
        "assault_rifle/assault_rifle.obj",
        {{
            { 0.0222324f, -0.0153720f, -0.6994780f, 0.0f },
            { 0.6988902f, 0.0330265f, 0.0214880f, 0.0f },
            { 0.0325299f, -0.6990514f, 0.0163966f, 0.0f },
            { 0.0031582f, 0.0918982f, -0.0159297f, 1.0f },
        }},
        0.173f, -0.731f,
    };

    // tools/blender/build_shotgun_animations.py の出力。0.66倍のモデルのグリップを右手のひらへ置く。
    inline constexpr Spec kShotgun{
        "shotgun/shotgun.obj",
        {{
            { 0.0209620f, -0.0144936f, -0.6595078f, 0.0f },
            { 0.6589537f, 0.0311392f, 0.0202601f, 0.0f },
            { 0.0306711f, -0.6591057f, 0.0154596f, 0.0f },
            { 0.0031582f, 0.0918982f, -0.0159297f, 1.0f },
        }},
        0.195f, -0.740f,
    };
    // 発砲後に前後させるポンプ。本体と同じ原点で、同じ行列に重ねて描く。
    inline constexpr char kShotgunPumpModel[] = "shotgun/shotgun_pump.obj";

    // 骨の姿勢と体の描画行列から、銃の描画行列を求める。
    inline CG2Engine::Matrix4x4 GetWorldMatrix(const CG2Engine::Object3d& body, int32_t wristJoint, const Spec& spec)
    {
        const auto& wrist = body.GetSkeleton().joints[wristJoint];
        return CG2Engine::Multiply(spec.gripLocal, CG2Engine::Multiply(wrist.skeletonSpaceMatrix, body.GetWorldMatrix()));
    }

    // 銃口の中心から発射炎の分だけ前へ出した位置を返す。
    inline CG2Engine::Vector3 GetMuzzlePosition(const CG2Engine::Matrix4x4& weapon, const Spec& spec)
    {
        const CG2Engine::Vector3 forward = CG2Engine::Normalize(CG2Engine::Vector3{ -weapon.m[2][0], -weapon.m[2][1], -weapon.m[2][2] });
        return {
            weapon.m[3][0] + spec.muzzleY * weapon.m[1][0] + spec.muzzleZ * weapon.m[2][0] + forward.x * 0.03f,
            weapon.m[3][1] + spec.muzzleY * weapon.m[1][1] + spec.muzzleZ * weapon.m[2][1] + forward.y * 0.03f,
            weapon.m[3][2] + spec.muzzleY * weapon.m[1][2] + spec.muzzleZ * weapon.m[2][2] + forward.z * 0.03f,
        };
    }

    // ポンプを引いた量（0〜1）と移動量から、ポンプの描画行列を求める。ゲーム内では +Z が手前。
    inline CG2Engine::Matrix4x4 GetPumpMatrix(const CG2Engine::Matrix4x4& shotgun, float slide)
    {
        return CG2Engine::Multiply(CG2Engine::MakeTranslateMatrix({ 0.0f, 0.0f, slide }), shotgun);
    }
}
