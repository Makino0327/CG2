#include "ModelCommon.h"

namespace cg2Engine {

void ModelCommon::Initialize(DirectXCommon* dxCommon, SrvManager* srvManager) {
    dxCommon_ = dxCommon;
    srvManager_ = srvManager;
}

} // cg2Engine 名前空間の終わり
