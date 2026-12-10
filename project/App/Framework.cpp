#include "Framework.h"
#include "../Scene/BaseScene.h" // ★ここで完全型にする（Framework.h には入れない）

namespace cg2Engine {

void Framework::Run() {
    Initialize();

    while (true) {
        Update();

        if (IsEndRequest()) {
            break;
        }

        Draw();
    }

    Finalize();
}

} // cg2Engine 名前空間の終わり
