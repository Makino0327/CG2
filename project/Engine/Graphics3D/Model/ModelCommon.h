#pragma once
#include "../Object3d/Object3dCommon.h"
#include "../../Base/DirectX/DirectXCommon.h"

namespace cg2Engine {

class SrvManager;

class ModelCommon {
public:
	// 初期化
	void Initialize(DirectXCommon* dxCommon, SrvManager* srvManager);

	SrvManager* GetSrvManager() const { return srvManager_; }


private:
	// 
	DirectXCommon* dxCommon_;
	SrvManager* srvManager_ = nullptr;

public:
	// ゲッター
	DirectXCommon* GetDxCommon() const { return dxCommon_; }
	
};

} // cg2Engine 名前空間の終わり
