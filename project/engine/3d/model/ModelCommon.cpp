#include "ModelCommon.h"

namespace CG2Engine {

void ModelCommon::Initialize(DirectXCommon* dxCommon, SrvManager* srvManager)
{
    dxCommon_ = dxCommon;
    srvManager_ = srvManager;
}

} // CG2Engine 名前空間の終わり
