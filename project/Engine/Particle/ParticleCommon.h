#pragma once
#include <d3d12.h>
#include "../Base/DirectX/DirectXCommon.h"
#include "../Base/Srv/SrvManager.h"

namespace cg2Engine {

// パーティクル描画で使用する合成方式
enum class ParticleBlendMode {
	kAdditive,
	kAlpha,
};

// コンピュート処理ごとにルートシグネチャとコマンドが使うスロットを揃える。
namespace particleInitializeBinding {
    enum Slot : uint32_t { kParticles, kFreeListIndex, kFreeList, kSlotCount };
}

namespace particleEmitBinding {
    enum Slot : uint32_t { kEmitter, kFrame, kParticles, kFreeListIndex, kFreeList, kSlotCount };
}

namespace particleUpdateBinding {
    enum Slot : uint32_t { kFrame, kParticles, kFreeListIndex, kFreeList, kSlotCount };
}

class ParticleCommon {
public:
	void Initialize(DirectXCommon* dxCommon, SrvManager* srvManager);
	void CommonDrawSetting(ParticleBlendMode blendMode = ParticleBlendMode::kAdditive);
	// 個別指定した光を、浮動小数点のBloom用画像へ加算する描画設定。
	void CommonBloomDrawSetting();

	DirectXCommon* GetDxCommon() const { return dxCommon_; }
	// Particle 初期化用 ComputeShader の設定を commandList に入れる
	void InitializeParticleComputeSetting();

	// 毎フレームのParticle発生用ComputeShaderを設定する
	void InitializeEmitParticleComputeSetting();

	// 毎フレームのParticle更新用ComputeShaderを設定する
	void InitializeUpdateParticleComputeSetting();

private:
	void CreateRootSignature();
	void CreateGraphicsPipelineState();
	// Particle 初期化用 ComputeShader の RootSignature を作る
	void CreateInitializeParticleComputeRootSignature();

	// Particle 初期化用 ComputeShader の PipelineState を作る
	void CreateInitializeParticleComputePipelineState();

	// Particle発生用ComputeShaderのRootSignatureを作る
	void CreateEmitParticleComputeRootSignature();

	// Particle発生用ComputeShaderのPipelineStateを作る
	void CreateEmitParticleComputePipelineState();

	// Particle更新用ComputeShaderのRootSignatureを作る
	void CreateUpdateParticleComputeRootSignature();

	// Particle更新用ComputeShaderのPipelineStateを作る
	void CreateUpdateParticleComputePipelineState();

private:
	DirectXCommon* dxCommon_ = nullptr;

	Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature_;
	Microsoft::WRL::ComPtr<ID3D12PipelineState> pipelineState_;
	Microsoft::WRL::ComPtr<ID3D12PipelineState> alphaPipelineState_;
	Microsoft::WRL::ComPtr<ID3D12PipelineState> bloomPipelineState_;
	
	SrvManager* srvManager_ = nullptr;

	Microsoft::WRL::ComPtr<ID3D12RootSignature> initializeParticleComputeRootSignature_;
	Microsoft::WRL::ComPtr<ID3D12PipelineState> initializeParticleComputePipelineState_;
	Microsoft::WRL::ComPtr<ID3D12RootSignature> emitParticleComputeRootSignature_;
	Microsoft::WRL::ComPtr<ID3D12PipelineState> emitParticleComputePipelineState_;
	Microsoft::WRL::ComPtr<ID3D12RootSignature> updateParticleComputeRootSignature_;
	Microsoft::WRL::ComPtr<ID3D12PipelineState> updateParticleComputePipelineState_;

};

} // cg2Engine 名前空間の終わり
