#include "../../project/game/player/ShotgunPump.h"
#include "../../project/engine/animation/Animation.h"

#include <cassert>
#include <cmath>
#include <iostream>

static float QuaternionSimilarity(const CG2Engine::Quaternion& a, const CG2Engine::Quaternion& b)
{
    return std::abs(a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w);
}

int main()
{
    // ゲームと同じローダーで読み、構えと発砲の2本がそろっていることを確認する。
    const std::string directory = "project/Resources/player_modular";
    const auto names = CG2Engine::GetAnimationNames(directory, "SwatShotgun.gltf");
    assert(names.size() == 2 && names[0] == "Shotgun_Aim" && names[1] == "Shotgun_Shoot");
    const CG2Engine::Animation aim = CG2Engine::LoadAnimationFile(directory, "SwatShotgun.gltf", 0);
    const CG2Engine::Animation shot = CG2Engine::LoadAnimationFile(directory, "SwatShotgun.gltf", 1);
    // ポンプの表示時間は、骨のアニメーションと同じ長さにする。
    assert(std::abs(shot.duration - ShotgunPump::kDuration) < 0.001f);
    for (const char* name : { "Wrist.L", "Wrist.R", "LowerArm.L", "UpperArm.L", "Chest" }) {
        assert(!aim.nodeAnimations.at(name).rotate.keyframes.empty());
        assert(!shot.nodeAnimations.at(name).rotate.keyframes.empty());
    }

    // ポンプを引き切った時刻には左腕が構えから動き、終わりには構えへ戻る。
    const auto& elbow = shot.nodeAnimations.at("LowerArm.L").rotate.keyframes;
    const CG2Engine::Quaternion ready = CG2Engine::CalculateValue(aim.nodeAnimations.at("LowerArm.L").rotate.keyframes, 0.0f);
    assert(QuaternionSimilarity(CG2Engine::CalculateValue(elbow, 0.34f), ready) < 0.999f);
    assert(QuaternionSimilarity(CG2Engine::CalculateValue(elbow, ShotgunPump::kDuration), ready) > 0.9999f);

    // ポンプの移動量は前→引き切り→前の順に変わる。
    assert(ShotgunPump::GetPumpAmount(0.0f) == 0.0f);
    assert(ShotgunPump::GetPumpAmount(0.10f) == 0.0f);
    assert(ShotgunPump::GetPumpAmount(ShotgunPump::kShellEjectTime) == 1.0f);
    assert(ShotgunPump::GetPumpAmount(ShotgunPump::kDuration) == 0.0f);

    // 1/60秒ずつ進め、排莢は引き切った後に一度だけ起きる。
    ShotgunPump::Playback playback;
    assert(!playback.IsActive() && !playback.Advance() && playback.GetPumpAmount() == 0.0f);
    playback.Start();
    int ejects = 0;
    for (int frame = 1; frame <= 60; ++frame) {
        if (playback.Advance()) {
            ++ejects;
            assert(playback.GetPumpAmount() == 1.0f);
        }
    }
    assert(ejects == 1 && !playback.IsActive() && playback.GetPumpAmount() == 0.0f);

    std::cout << "PASS: shotgun aim/shoot clips, pump timing and single shell ejection\n";
    return 0;
}
