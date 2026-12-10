#pragma once
#include "../../base/DirectX/DirectXCommon.h"
#include "../../base/srv/SrvManager.h"

namespace CG2Engine {

class Line3DCommon {
public:
    void Initialize(DirectXCommon* dxCommon, SrvManager* srvManager);

    // 深度テストを有効にすると、壁などの手前にある部分だけを描く。
    void CommonDrawSetting(bool depthTest = false);

    // DirectX共通を返す
    DirectXCommon* GetDxCommon() const { return dxCommon_; }

private:
    void CreateRootSignature();
    void CreateGraphicsPipelineState();

private:
    // DirectX共通
    DirectXCommon* dxCommon_ = nullptr;

    // SRV管理
    SrvManager* srvManager_ = nullptr;

    // ルートシグネチャ
    Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature_;

    // パイプラインステート
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pipelineState_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> depthTestPipelineState_;
};

} // CG2Engine 名前空間の終わり
