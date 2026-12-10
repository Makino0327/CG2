#pragma once
#include <d3d12.h>
#include "../../base/DirectX/DirectXCommon.h"
#include "../../base/srv/SrvManager.h"

namespace CG2Engine {

class SpriteCommon
{
public:
	// 初期化
	void Initialize(DirectXCommon* dxCommon, SrvManager* srvManager);
	// 共通描画設定
	void CommonDrawSetting();


	// Getter
	DirectXCommon* GetDxCommon()const { return dxCommon_; }

private:
	// ルートシグネチャの作成
	void CreateRootSignature();
	// グラフィクスパイプラインの作成
	void CreateGraphicsPipelineState();

private:
	// 外からは GetDxCommon() で読むだけにする
	DirectXCommon* dxCommon_ = nullptr;
	// ルートシグネチャ
	Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature_;
	// グラフィクスパイプラインステート
	Microsoft::WRL::ComPtr<ID3D12PipelineState> pipelineState_;
	SrvManager* srvManager_ = nullptr;

};

} // CG2Engine 名前空間の終わり
