#include <cstdint>
#include "../../project/Game/Player/KnifeSwing.h"
#include "../../project/Engine/Animation/Skeleton.h"

#include <cassert>
#include <iostream>

int main() {
    const std::string directory = "project/Resources/player_modular";
    const auto names = cg2Engine::GetAnimationNames(directory, "Swat.gltf");
    const auto slash = std::find(names.begin(), names.end(), "Sword_Slash");
    assert(slash != names.end());
    cg2Engine::Animation animation = cg2Engine::LoadAnimationFile(directory, "Swat.gltf", static_cast<uint32_t>(slash - names.begin()));

    // 実際の振り抜きの姿勢を、ゲームの命中判定と同じ時刻に残す。
    const auto& wrist = animation.nodeAnimations.at("Wrist.R").rotate.keyframes;
    const cg2Engine::Quaternion originalContact = cg2Engine::CalculateValue(wrist, 0.383f);
    knifeSwing::Retime(animation);
    assert(animation.duration == knifeSwing::kDuration);
    assert(std::abs(cg2Engine::Dot(originalContact, cg2Engine::CalculateValue(wrist, knifeSwing::kImpactTime))) > 0.999f);

    // ゲームと同じ時計を進め、ためと戻しでは命中を出さず途中で一度だけ出す。
    knifeSwing::Playback playback;
    assert(!playback.IsActive() && !playback.Advance());
    playback.Start();
    std::int32_t contacts = 0;
    for (std::int32_t frame = 1; frame <= knifeSwing::kFrameCount + 5; ++frame) {
        if (playback.Advance()) {
            assert(frame == 19);
            ++contacts;
        }
    }
    assert(contacts == 1 && !playback.IsActive());
    assert(playback.GetTime() == knifeSwing::kDuration);
    playback.Start();
    assert(!playback.Advance());
    playback.Cancel();
    assert(!playback.IsActive() && !playback.Advance());

    // 上半身へ斬撃を重ねても、下半身に適用した歩きの姿勢を保つ。
    cg2Engine::Skeleton skeleton{};
    skeleton.joints.resize(2);
    skeleton.joints[0].name = "Wrist.R";
    skeleton.joints[1].name = "Foot.R";
    const auto& wristTrack = animation.nodeAnimations.at("Wrist.R");
    cg2Engine::Animation upperBody;
    upperBody.nodeAnimations["Wrist.R"] = wristTrack;
    const cg2Engine::Quaternion walkWrist{ 0, 0, 0, 1 };
    const cg2Engine::Vector3 walkFoot{ 0.1f, 0.2f, 0.3f };
    skeleton.joints[0].transform.rotate = walkWrist;
    skeleton.joints[1].transform.translate = walkFoot;
    assert(knifeSwing::GetPoseWeight(0.0f) == 0.0f);
    assert(knifeSwing::GetPoseWeight(knifeSwing::kImpactTime) == 1.0f);
    assert(knifeSwing::GetPoseWeight(knifeSwing::kDuration) == 0.0f);

    constexpr float kFadeTime = 0.10f;
    const float weight = knifeSwing::GetPoseWeight(kFadeTime);
    const auto expected = cg2Engine::Slerp(walkWrist, cg2Engine::CalculateValue(wrist, kFadeTime), weight);
    cg2Engine::ApplyAnimation(skeleton, upperBody, kFadeTime, weight);
    assert(std::abs(cg2Engine::Dot(skeleton.joints[0].transform.rotate, expected)) > 0.999f);
    const auto foot = skeleton.joints[1].transform.translate;
    assert(foot.x == walkFoot.x && foot.y == walkFoot.y && foot.z == walkFoot.z);

    std::cout << "Knife animation retiming, single impact, cancellation and pose layering: PASS\n";
}
