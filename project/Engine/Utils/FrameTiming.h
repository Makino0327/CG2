#pragma once
#include <cstdint>

namespace cg2Engine {

namespace frameTiming {
    // ゲームと演出の固定更新に使うフレームレートと、1フレームの秒数。
    inline constexpr std::int32_t kFramesPerSecond = 60;
    inline constexpr float kSecondsPerFrame = 1.0f / kFramesPerSecond;
}

} // cg2Engine 名前空間の終わり
