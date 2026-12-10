#include <cstdint>
#include "Object3dCommon.h"
#include "Object3dBindings.h"
#include "../../Graphics2D/Texture/TextureManager.h"

namespace cg2Engine {

void Object3dCommon::RetireSkinCluster(SkinCluster&& skinCluster) {
    retiredSkinClusters_.push_back(std::move(skinCluster));
}

void Object3dCommon::ReleaseRetiredSkinClusters() {
    // 前のフレームはPostDrawでGPUの完了を待っているため、ここで解放しても参照は残らない。
    for (const SkinCluster& skinCluster : retiredSkinClusters_) {
        if (!srvManager_) { break; }
        srvManager_->Free(skinCluster.paletteSrvIndex);
        srvManager_->Free(skinCluster.influenceSrvIndex);
        srvManager_->Free(skinCluster.skinnedVertexUavIndex);
    }
    retiredSkinClusters_.clear();
    retiredResources_.clear();
}

void Object3dCommon::RetireResource(Microsoft::WRL::ComPtr<ID3D12Resource> resource) {
    if (resource) { retiredResources_.push_back(std::move(resource)); }
}

void Object3dCommon::Initialize(DirectXCommon* dxCommon, SrvManager* srvManager) {
    // DirectXCommon を保存する
    dxCommon_ = dxCommon;

    // SrvManager を保存する
    srvManager_ = srvManager;

    // 定数バッファは256バイト確保し、最初は発射光を消しておく。
    muzzleLightResource_ = dxCommon_->CreateBufferResource(D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT);
    const HRESULT lightMapResult = muzzleLightResource_->Map(
        0, nullptr, reinterpret_cast<void**>(&muzzleLightData_));
    assert(SUCCEEDED(lightMapResult));
    *muzzleLightData_ = MuzzleLightParameters{};

    // 画面用とは別に、影を保存する深度画像を用意する。
    shadowMap_.Initialize(dxCommon_, srvManager_);

    CreateRootSignature();
    CreateGraphicsPipelineState();

    CreateSkinningComputeRootSignature();
    CreateSkinningComputePipelineState();

}


void Object3dCommon::CommonDrawSetting() {
    ID3D12GraphicsCommandList* commandList = dxCommon_->GetCommandList();

    commandList->SetGraphicsRootSignature(rootSignature_.Get());
    // 同じDraw呼び出しで、通常画面と光から見た深度を切り替える。
    commandList->SetPipelineState(isShadowPass_ ? shadowPipelineState_.Get() : pipelineState_.Get());
    commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    // ★ 共有SRVヒープをセット
    ID3D12DescriptorHeap* heaps[] = {
        TextureManager::GetInstance()->GetSrvManager()->GetDescriptorHeap()
    };
    commandList->SetDescriptorHeaps(1, heaps);
    shadowMap_.Bind(commandList, isShadowPass_);

    // 床、壁、キャラクター、薬莢へ同じ銃口の点光源を渡す。
    commandList->SetGraphicsRootConstantBufferView(
        object3dBinding::kMuzzleLight, muzzleLightResource_->GetGPUVirtualAddress());
}

void Object3dCommon::SetMuzzleLight(
    const Vector3& position, const Vector3& color, float radius, float intensity) {
    assert(muzzleLightData_);
    muzzleLightData_->position = position;
    muzzleLightData_->color = color;
    muzzleLightData_->radius = radius;
    muzzleLightData_->intensity = intensity;
}

void Object3dCommon::ClearMuzzleLight() {
    // 共通描画の設定が別のシーンへ持ち越されないよう、強度だけゼロに戻す。
    assert(muzzleLightData_);
    muzzleLightData_->intensity = 0.0f;
}

void Object3dCommon::BeginShadowPass(const Vector3& focus) {
    // カメラの周辺を毎フレーム更新し、動くモデルの形に影を合わせる。
    isShadowPass_ = true;
    shadowMap_.Begin(focus);
}

void Object3dCommon::EndShadowPass() {
    // 次の通常描画では、完成した深度画像を読み取る。
    shadowMap_.End();
    isShadowPass_ = false;
}


void Object3dCommon::CreateRootSignature() {
    ID3D12Device* device = dxCommon_->GetDevice();

    // --- SRVテーブル（t0） ---
        // t0 : MatrixPalette 用
    D3D12_DESCRIPTOR_RANGE paletteDescriptorRange{};
    paletteDescriptorRange.BaseShaderRegister = 0;
    paletteDescriptorRange.NumDescriptors = 1;
    paletteDescriptorRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    paletteDescriptorRange.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

    // t1 : モデルテクスチャ用
    D3D12_DESCRIPTOR_RANGE textureDescriptorRange{};
    textureDescriptorRange.BaseShaderRegister = 1;
    textureDescriptorRange.NumDescriptors = 1;
    textureDescriptorRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    textureDescriptorRange.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

    // t2 : 環境マップ用
    D3D12_DESCRIPTOR_RANGE environmentDescriptorRange{};
    environmentDescriptorRange.BaseShaderRegister = 2;
    environmentDescriptorRange.NumDescriptors = 1;
    environmentDescriptorRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    environmentDescriptorRange.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

    // t3 : 光の視点から保存した深度画像。
    D3D12_DESCRIPTOR_RANGE shadowDescriptorRange{};
    shadowDescriptorRange.BaseShaderRegister = 3;
    shadowDescriptorRange.NumDescriptors = 1;
    shadowDescriptorRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    shadowDescriptorRange.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;


    // --- RootParameter ---
    D3D12_ROOT_PARAMETER rootParameters[object3dBinding::kSlotCount]{};


    // b0 : Material
    rootParameters[object3dBinding::kMaterial].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    rootParameters[object3dBinding::kMaterial].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    rootParameters[object3dBinding::kMaterial].Descriptor.ShaderRegister = 0;

    // b1 : Light
    rootParameters[object3dBinding::kDirectionalLight].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    rootParameters[object3dBinding::kDirectionalLight].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    rootParameters[object3dBinding::kDirectionalLight].Descriptor.ShaderRegister = 1;

    // b2 : Transform (VS)
    rootParameters[object3dBinding::kTransform].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    rootParameters[object3dBinding::kTransform].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
    rootParameters[object3dBinding::kTransform].Descriptor.ShaderRegister = 2;

    // b3 : Camera
    rootParameters[object3dBinding::kCamera].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    rootParameters[object3dBinding::kCamera].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    rootParameters[object3dBinding::kCamera].Descriptor.ShaderRegister = 3;

    // t0 : Texture
        // t0 : MatrixPalette (VS)
    rootParameters[object3dBinding::kVertexPalette].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rootParameters[object3dBinding::kVertexPalette].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
    rootParameters[object3dBinding::kVertexPalette].DescriptorTable.NumDescriptorRanges = 1;
    rootParameters[object3dBinding::kVertexPalette].DescriptorTable.pDescriptorRanges = &paletteDescriptorRange;

    // t1 : Texture (PS)
    rootParameters[object3dBinding::kModelTexture].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rootParameters[object3dBinding::kModelTexture].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    rootParameters[object3dBinding::kModelTexture].DescriptorTable.NumDescriptorRanges = 1;
    rootParameters[object3dBinding::kModelTexture].DescriptorTable.pDescriptorRanges = &textureDescriptorRange;

    // t2 : EnvironmentTexture (PS)
    rootParameters[object3dBinding::kEnvironment].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rootParameters[object3dBinding::kEnvironment].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    rootParameters[object3dBinding::kEnvironment].DescriptorTable.NumDescriptorRanges = 1;
    rootParameters[object3dBinding::kEnvironment].DescriptorTable.pDescriptorRanges = &environmentDescriptorRange;

    // b4 : オブジェクト単位のディゾルブ設定
    rootParameters[object3dBinding::kDissolve].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    rootParameters[object3dBinding::kDissolve].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    rootParameters[object3dBinding::kDissolve].Descriptor.ShaderRegister = 4;

    // b5 : 影描画と通常描画で共有する光の行列・影の濃さ。
    rootParameters[object3dBinding::kShadowParameters].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    rootParameters[object3dBinding::kShadowParameters].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    rootParameters[object3dBinding::kShadowParameters].Descriptor.ShaderRegister = 5;
    rootParameters[object3dBinding::kShadowMap].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rootParameters[object3dBinding::kShadowMap].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    rootParameters[object3dBinding::kShadowMap].DescriptorTable.NumDescriptorRanges = 1;
    rootParameters[object3dBinding::kShadowMap].DescriptorTable.pDescriptorRanges = &shadowDescriptorRange;

    // b6 : 発射炎の位置、色、届く距離、明るさ。
    rootParameters[object3dBinding::kMuzzleLight].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    rootParameters[object3dBinding::kMuzzleLight].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    rootParameters[object3dBinding::kMuzzleLight].Descriptor.ShaderRegister = 6;


    // --- Sampler ---
    D3D12_STATIC_SAMPLER_DESC staticSampler{};
    staticSampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    staticSampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    staticSampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    staticSampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    staticSampler.ShaderRegister = 0;
    staticSampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    // s1は深度の大小を比較する専用サンプラー。画像の外側は光が届く扱いにする。
    D3D12_STATIC_SAMPLER_DESC samplers[2]{ staticSampler, {} };
    samplers[1].Filter = D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
    samplers[1].AddressU = samplers[1].AddressV = samplers[1].AddressW = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
    samplers[1].BorderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_WHITE;
    samplers[1].ComparisonFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
    samplers[1].MaxLOD = D3D12_FLOAT32_MAX;
    samplers[1].ShaderRegister = 1;
    samplers[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    // --- RootSignature 記述 ---
    D3D12_ROOT_SIGNATURE_DESC desc{};
    desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
    desc.pParameters = rootParameters;
    desc.NumParameters = _countof(rootParameters);
    desc.pStaticSamplers = samplers;
    desc.NumStaticSamplers = _countof(samplers);

    Microsoft::WRL::ComPtr<ID3DBlob> signatureBlob;
    Microsoft::WRL::ComPtr<ID3DBlob> errorBlob;

    HRESULT hr = D3D12SerializeRootSignature(
        &desc, D3D_ROOT_SIGNATURE_VERSION_1,
        &signatureBlob,
        &errorBlob);

    if (FAILED(hr)) {
        if (errorBlob) {
            OutputDebugStringA((char*)errorBlob->GetBufferPointer());
        }
        assert(false);
    }

    hr = device->CreateRootSignature(
        0,
        signatureBlob->GetBufferPointer(),
        signatureBlob->GetBufferSize(),
        IID_PPV_ARGS(rootSignature_.GetAddressOf()));
    assert(SUCCEEDED(hr));
}


void Object3dCommon::CreateGraphicsPipelineState() {
    ID3D12Device* device = dxCommon_->GetDevice();

    // --- インプットレイアウト（3Dモデル用） ---
    D3D12_INPUT_ELEMENT_DESC inputElementDescs[] =
    {
        // POSITION
        { "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0,
          D3D12_APPEND_ALIGNED_ELEMENT, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },

          // TEXCOORD
          { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0,
            D3D12_APPEND_ALIGNED_ELEMENT, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },

            // NORMAL
            { "NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0,
              D3D12_APPEND_ALIGNED_ELEMENT, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
    };
    D3D12_INPUT_LAYOUT_DESC inputLayout{};
    inputLayout.pInputElementDescs = inputElementDescs;
    inputLayout.NumElements = _countof(inputElementDescs);

    // --- ブレンド ---
    D3D12_BLEND_DESC blendDesc{};
    blendDesc.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
	blendDesc.RenderTarget[0].BlendEnable = TRUE;
	blendDesc.RenderTarget[0].SrcBlend = D3D12_BLEND_SRC_ALPHA;
	blendDesc.RenderTarget[0].BlendOp = D3D12_BLEND_OP_ADD;
	blendDesc.RenderTarget[0].DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
	blendDesc.RenderTarget[0].SrcBlendAlpha = D3D12_BLEND_ONE;
	blendDesc.RenderTarget[0].BlendOpAlpha = D3D12_BLEND_OP_ADD;
	blendDesc.RenderTarget[0].DestBlendAlpha = D3D12_BLEND_ZERO;

    // --- ラスタライザ ---
    D3D12_RASTERIZER_DESC rasterizerDesc{};
    rasterizerDesc.CullMode = D3D12_CULL_MODE_NONE; // ←3D は裏面カリング ON
    rasterizerDesc.FillMode = D3D12_FILL_MODE_SOLID;

    // --- シェーダをロード ---
        // 通常描画用 shader
    auto vs = dxCommon_->CompileShader(L"Resources/shaders/Object3D.VS.hlsl", L"vs_6_0");
    auto ps = dxCommon_->CompileShader(L"Resources/shaders/Object3D.PS.hlsl", L"ps_6_0");

    // --- PSO 設定 ---
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
    desc.pRootSignature = rootSignature_.Get();
    desc.InputLayout = inputLayout;
    desc.VS = { vs->GetBufferPointer(), vs->GetBufferSize() };
    desc.PS = { ps->GetBufferPointer(), ps->GetBufferSize() };
    desc.BlendState = blendDesc;
    desc.RasterizerState = rasterizerDesc;

    desc.NumRenderTargets = 1;
    desc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;

    // --- Depth ---
    D3D12_DEPTH_STENCIL_DESC depthDesc{};
    depthDesc.DepthEnable = true;
    depthDesc.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
    depthDesc.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
    desc.DepthStencilState = depthDesc;
    desc.DSVFormat = DXGI_FORMAT_D32_FLOAT; // // DepthBufferの形式とPSOのDSV形式を合わせる

    desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    desc.SampleMask = D3D12_DEFAULT_SAMPLE_MASK;  // = 0xFFFFFFFF

    desc.SampleDesc.Count = 1;

    HRESULT hr = device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(pipelineState_.GetAddressOf()));
    assert(SUCCEEDED(hr));

    // 骨で変形した頂点もそのまま使い、影には光から見た深度だけを書き込む。
    auto shadowVS = dxCommon_->CompileShader(L"Resources/shaders/ShadowDepth.VS.hlsl", L"vs_6_0");
    auto shadowPS = dxCommon_->CompileShader(L"Resources/shaders/ShadowDepth.PS.hlsl", L"ps_6_0");
    desc.VS = { shadowVS->GetBufferPointer(), shadowVS->GetBufferSize() };
    desc.PS = { shadowPS->GetBufferPointer(), shadowPS->GetBufferSize() };
    desc.NumRenderTargets = 0;
    desc.RTVFormats[0] = DXGI_FORMAT_UNKNOWN;
    desc.BlendState.RenderTarget[0].BlendEnable = FALSE;
    desc.RasterizerState.DepthClipEnable = TRUE;
    // 影を自身の面に描いてしまうのを防ぐために加える深度バイアス。
    constexpr std::int32_t kShadowDepthBias = 1000;
    constexpr float kShadowSlopeDepthBias = 1.5f;
    desc.RasterizerState.DepthBias = kShadowDepthBias;
    desc.RasterizerState.SlopeScaledDepthBias = kShadowSlopeDepthBias;
    hr = device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(shadowPipelineState_.GetAddressOf()));
    assert(SUCCEEDED(hr));

}

// ComputeShader 用の設定を commandList に入れる
void Object3dCommon::SkinningComputeSetting() {
    ID3D12GraphicsCommandList* commandList = dxCommon_->GetCommandList();

    commandList->SetComputeRootSignature(skinningComputeRootSignature_.Get());
    commandList->SetPipelineState(skinningComputePipelineState_.Get());

    // SRV / UAV を使うので DescriptorHeap を設定する
    ID3D12DescriptorHeap* heaps[] = {
        TextureManager::GetInstance()->GetSrvManager()->GetDescriptorHeap()
    };
    commandList->SetDescriptorHeaps(1, heaps);
}

// ComputeShader 用の RootSignature を作る
void Object3dCommon::CreateSkinningComputeRootSignature() {
    ID3D12Device* device = dxCommon_->GetDevice();

    // t0 : MatrixPalette
    D3D12_DESCRIPTOR_RANGE matrixPaletteRange{};
    matrixPaletteRange.BaseShaderRegister = 0;
    matrixPaletteRange.NumDescriptors = 1;
    matrixPaletteRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    matrixPaletteRange.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

    // t1 : InputVertices
    D3D12_DESCRIPTOR_RANGE inputVertexRange{};
    inputVertexRange.BaseShaderRegister = 1;
    inputVertexRange.NumDescriptors = 1;
    inputVertexRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    inputVertexRange.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

    // t2 : Influences
    D3D12_DESCRIPTOR_RANGE influenceRange{};
    influenceRange.BaseShaderRegister = 2;
    influenceRange.NumDescriptors = 1;
    influenceRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    influenceRange.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

    // u0 : OutputVertices
    D3D12_DESCRIPTOR_RANGE outputVertexRange{};
    outputVertexRange.BaseShaderRegister = 0;
    outputVertexRange.NumDescriptors = 1;
    outputVertexRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
    outputVertexRange.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

    D3D12_ROOT_PARAMETER rootParameters[skinningBinding::kSlotCount]{};

    // t0
    rootParameters[skinningBinding::kMatrixPalette].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rootParameters[skinningBinding::kMatrixPalette].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    rootParameters[skinningBinding::kMatrixPalette].DescriptorTable.NumDescriptorRanges = 1;
    rootParameters[skinningBinding::kMatrixPalette].DescriptorTable.pDescriptorRanges = &matrixPaletteRange;

    // t1
    rootParameters[skinningBinding::kInputVertices].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rootParameters[skinningBinding::kInputVertices].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    rootParameters[skinningBinding::kInputVertices].DescriptorTable.NumDescriptorRanges = 1;
    rootParameters[skinningBinding::kInputVertices].DescriptorTable.pDescriptorRanges = &inputVertexRange;

    // t2
    rootParameters[skinningBinding::kInfluences].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rootParameters[skinningBinding::kInfluences].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    rootParameters[skinningBinding::kInfluences].DescriptorTable.NumDescriptorRanges = 1;
    rootParameters[skinningBinding::kInfluences].DescriptorTable.pDescriptorRanges = &influenceRange;

    // u0
    rootParameters[skinningBinding::kOutputVertices].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rootParameters[skinningBinding::kOutputVertices].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    rootParameters[skinningBinding::kOutputVertices].DescriptorTable.NumDescriptorRanges = 1;
    rootParameters[skinningBinding::kOutputVertices].DescriptorTable.pDescriptorRanges = &outputVertexRange;

    // b0
    rootParameters[skinningBinding::kInformation].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    rootParameters[skinningBinding::kInformation].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    rootParameters[skinningBinding::kInformation].Descriptor.ShaderRegister = 0;

    D3D12_ROOT_SIGNATURE_DESC desc{};
    desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_NONE;
    desc.pParameters = rootParameters;
    desc.NumParameters = _countof(rootParameters);
    desc.pStaticSamplers = nullptr;
    desc.NumStaticSamplers = 0;

    Microsoft::WRL::ComPtr<ID3DBlob> signatureBlob;
    Microsoft::WRL::ComPtr<ID3DBlob> errorBlob;

    HRESULT hr = D3D12SerializeRootSignature(
        &desc,
        D3D_ROOT_SIGNATURE_VERSION_1,
        &signatureBlob,
        &errorBlob);

    if (FAILED(hr)) {
        if (errorBlob) {
            OutputDebugStringA((char*)errorBlob->GetBufferPointer());
        }
        assert(false);
    }

    hr = device->CreateRootSignature(
        0,
        signatureBlob->GetBufferPointer(),
        signatureBlob->GetBufferSize(),
        IID_PPV_ARGS(skinningComputeRootSignature_.GetAddressOf()));
    assert(SUCCEEDED(hr));
}

// ComputeShader 用の PipelineState を作る
void Object3dCommon::CreateSkinningComputePipelineState() {
    ID3D12Device* device = dxCommon_->GetDevice();

    // ComputeShader をコンパイルする
    auto cs = dxCommon_->CompileShader(
        L"Resources/shaders/Skinning.CS.hlsl",
        L"cs_6_0");

    D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
    desc.pRootSignature = skinningComputeRootSignature_.Get();
    desc.CS = { cs->GetBufferPointer(), cs->GetBufferSize() };

    HRESULT hr = device->CreateComputePipelineState(
        &desc,
        IID_PPV_ARGS(skinningComputePipelineState_.GetAddressOf()));
    assert(SUCCEEDED(hr));
}

} // cg2Engine 名前空間の終わり
