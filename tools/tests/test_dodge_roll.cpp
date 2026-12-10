#include "../../project/game/player/DodgeRoll.h"
#include "../../project/engine/animation/Skeleton.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <iostream>

namespace {
    // 立った姿勢から見た Body の回転の軸を返す（転がる向きの確認用）。
    CG2Engine::Vector3 RollAxis(const CG2Engine::Animation& animation, float time)
    {
        const auto& keys = animation.nodeAnimations.at("Body").rotate.keyframes;
        const CG2Engine::Quaternion rest = CG2Engine::CalculateValue(keys, 0.0f);
        const CG2Engine::Quaternion now = CG2Engine::CalculateValue(keys, time);
        // now * inverse(rest) のベクトル部分。単位クォータニオンの逆は共役。
        const CG2Engine::Quaternion inv{ -rest.x, -rest.y, -rest.z, rest.w };
        const CG2Engine::Vector3 axis{
            now.w * inv.x + now.x * inv.w + now.y * inv.z - now.z * inv.y,
            now.w * inv.y - now.x * inv.z + now.y * inv.w + now.z * inv.x,
            now.w * inv.z + now.x * inv.y - now.y * inv.x + now.z * inv.w };
        const float length = std::sqrt(axis.x * axis.x + axis.y * axis.y + axis.z * axis.z);
        return { axis.x / length, axis.y / length, axis.z / length };
    }
}

int main()
{
    // ゲームと同じローダーで4方向の転がりを読み、回避の長さへ縮める。
    const std::string directory = "project/Resources/player_modular";
    const auto names = CG2Engine::GetAnimationNames(directory, "SwatRoll.gltf");
    assert(names.size() == 4 && names[0] == "Roll_Forward" && names[1] == "Roll_Back" &&
        names[2] == "Roll_Left" && names[3] == "Roll_Right");
    CG2Engine::Animation rolls[4];
    for (uint32_t i = 0; i < 4; ++i) {
        rolls[i] = CG2Engine::LoadAnimationFile(directory, "SwatRoll.gltf", i);
        assert(std::abs(rolls[i].duration - DodgeRoll::kSourceDuration) < 0.01f);
        DodgeRoll::Retime(rolls[i]);
        assert(std::abs(rolls[i].duration - DodgeRoll::kDuration) < 0.01f);
        assert(!rolls[i].nodeAnimations.at("Foot.L").translate.keyframes.empty());
    }

    // 前後の転がりは体の左右の軸、横の転がりは前後の軸まわりに回る。
    const float middle = 12.0f / DodgeRoll::kFramesPerSecond;
    const CG2Engine::Vector3 forwardAxis = RollAxis(rolls[0], middle);
    const CG2Engine::Vector3 backAxis = RollAxis(rolls[1], middle);
    const CG2Engine::Vector3 leftAxis = RollAxis(rolls[2], middle);
    const CG2Engine::Vector3 rightAxis = RollAxis(rolls[3], middle);
    assert(std::abs(forwardAxis.x) > 0.9f && std::abs(backAxis.x) > 0.9f);
    assert(forwardAxis.x * backAxis.x < 0.0f);
    assert(std::abs(leftAxis.z) > 0.9f && std::abs(rightAxis.z) > 0.9f);
    assert(leftAxis.z * rightAxis.z < 0.0f);

    // 体が一番低くなる（床を転がる）瞬間は、無敵時間の中に入っている。
    const auto& body = rolls[0].nodeAnimations.at("Body").translate.keyframes;
    int lowestFrame = 0;
    float lowestHeight = 1e9f;
    for (int frame = 0; frame < DodgeRoll::kFrameCount; ++frame) {
        const float height = CG2Engine::CalculateValue(body, frame / DodgeRoll::kFramesPerSecond).y;
        if (height < lowestHeight) { lowestHeight = height; lowestFrame = frame; }
    }
    assert(DodgeRoll::IsInvincible(lowestFrame));
    assert(!DodgeRoll::IsInvincible(0) && !DodgeRoll::IsInvincible(DodgeRoll::kFrameCount - 1));

    // 移動方向と体の向きから転がりの種類を選び、向き直した後も同じ種類のまま移動方向へ正確に合う。
    assert(DodgeRoll::Classify(1.0f, 0.2f) == DodgeRoll::Direction::Forward);
    assert(DodgeRoll::Classify(-1.0f, 0.2f) == DodgeRoll::Direction::Back);
    assert(DodgeRoll::Classify(0.2f, -1.0f) == DodgeRoll::Direction::Left);
    assert(DodgeRoll::Classify(0.2f, 1.0f) == DodgeRoll::Direction::Right);
    for (float moveYaw : { 0.0f, 0.7f, -2.4f, 3.0f }) {
        const CG2Engine::Vector3 move{ std::sin(moveYaw), 0.0f, std::cos(moveYaw) };
        for (auto type : { DodgeRoll::Direction::Forward, DodgeRoll::Direction::Back,
                DodgeRoll::Direction::Left, DodgeRoll::Direction::Right }) {
            const float yaw = DodgeRoll::GetBodyYaw(moveYaw, type);
            const float forward = move.x * std::sin(yaw) + move.z * std::cos(yaw);
            const float right = move.x * std::cos(yaw) - move.z * std::sin(yaw);
            assert(DodgeRoll::Classify(forward, right) == type);
            assert(std::abs(std::abs(forward) + std::abs(right) - 1.0f) < 0.001f);
        }
    }

    // 1フレームずつ進め、移動距離・無敵フレーム数・終了を確認する。
    DodgeRoll::Playback playback;
    assert(!playback.IsActive() && playback.Advance() == 0.0f && !playback.IsInvincible());
    playback.Start();
    float distance = 0.0f;
    int invincibleFrames = 0;
    int frames = 0;
    while (playback.IsActive()) {
        if (playback.IsInvincible()) { ++invincibleFrames; }
        const float step = playback.Advance();
        assert(step >= 0.0f && step <= DodgeRoll::kPeakSpeed);
        distance += step;
        ++frames;
    }
    assert(frames == DodgeRoll::kFrameCount);
    assert(invincibleFrames == DodgeRoll::kInvincibleEndFrame - DodgeRoll::kInvincibleStartFrame);
    // 走り（毎フレーム0.2）で同じ時間に進む距離より短く、近すぎない距離で止まる。
    assert(distance > 4.5f && distance < 0.2f * DodgeRoll::kFrameCount);
    assert(DodgeRoll::GetSpeed(DodgeRoll::kFrameCount - 1) < 0.01f);

    // 途中で打ち切ると、それ以降は動かず無敵にもならない。
    playback.Start();
    playback.Advance();
    playback.Cancel();
    assert(!playback.IsActive() && playback.Advance() == 0.0f && !playback.IsInvincible());

    std::cout << "PASS: 4-direction roll clips and selection, travel " << distance
              << ", invincibility window and cancellation\n";
    return 0;
}
