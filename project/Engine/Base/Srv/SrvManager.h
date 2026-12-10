#pragma once
#include "../DirectX/DirectXCommon.h"
#include <algorithm>
#include <cassert>
#include <vector>

namespace CG2Engine {

class SrvManager
{
public:
	// 初期化
	void Initialize(DirectXCommon* dxCommon);

	uint32_t Allocate();
	// 使い終わった番号を返し、次のAllocateで再利用する。
	// フレームの最後にGPUの完了を待つため、更新中に返した番号を同じフレームで使い回してよい。
	void Free(uint32_t index);

	bool CanAllocate() const;

	D3D12_CPU_DESCRIPTOR_HANDLE GetCPUDescriptorHandle(uint32_t index);
	D3D12_GPU_DESCRIPTOR_HANDLE GetGPUDescriptorHandle(uint32_t index);

	// === SRV生成（テクスチャ用）===
	void CreateSRVforTexture2D(
		uint32_t srvIndex,
		ID3D12Resource* pResource,
		const DirectX::TexMetadata& metadata);

	// === SRV生成（StructuredBuffer用）===
	void CreateSRVforStructuredBuffer(
		uint32_t srvIndex,
		ID3D12Resource* pResource,
		UINT numElements,
		UINT structureByteStride);

	void PreDraw();

	void SetGraphicsRootDescriptorTable(
		UINT RootParameterIndex, uint32_t srvIndex);

	ID3D12DescriptorHeap* GetDescriptorHeap() const { return descriptorHeap_.Get(); }

	void CreateSRVForRenderTexture(
		uint32_t srvIndex,
		ID3D12Resource* pResource,
		DXGI_FORMAT format);

	void CreateSRVForDepthTexture(
		uint32_t srvIndex,
		ID3D12Resource* pResource);

	// StructuredBuffer を UAV として使うための View を作る
	void CreateUAVforStructuredBuffer(
		uint32_t uavIndex,
		ID3D12Resource* pResource,
		UINT numElements,
		UINT structureByteStride);

private:
	DirectXCommon* directXCommon_ = nullptr;	

	// 最大SRV数 (最大テクスチャ枚数)
	static const uint32_t kMaxSRVCount_;
	// SRV用のでスクリプタサイズ
	uint32_t descriptorSize_;
	// デスクリプタヒープ
	Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> descriptorHeap_;

	// 次に使用するSRVインデックス
	uint32_t useIndex_ = 0;
	// 返却された番号。新しい番号より先に使う。
	std::vector<uint32_t> freeIndices_;

	
};

} // CG2Engine 名前空間の終わり
