#pragma once

#include "../../engine/animation/Animation.h"
#include "../../engine/animation/Skeleton.h"

#include <optional>
#include <string_view>

// 指定した骨（例: "Abdomen"）より先の骨だけを残す。
// 射撃の反動や被弾を上半身だけに重ね、足運びの動きを残すために使う。
inline void KeepAnimationBranch(CG2Engine::Animation& animation, const CG2Engine::Skeleton& skeleton, const std::string_view& root)
{
    // 削除判定で基準となる骨の名前を参照する。
    std::erase_if(animation.nodeAnimations, [&skeleton, &root](const auto& node) {
        const auto found = skeleton.jointMap.find(node.first);
        if (found == skeleton.jointMap.end()) { return true; }
        std::optional<int32_t> joint = found->second;
        while (joint) {
            if (skeleton.joints[*joint].name == root) { return false; }
            joint = skeleton.joints[*joint].parent;
        }
        return true;
    });
}
