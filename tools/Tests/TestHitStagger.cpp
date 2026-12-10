#include <cstdint>
#include "../../project/Game/Common/HitStagger.h"

#include <cassert>
#include <iostream>
#include <numbers>

int main() {
    HitStagger first;
    HitStagger second;
    assert(!first.IsActive() && !first.Update());

    // 攻撃が当たったフレームから接触判定を止め、攻撃元の方角を計算する。
    const cg2Engine::Vector3 enemyPosition{ 3.0f, 1.0f, 4.0f };
    first.Start({ 5.0f, 2.0f, 4.0f }, 10);
    assert(first.IsActive());
    assert(std::abs(first.GetFacingYaw(enemyPosition, 0.0f) - std::numbers::pi_v<float> / 2.0f) < 0.0001f);
    assert(first.Update());
    assert(!second.IsActive());

    // 続けて命中すると新しい攻撃元へ向き、停止期間だけを取り直す。
    first.Start({ 3.0f, 2.0f, 1.0f }, 10);
    assert(std::abs(first.GetFacingYaw(enemyPosition, 0.0f) - std::numbers::pi_v<float>) < 0.0001f);
    for (std::int32_t frame = 0; frame < 10; ++frame) {
        assert(first.Update() && first.IsActive());
    }
    assert(!first.Update() && !first.IsActive());

    // 同じ水平位置からの命中でも、向きが急に変わらず所定のフレームで動き出す。
    second.Start({ 3.0f, 7.0f, 4.0f }, 5);
    assert(second.GetFacingYaw(enemyPosition, 0.75f) == 0.75f);
    for (std::int32_t frame = 0; frame < 5; ++frame) { assert(second.Update()); }
    assert(!second.Update());
    assert(!first.IsActive());
    std::cout << "Hit facing, stagger duration, repeat hit and independent enemies: PASS\n";
}
