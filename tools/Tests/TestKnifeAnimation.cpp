#include "../../project/game/player/KnifeSwing.h"
#include "../../project/engine/animation/Skeleton.h"

#include <cassert>
#include <iostream>

int main()
{
    const std::string directory = "project/Resources/player_modular";
    const auto names = CG2Engine::GetAnimationNames(directory, "Swat.gltf");
    const auto slash = std::find(names.begin(), names.end(), "Sword_Slash");
    assert(slash != names.end());
    CG2Engine::Animation animation = CG2Engine::LoadAnimationFile(directory, "Swat.gltf", static_cast<uint32_t>(slash - names.begin()));

    // 実際の振り抜きの姿勢を、ゲームの命中判定と同じ時刻に残す。
    const auto& wrist = animation.nodeAnimations.at("Wrist.R").rotate.keyframes;
    const CG2Engine::Quaternion originalContact = CG2Engine::CalculateValue(wrist, 0.383f);
    KnifeSwing::Retime(animation);
    assert(animation.duration == KnifeSwing::kDuration);
    assert(std::abs(CG2Engine::Dot(originalContact, CG2Engine::CalculateValue(wrist, KnifeSwing::kImpactTime))) > 0.999f);

    // ゲームと同じ時計を進め、ためと戻しでは命中を出さず途中で一度だけ出す。
    KnifeSwing::Playback playback;
    assert(!playback.IsActive() && !playback.Advance());
    playback.Start();
    int contacts = 0;
    for (int frame = 1; frame <= KnifeSwing::kFrameCount + 5; ++frame) {
        if (playback.Advance()) {
            assert(frame == 19);
            ++contacts;
        }
    }
    assert(contacts == 1 && !playback.IsActive());
    assert(playback.GetTime() == KnifeSwing::kDuration);
    playback.Start();
    assert(!playback.Advance());
    playback.Cancel();
    assert(!playback.IsActive() && !playback.Advance());

    // 上半身へ斬撃を重ねても、下半身に適用した歩きの姿勢を保つ。
    CG2Engine::Skeleton skeleton{};
    skeleton.joints.resize(2);
    skeleton.joints[0].name = "Wrist.R";
    skeleton.joints[1].name = "Foot.R";
    const auto& wristTrack = animation.nodeAnimations.at("Wrist.R");
    CG2Engine::Animation upperBody;
    upperBody.nodeAnimations["Wrist.R"] = wristTrack;
    const CG2Engine::Quaternion walkWrist{ 0, 0, 0, 1 };
    const CG2Engine::Vector3 walkFoot{ 0.1f, 0.2f, 0.3f };
    skeleton.joints[0].transform.rotate = walkWrist;
    skeleton.joints[1].transform.translate = walkFoot;
    assert(KnifeSwing::GetPoseWeight(0.0f) == 0.0f);
    assert(KnifeSwing::GetPoseWeight(KnifeSwing::kImpactTime) == 1.0f);
    assert(KnifeSwing::GetPoseWeight(KnifeSwing::kDuration) == 0.0f);

    constexpr float fadeTime = 0.10f;
    const float weight = KnifeSwing::GetPoseWeight(fadeTime);
    const auto expected = CG2Engine::Slerp(walkWrist, CG2Engine::CalculateValue(wrist, fadeTime), weight);
    CG2Engine::ApplyAnimation(skeleton, upperBody, fadeTime, weight);
    assert(std::abs(CG2Engine::Dot(skeleton.joints[0].transform.rotate, expected)) > 0.999f);
    const auto foot = skeleton.joints[1].transform.translate;
    assert(foot.x == walkFoot.x && foot.y == walkFoot.y && foot.z == walkFoot.z);

    std::cout << "Knife animation retiming, single impact, cancellation and pose layering: PASS\n";
}
