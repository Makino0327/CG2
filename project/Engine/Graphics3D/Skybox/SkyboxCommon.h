#pragma once
#include <d3d12.h>
#include <wrl.h>
#include "../../Base/DirectX/DirectXCommon.h"
#include "../../../Game/Camera/Camera.h"
#include "../../Base/Srv/SrvManager.h"

namespace cg2Engine {

class SkyboxCommon {
public:
    void Initialize(DirectXCommon* dxCommon, SrvManager* srvManager);

    void CommonDrawSetting();

    DirectXCommon* GetDxCommon() const { return dxCommon_; }

    void SetDefaultCamera(Camera* camera) { defaultCamera_ = camera; }
    Camera* GetDefaultCamera() const { return defaultCamera_; }

private:
    void CreateRootSignature();
    void CreateGraphicsPipelineState();

private:
    DirectXCommon* dxCommon_ = nullptr;

    Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pipelineState_;

    Camera* defaultCamera_ = nullptr;

    SrvManager* srvManager_ = nullptr;

};

} // cg2Engine 名前空間の終わり
