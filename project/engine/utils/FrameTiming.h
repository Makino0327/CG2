#pragma once

namespace FrameTiming {
    // ゲームと演出の固定更新に使うフレームレートと、1フレームの秒数。
    inline constexpr int kFramesPerSecond = 60;
    inline constexpr float kSecondsPerFrame = 1.0f / kFramesPerSecond;
}
