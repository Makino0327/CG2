#include "Sprite.h"
#include "SpriteCommon.h"
#include "../../Base/WinApp/WinApp.h"

namespace cg2Engine {

void Sprite::Initialize(SpriteCommon* spriteCommon, ID3D12Resource* directionalLightResource, const std::string& textureFilePath) {
	// 引数をメンバ変数にセット
	spriteCommon_ = spriteCommon;
	// ライト情報リソースをセット
	directionalLightResource_ = directionalLightResource;
	// 描画やサイズ計算で使うパスをメンバーに保存する。
	textureFilePath_ = textureFilePath;

	// ★追加：ここで読み込み（読み込み済みなら中で弾かれる）
	TextureManager::GetInstance()->LoadTexture(textureFilePath_);

	// 頂点データ作成
	CreateVertexData();
	// マテリアルデータ作成
	CreateMaterialData();
	// 座標変換行列データ作成
	CreateTransformationMatrixData();

	// テクスチャサイズ調整
	AdjustTextureSize();

}

void Sprite::Update() {
	// ============================
	// 頂点リソースにデータを書き込む（4点分）
	// インデックスリソースにデータを書き込む（6個分）
	// ============================

	// インデックス（2枚の三角形で四角形を描画）
	indexData_[0] = 0;
	indexData_[1] = 1;
	indexData_[2] = 2;
	indexData_[3] = 1;
	indexData_[4] = 3;
	indexData_[5] = 2;

	// 左上
	vertexData_[0].texcoord = { 0.0f, 1.0f };
	vertexData_[0].normal = { 0.0f, 0.0f, -1.0f };

	// 左下
	vertexData_[1].texcoord = { 0.0f, 0.0f };
	vertexData_[1].normal = { 0.0f, 0.0f, -1.0f };

	// 右上
	vertexData_[2].texcoord = { 1.0f, 1.0f };
	vertexData_[2].normal = { 0.0f, 0.0f, -1.0f };

	// 右下
	vertexData_[3].texcoord = { 1.0f, 0.0f };
	vertexData_[3].normal = { 0.0f, 0.0f, -1.0f };

	float left = 0.0f - anchorPoint_.x;
	float right = 1.0f - anchorPoint_.x;
	float top = 0.0f - anchorPoint_.y;
	float bottom = 1.0f - anchorPoint_.y;

	vertexData_[0].position = { left,bottom,0.0f,1.0f }; // 左下
	vertexData_[1].position = { left,top,0.0f,1.0f };    // 左上
	vertexData_[2].position = { right,bottom,0.0f,1.0f }; // 右下
	vertexData_[3].position = { right,top,0.0f,1.0f };   // 右上

	// ============================
	//  テクスチャ範囲指定（UV反映）
	// ============================

// メタデータ取得（width / height）
	const DirectX::TexMetadata& metadata =
		TextureManager::GetInstance()->GetMetaData(textureFilePath_);

	// UV計算（左上・右下）
	float texLeft = textureLeftTop_.x / metadata.width;
	float texRight = (textureLeftTop_.x + textureSize_.x) / metadata.width;
	float texTop = textureLeftTop_.y / metadata.height;
	float texBottom = (textureLeftTop_.y + textureSize_.y) / metadata.height;

	// 頂点データに書き込む（左下→左上→右下→右上）
	vertexData_[0].texcoord = { texLeft,  texBottom }; // 左下
	vertexData_[1].texcoord = { texLeft,  texTop }; // 左上
	vertexData_[2].texcoord = { texRight, texBottom }; // 右下
	vertexData_[3].texcoord = { texRight, texTop }; // 右上


	// 左右反転
	if (isFlipX_) {
		left = -left;
		right = -right;
	}

	// 上下反転
	if (isFlipY_) {
		top = -top;
		bottom = -bottom;
	}

	// ============================
	// Transform情報を作る → 行列を作って ConstantBuffer に書き込む
	// ============================

	// ひとまず固定の Transform（必要になったらメンバにして外から変更）
	transform_.translate = { position_.x, position_.y, 0.0f };
	transform_.rotate = { 0.0f, 0.0f, rotation_ };
	transform_.scale = { size_.x, size_.y, 1.0f };

	// World 行列
	Matrix4x4 worldMatrix = MakeAffineMatrix(transform_.scale, transform_.rotate, transform_.translate);

	// Sprite はビュー行列は単位行列でOK
	Matrix4x4 viewMatrix = MakeIdentity4x4();

	// 画面サイズに合わせた正射影行列
	Matrix4x4 projectionMatrix =
		MakeOrthographicMatrix(
			0.0f, 0.0f,
			static_cast<float>(WinApp::kClientWidth),
			static_cast<float>(WinApp::kClientHeight),
			0.0f, 100.0f);

	// WVP 行列
	Matrix4x4 wvpMatrix =
		Multiply(worldMatrix, Multiply(viewMatrix, projectionMatrix));

	// ConstantBuffer に書き込む
	transformationMatrixData_->wvp = wvpMatrix;
	transformationMatrixData_->world = worldMatrix;
}

void Sprite::Draw() {
	// DirectXCommon & コマンドリスト取得
	DirectXCommon* dxCommon = spriteCommon_->GetDxCommon();
	ID3D12GraphicsCommandList* commandList = dxCommon->GetCommandList();

	// スプライト共通描画設定
	spriteCommon_->CommonDrawSetting();

	// ===== VertexBufferView / IndexBufferView を設定 =====
	commandList->IASetVertexBuffers(0, 1, &vertexBufferView_);
	commandList->IASetIndexBuffer(&indexBufferView_);

	// ===== 定数バッファ（Material / DirectionalLight / Transform）を設定 =====
	commandList->SetGraphicsRootConstantBufferView(
		0, materialResource_->GetGPUVirtualAddress());

	commandList->SetGraphicsRootConstantBufferView(
		1, directionalLightResource_->GetGPUVirtualAddress());

	commandList->SetGraphicsRootConstantBufferView(
		2, transformationMatrixResource_->GetGPUVirtualAddress());

	// ===== SRV の DescriptorTable を設定 =====
	// ★ ここで TextureManager から GPU ハンドルを取得する
	D3D12_GPU_DESCRIPTOR_HANDLE textureSrv =
		TextureManager::GetInstance()->GetSrvHandleGPU(textureFilePath_);

	// t0 を束ねているテーブルの 3 番目の RootParameter に設定
	// （ここはあなたのルートシグネチャに合わせて 2/3 どちらかに）
	commandList->SetGraphicsRootDescriptorTable(3, textureSrv);

	// ===== 描画！（DrawCall） =====
	commandList->DrawIndexedInstanced(6, 1, 0, 0, 0);
}


void Sprite::CreateVertexData() {
	// DirectXCommon を取り出す
	DirectXCommon* dxCommon = spriteCommon_->GetDxCommon();

	// VertexResource を作る
	vertexResource_ = dxCommon->CreateBufferResource(sizeof(VertexData) * 4);

	// IndexResource を作る
	indexResource_ = dxCommon->CreateBufferResource(sizeof(uint32_t) * 6);

	// VertexBufferView を作成
	vertexBufferView_.BufferLocation = vertexResource_->GetGPUVirtualAddress();
	vertexBufferView_.StrideInBytes = sizeof(VertexData);
	vertexBufferView_.SizeInBytes = sizeof(VertexData) * 4;

	// IndexBufferView を作成
	indexBufferView_.BufferLocation = indexResource_->GetGPUVirtualAddress();
	indexBufferView_.SizeInBytes = sizeof(uint32_t) * 6;
	indexBufferView_.Format = DXGI_FORMAT_R32_UINT;

	// 頂点データ用のアドレスを取得
	vertexResource_->Map(0, nullptr, reinterpret_cast<void**>(&vertexData_));

	// インデックスデータ用のアドレスを取得
	indexResource_->Map(0, nullptr, reinterpret_cast<void**>(&indexData_));

	// （ここから先の position / texcoord / index の中身を書くのは
	//  次のスライドのタイミングでOK）
}


void Sprite::CreateMaterialData() {
	// DirectXCommon を取得
	DirectXCommon* dxCommon = spriteCommon_->GetDxCommon();

	// ========================
	// マテリアルリソース（ConstantBuffer）を作る
	// ========================
	materialResource_ = dxCommon->CreateBufferResource(sizeof(Material));

	// ========================
	// マテリアルリソースを Map して materialData に割り当てる
	// ========================
	materialResource_->Map(0, nullptr, reinterpret_cast<void**>(&materialData_));

	// ========================
	// マテリアル初期値を書き込む（資料そのまま）
	// ========================
	materialData_->color = Vector4(1.0f, 1.0f, 1.0f, 1.0f);
	materialData_->lightingType = 0;
	materialData_->environmentCoefficient = 0.0f;
	materialData_->uvTransform = MakeIdentity4x4();
}

void Sprite::CreateTransformationMatrixData() {
	// DirectXCommon を SpriteCommon 経由で取得
	DirectXCommon* dxCommon = spriteCommon_->GetDxCommon();

	// 座標変換行列リソース（ConstantBuffer）を作る
	transformationMatrixResource_ =
		dxCommon->CreateBufferResource(sizeof(TransformationMatrix));

	// 書き込むためのアドレスを取得して transformationMatrixData に割り当てる
	transformationMatrixResource_->Map(
		0, nullptr,
		reinterpret_cast<void**>(&transformationMatrixData_));

	// 単位行列を書きこんでおく（資料の通り）
	transformationMatrixData_->wvp = MakeIdentity4x4();
	transformationMatrixData_->world = MakeIdentity4x4();
}

void Sprite::AdjustTextureSize() {
	const DirectX::TexMetadata& metadata =
		TextureManager::GetInstance()->GetMetaData(textureFilePath_);

	textureSize_.x = static_cast<float>(metadata.width);
	textureSize_.y = static_cast<float>(metadata.height);

	size_ = textureSize_;
}

} // cg2Engine 名前空間の終わり
