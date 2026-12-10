#pragma once
#include "../../Base/DirectX/DirectXCommon.h"
#include "ModelStructs.h"
#include "ModelCommon.h"
#include <string_view>

namespace cg2Engine {

enum class LightingType;

class Model {
public:
	//初期化
	void Initialize(ModelCommon* modelCommon,const std::string& directorypath,const std::string& filename);

	void Draw(const Vector4& color = { 1.0f, 1.0f, 1.0f, 1.0f });

	// インスタンシング用
	void DrawInstanced(UINT instanceCount, const Vector4& color = { 1.0f, 1.0f, 1.0f, 1.0f });

	// Particle用：ParticleCommonのRootSignatureを壊さないよう、CBVやTextureは設定せずメッシュだけ描画する
	void DrawInstancedForParticle(UINT instanceCount);


	static ModelData LoadModelFile(const std::string& directoryPath, const std::string& filename);
	static ModelData LoadObjFile(const std::string& directoryPath, const std::string& filename);
	static ModelData LoadGltfFile(const std::string& directoryPath, const std::string& filename);

	void SetTextureIndex(uint32_t index) { modelData_.material.textureIndex = index; }
	// 読み込み済みモデルのマテリアルに、描画時のライティング方式を設定する。
	void SetLightingType(LightingType lightingType);

	// 読み込んだモデルデータを参照する
	const ModelData& GetModelData() const { return modelData_; }
	// ComputeShader で使う元頂点バッファ SRV の GPU ハンドルを返す

	// メッシュごとの色を書き込む定数バッファ。1メッシュにつき256バイト（定数バッファの境界）を使う。
	// GPUは描画時に色を読むため、全メッシュで1つのバッファを書き換えると最後の色に揃ってしまう。
	struct MeshMaterialBuffer {
		uint8_t* data = nullptr;
		D3D12_GPU_VIRTUAL_ADDRESS address = 0;
	};
	static constexpr uint32_t kMeshMaterialStride = 256;

	void Draw(const Vector4& color, const MeshMaterialBuffer& meshMaterials);

	// ComputeShader で作った変形済み頂点バッファを使って描画する
	void DrawWithSkinnedVertexBuffer(const D3D12_VERTEX_BUFFER_VIEW& skinnedVertexBufferView,
		const Vector4& color = { 1.0f, 1.0f, 1.0f, 1.0f }, const std::string_view& hiddenMeshPrefix = {},
		const MeshMaterialBuffer& meshMaterials = {});

	// ComputeShader で作った変形済み頂点バッファを使って instancing 描画する
	void DrawInstancedWithSkinnedVertexBuffer(
		UINT instanceCount,
		const D3D12_VERTEX_BUFFER_VIEW& skinnedVertexBufferView,
		const Vector4& color = { 1.0f, 1.0f, 1.0f, 1.0f },
		const MeshMaterialBuffer& meshMaterials = {});
	// ComputeShader 用の全頂点連結バッファの SRV を返す
	D3D12_GPU_DESCRIPTOR_HANDLE GetCombinedVertexSrvHandleGPU() const { return combinedVertexSrvHandleGPU_; }

private:
	// メッシュの色を書き込み、ルートパラメータ0へ設定する。
	void BindMeshMaterial(size_t meshIndex, const Vector4& color, const MeshMaterialBuffer& meshMaterials);

	// 頂点バッファ作成
	void InitializeVertexBuffer();
	// マテリアル初期化
	void InitializeMaterial();
	void InitializeIndexBuffer();

private:
	// modelの共通処理
	ModelCommon* modelCommon_;
	// objファイルデータ
	ModelData modelData_;
	// 頂点バッファ群
	std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>> vertexBuffers_;
	std::vector<D3D12_VERTEX_BUFFER_VIEW> vertexBufferViews_;
	// バッファリソース
	Microsoft::WRL::ComPtr<ID3D12Resource> vertexBuffer_;
	// 頂点バッファビュー
	D3D12_VERTEX_BUFFER_VIEW vertexBufferView_;
	// バッファリソース内のデータを指すポインタ
	VertexData* vertexData_ = nullptr;
	// バッファリソース（ConstantBuffer）
	Microsoft::WRL::ComPtr<ID3D12Resource> materialResource_;
	// バッファリソース内のデータを指すポインタ
	Material* materialData_ = nullptr;

	// 各 mesh 用の index buffer
	std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>> indexBuffers_;

	// 各 mesh 用の index buffer view
	std::vector<D3D12_INDEX_BUFFER_VIEW> indexBufferViews_;

	// 各 mesh の元頂点バッファ用 SRV index
	std::vector<uint32_t> vertexSrvIndices_;

	// 各 mesh の元頂点バッファ用 SRV の GPU ハンドル
	std::vector<D3D12_GPU_DESCRIPTOR_HANDLE> vertexSrvHandlesGPU_;
	// ComputeShader 用の全頂点連結バッファ
	Microsoft::WRL::ComPtr<ID3D12Resource> combinedVertexBuffer_;

	// ComputeShader 用の全頂点連結バッファの SRV index
	uint32_t combinedVertexSrvIndex_ = 0;

	// ComputeShader 用の全頂点連結バッファの GPU ハンドル
	D3D12_GPU_DESCRIPTOR_HANDLE combinedVertexSrvHandleGPU_{};

};

} // cg2Engine 名前空間の終わり
