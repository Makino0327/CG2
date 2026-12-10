#include "Framework.h"
#include "../scene/BaseScene.h" // ★ここで完全型にする（Framework.h には入れない）

namespace CG2Engine {

void Framework::Run()
{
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

} // CG2Engine 名前空間の終わり
