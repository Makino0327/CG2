#include <cstdint>
#include "OffscreenRenderer.h"
#include <cassert>
#include "../../Utils/Logger.h"
#include "../../Graphics2D/Texture/TextureManager.h"
#include <algorithm>
#include <cmath>

#ifdef USE_IMGUI
#include "../../../externals/imgui/imgui.h"
#endif

namespace cg2Engine {

namespace {
    // 衝撃波の初期半径・厚み・強さと、終了時の効果を保つ範囲。
    const float kShockwaveInitialRadius = 0.02f;
    const float kShockwaveThickness = 0.035f;
    const float kShockwaveInitialStrength = 0.014f;
    const float kMinEffectDuration = 0.01f;
    const float kMinDissolveDuration = 0.1f;

    // 死亡時の視界のぼかし、暗さ、周縁減光の最大値。
    const float kDeathBlurRadius = 11.0f;
    const float kDeathBlurDarkness = 0.20f;
    const float kDeathBlurVignette = 0.30f;

    // 低体力時の脈動が追従する速さと、最低・追加の鼓動回数。
    const float kLowHealthResponse = 8.0f;
    const float kLowHealthEpsilon = 0.001f;
    const float kBaseHeartbeatRate = 0.75f;
    const float kExtraHeartbeatRate = 0.75f;
}

void OffscreenRenderer::ClearScene(const Vector4& color) {
    // シーン画像のリソースと描画先ハンドルは描画クラスの内部で扱う。
    if (!dxCommon_ || !renderTexture_) { return; }
    const float clearColor[] = { color.x, color.y, color.z, color.w };
    dxCommon_->GetCommandList()->ClearRenderTargetView(renderTexture_->GetRTVHandle(), clearColor, 0, nullptr);
}

void OffscreenRenderer::Initialize(DirectXCommon* dxCommon, SrvManager* srvManager) {
    dxCommon_ = dxCommon;
    srvManager_ = srvManager;

    renderTexture_ = std::make_unique<RenderTexture>();
    renderTexture_->Initialize(
        dxCommon_,
        srvManager_,
        WinApp::kClientWidth,
        WinApp::kClientHeight,
        DXGI_FORMAT_R8G8B8A8_UNORM_SRGB,
        Vector4(1.0f, 0.0f, 0.0f, 1.0f));
    workRenderTexture_ = std::make_unique<RenderTexture>();
    workRenderTexture_->Initialize(
        dxCommon_,
        srvManager_,
        WinApp::kClientWidth,
        WinApp::kClientHeight,
        DXGI_FORMAT_R8G8B8A8_UNORM_SRGB,
        Vector4(0.0f, 0.0f, 0.0f, 1.0f)); // 複数ポストエフェクトの途中結果を書き込む

    // Game ViewでもBloom後の画面を確認できるよう、最後の結果を別の画像へ保存する。
    processedRenderTexture_ = std::make_unique<RenderTexture>();
    processedRenderTexture_->Initialize(dxCommon_, srvManager_,
        WinApp::kClientWidth, WinApp::kClientHeight,
        DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, { 0,0,0,1 });
    // 床やUIを含めず、指定した対象の光だけを描く画像を用意する。
    bloomEmissionTexture_ = std::make_unique<RenderTexture>();
    bloomEmissionTexture_->Initialize(dxCommon_, srvManager_,
        WinApp::kClientWidth, WinApp::kClientHeight,
        DXGI_FORMAT_R16G16B16A16_FLOAT, { 0,0,0,0 });

    depthSrvIndex_ = srvManager_->Allocate(); // DepthTexture逕ｨ縺ｮSRV逡ｪ蜿ｷ繧堤｢ｺ菫昴☆繧・
    srvManager_->CreateSRVForDepthTexture(
        depthSrvIndex_,
        dxCommon_->GetDepthStencilResource()); // DepthBuffer繧単ixelShader縺九ｉ隱ｭ繧√ｋ繧医≧縺ｫ縺吶ｋ

    // 背景の保存先と、徐々にピントを外すためのパラメータを準備する。
    deathSceneTexture_ = std::make_unique<RenderTexture>();
    deathSceneTexture_->Initialize(dxCommon_,srvManager_,WinApp::kClientWidth,WinApp::kClientHeight,
        DXGI_FORMAT_R8G8B8A8_UNORM_SRGB,{0,0,0,1});
    deathBlurResource_ = dxCommon_->CreateBufferResource(sizeof(DeathBlurData));
    deathBlurResource_->Map(0,nullptr,reinterpret_cast<void**>(&deathBlurData_));
    *deathBlurData_ = {};

    CreateRootSignature();
    CreateGraphicsPipelineState();

    // 画面破壊用の画像と描画設定は、一度だけ作って使い回す。
    screenShatter_ = std::make_unique<ScreenShatter>();
    screenShatter_->Initialize(dxCommon_, srvManager_);
    // 光の抽出・ぼかし・合成用の画像と描画設定を、一度だけ作って使い回す。
    bloom_ = std::make_unique<Bloom>();
    bloom_->Initialize(dxCommon_, srvManager_);

    // 繝ｩ繧ｸ繧｢繝ｫ繝悶Λ繝ｼ逕ｨ縺ｮ螳壽焚繝舌ャ繝輔ぃ繧剃ｽ懈・縺吶ｋ
    radialBlurResource_ = dxCommon_->CreateBufferResource(sizeof(RadialBlurData));
    radialBlurResource_->Map(0, nullptr, reinterpret_cast<void**>(&radialBlurData_));

    // 蛻晄悄蛟､縺ｨ縺励※逕ｻ髱｢荳ｭ螟ｮ繧剃ｸｭ蠢・↓縺励※蠑ｱ繧√↓縺ｼ縺九☆
    radialBlurData_->center = { 0.5f, 0.5f };
    radialBlurData_->blurWidth = 0.01f;
    radialBlurData_->padding = 0.0f;

    TextureManager* textureManager = TextureManager::GetInstance();

    // 繝・ぅ繧ｾ繝ｫ繝也畑縺ｮ繝槭せ繧ｯ繝・け繧ｹ繝√Ε繧定ｪｭ縺ｿ霎ｼ繧
    textureManager->LoadTexture("Resources/noise0.png");
    textureManager->LoadTexture("Resources/noise1.png");

    dissolveMaskSrvIndex0_ = textureManager->GetSrvIndex("Resources/noise0.png");
    dissolveMaskSrvIndex1_ = textureManager->GetSrvIndex("Resources/noise1.png");

    // 繝・ぅ繧ｾ繝ｫ繝也畑縺ｮ螳壽焚繝舌ャ繝輔ぃ繧剃ｽ懈・縺吶ｋ
    dissolveResource_ = dxCommon_->CreateBufferResource(sizeof(DissolveData));
    dissolveResource_->Map(0, nullptr, reinterpret_cast<void**>(&dissolveData_));

    dissolveData_->threshold = 0.0f;
    dissolveData_->edgeWidth = 0.03f;
    dissolveData_->padding = { 0.0f, 0.0f };
    dissolveData_->edgeColor = { 1.0f, 0.4f, 0.3f, 1.0f };

    // 繝ｩ繝ｳ繝繝繝弱う繧ｺ逕ｨ縺ｮ螳壽焚繝舌ャ繝輔ぃ繧剃ｽ懈・縺吶ｋ
    randomNoiseResource_ = dxCommon_->CreateBufferResource(sizeof(RandomNoiseData));
    randomNoiseResource_->Map(0, nullptr, reinterpret_cast<void**>(&randomNoiseData_));

    randomNoiseData_->intensity = 0.3f;
    randomNoiseData_->time = 0.0f;
    randomNoiseData_->speed = 1.0f;
    randomNoiseData_->padding = 0.0f;

    vignetteResource_ = dxCommon_->CreateBufferResource(sizeof(VignetteData));
    vignetteResource_->Map(0, nullptr, reinterpret_cast<void**>(&vignetteData_));
    vignetteData_->intensity = 1.0f; // 既存のVignette単体表示は今まで通りの濃さにする
    vignetteData_->lowHealth = 0.0f;
    vignetteData_->time = 0.0f;
    vignetteData_->damageNoise = 0.0f;

    // 衝撃波歪み用の定数バッファを作る
    shockwaveResource_ = dxCommon_->CreateBufferResource(sizeof(ShockwaveData));
    shockwaveResource_->Map(0, nullptr, reinterpret_cast<void**>(&shockwaveData_));

    shockwaveData_->center = { 0.5f, 0.5f };
    shockwaveData_->radius = kShockwaveInitialRadius;
    shockwaveData_->thickness = kShockwaveThickness;
    shockwaveData_->strength = 0.0f;
    shockwaveData_->progress = 1.0f;
    shockwaveData_->aspectRatio = static_cast<float>(WinApp::kClientWidth) / static_cast<float>(WinApp::kClientHeight);
    shockwaveData_->whiteWave = shockwaveWhiteWaveEnabled_ ? 1.0f : 0.0f;


    InitializePostEffects();
}

void OffscreenRenderer::PreDrawScene() {
    ID3D12GraphicsCommandList* commandList = dxCommon_->GetCommandList();
    assert(commandList);
    assert(renderTexture_);

    ID3D12Resource* backBufferResource = dxCommon_->GetCurrentBackBufferResource();

    D3D12_RESOURCE_BARRIER barrierBegin{};
    barrierBegin.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrierBegin.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
    barrierBegin.Transition.pResource = backBufferResource;
    barrierBegin.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
    barrierBegin.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    barrierBegin.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    commandList->ResourceBarrier(1, &barrierBegin);

    renderTexture_->PreDraw(
        commandList,
        dxCommon_->GetDSVHandle(),
        srvManager_->GetDescriptorHeap());
}

void OffscreenRenderer::BeginBloomMask() {
    // 深度を消さず、通常画面の壁やキャラクターに隠れた光を描かないようにする。
    auto* list = dxCommon_->GetCommandList();
    const auto rtv = bloomEmissionTexture_->GetRTVHandle();
    const auto dsv = dxCommon_->GetDSVHandle();
    list->OMSetRenderTargets(1, &rtv, FALSE, &dsv);
    const float black[4] = { 0,0,0,0 };
    list->ClearRenderTargetView(rtv, black, 0, nullptr);
    const D3D12_VIEWPORT viewport{ 0,0,static_cast<float>(WinApp::kClientWidth),static_cast<float>(WinApp::kClientHeight),0,1 };
    const D3D12_RECT scissor{ 0,0,WinApp::kClientWidth,WinApp::kClientHeight };
    list->RSSetViewports(1, &viewport);
    list->RSSetScissorRects(1, &scissor);
}

void OffscreenRenderer::SetPostEffectEnabled(PostEffectType type, bool enabled) {
    size_t index = static_cast<size_t>(type);
    if (index >= enabledPostEffects_.size()) {
        return;
    }

    if (type == PostEffectType::kCopy) {
        return; // Copyは何もしないエフェクトなので、複数指定の対象外にする
    }

    enabledPostEffects_[index] = enabled;
}

bool OffscreenRenderer::IsPostEffectEnabled(PostEffectType type) const {
    size_t index = static_cast<size_t>(type);
    if (index >= enabledPostEffects_.size()) {
        return false;
    }

    return enabledPostEffects_[index];
}

void OffscreenRenderer::SetVignetteIntensity(float intensity) {
    if (!vignetteData_) {
        return;
    }

    vignetteData_->intensity = std::clamp(intensity, 0.0f, 1.0f); // ビネットの濃さを0から1に収める
}
void OffscreenRenderer::SetLowHealthWarning(float amount) {
    lowHealthTarget_ = std::clamp(amount,0.0f,1.0f);
}

void OffscreenRenderer::StartDamageNoise(float strength, float duration) {
    if (!vignetteData_) { return; }
    // 実際にダメージを受けたフレームから最大強度で表示する。
    damageNoiseStrength_ = std::clamp(strength,0.0f,1.0f);
    damageNoiseDuration_ = (std::max)(duration, kMinEffectDuration);
    damageNoiseRemaining_ = damageNoiseDuration_;
    vignetteData_->damageNoise = damageNoiseStrength_;
}

void OffscreenRenderer::ResetDamageFeedback() {
    // タイトル・復帰・ゲームオーバーへ、赤い縁や被弾ノイズを持ち越さない。
    lowHealthTarget_ = 0.0f;
    damageNoiseRemaining_ = 0.0f;
    if (vignetteData_) {
        vignetteData_->lowHealth = 0.0f;
        vignetteData_->damageNoise = 0.0f;
        vignetteData_->time = 0.0f;
    }
}

void OffscreenRenderer::SetDeathBlur(float progress) {
    if (!deathBlurData_) { return; }
    progress = std::clamp(progress,0.0f,1.0f);
    deathBlurData_->radius = progress * kDeathBlurRadius;
    deathBlurData_->darkness = progress * kDeathBlurDarkness;
    deathBlurData_->vignette = progress * kDeathBlurVignette;
}

void OffscreenRenderer::ResetDeathSceneCapture() {
    // 画像の状態遷移は保持し、次の死亡で古い背景を表示しないようにする。
    deathCaptureRequested_ = false;
    hasDeathCapture_ = false;
    SetDeathBlur(0.0f);
}

void OffscreenRenderer::CaptureDeathScene() {
    if (!deathCaptureRequested_) { return; }
    auto* list = dxCommon_->GetCommandList();
    D3D12_RESOURCE_BARRIER barriers[2]{};
    for (auto& barrier : barriers) {
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    }
    barriers[0].Transition = { renderTexture_->GetResource(),D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
        D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE };
    barriers[1].Transition = { deathSceneTexture_->GetResource(),D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
        deathSceneState_,D3D12_RESOURCE_STATE_COPY_DEST };
    list->ResourceBarrier(2,barriers);
    list->CopyResource(deathSceneTexture_->GetResource(),renderTexture_->GetResource());
    // 保存した場面は読み取り専用に戻し、本編の描画先も元へ戻す。
    barriers[0].Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE;
    barriers[0].Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    barriers[1].Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
    barriers[1].Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    list->ResourceBarrier(2,barriers);
    deathSceneState_ = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    hasDeathCapture_ = true;
    deathCaptureRequested_ = false;
    logger::Log("[DeathSequence] Scene captured.");
}

void OffscreenRenderer::DrawDeathBackground() {
    if (!hasDeathCapture_) { return; }
    auto* list = dxCommon_->GetCommandList();
    const auto rtv = renderTexture_->GetRTVHandle();
    list->OMSetRenderTargets(1,&rtv,FALSE,nullptr);
    list->SetGraphicsRootSignature(rootSignature_.Get());
    list->SetPipelineState(deathBlurPipelineState_.Get());
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D12DescriptorHeap* heaps[]{srvManager_->GetDescriptorHeap()};
    list->SetDescriptorHeaps(1,heaps);
    srvManager_->SetGraphicsRootDescriptorTable(postEffectBinding::kColorTexture, deathSceneTexture_->GetSRVIndex());
    list->SetGraphicsRootConstantBufferView(postEffectBinding::kBlur, deathBlurResource_->GetGPUVirtualAddress());
    list->DrawInstanced(postEffectBinding::kFullscreenTriangleVertexCount, 1, 0, 0);
    // 後から描く文字と赤い筋には、このぼかしを適用しない。
    const auto dsv = dxCommon_->GetDSVHandle();
    list->OMSetRenderTargets(1,&rtv,FALSE,&dsv);
}

void OffscreenRenderer::DrawToBackBuffer() {
    ID3D12GraphicsCommandList* commandList = dxCommon_->GetCommandList();
    assert(commandList);
    assert(renderTexture_);
    assert(workRenderTexture_);

    // メニューまで描いたタイトルを、通常のポストエフェクトより先に保存する。
    screenShatter_->Capture(renderTexture_->GetResource());
    CaptureDeathScene();

    ID3D12Resource* depthResource = dxCommon_->GetDepthStencilResource();
    D3D12_CPU_DESCRIPTOR_HANDLE backBufferRTVHandle = dxCommon_->GetCurrentBackBufferRTVHandle();

    D3D12_VIEWPORT viewport{};
    viewport.TopLeftX = 0.0f;
    viewport.TopLeftY = 0.0f;
    viewport.Width = static_cast<float>(WinApp::kClientWidth);
    viewport.Height = static_cast<float>(WinApp::kClientHeight);
    viewport.MinDepth = 0.0f;
    viewport.MaxDepth = 1.0f;

    D3D12_RECT scissorRect{};
    scissorRect.left = 0;
    scissorRect.top = 0;
    scissorRect.right = WinApp::kClientWidth;
    scissorRect.bottom = WinApp::kClientHeight;

    std::array<PostEffectType, static_cast<size_t>(PostEffectType::kCount)> activeEffects{};
    size_t activeEffectCount = 0;

    // 光は元の色から抽出し、その後に白黒化・ビネット・衝撃波を重ねる。
    if (IsPostEffectEnabled(PostEffectType::kBloom) || postEffectType_ == PostEffectType::kBloom) {
        activeEffects[activeEffectCount++] = PostEffectType::kBloom;
    }
    for (size_t index = 1; index < enabledPostEffects_.size(); ++index) {
        if (index == static_cast<size_t>(PostEffectType::kBloom)) { continue; }
        // Bloomと併用していても、死亡時などの主エフェクトを適用する。
        // 構え中の暗い縁が無効でも、瀕死の赤い縁と被弾ノイズは描画する。
        const bool damageFeedback = index == static_cast<size_t>(PostEffectType::kVignette) &&
            vignetteData_ && (vignetteData_->lowHealth > 0.0f || vignetteData_->damageNoise > 0.0f);
        if (enabledPostEffects_[index] || postEffectType_ == static_cast<PostEffectType>(index) || damageFeedback) {
            activeEffects[activeEffectCount] = static_cast<PostEffectType>(index);
            ++activeEffectCount;
        }
    }

    if (activeEffectCount == 0) {
        activeEffects[activeEffectCount] = postEffectType_;
        ++activeEffectCount; // チェックがない場合は今まで通り1つだけ適用する
    }

    bool needsDepthTexture = false;
    for (size_t index = 0; index < activeEffectCount; ++index) {
        if (postEffects_.at(static_cast<size_t>(activeEffects[index]))->RequiresDepthTexture()) {
            needsDepthTexture = true;
            break;
        }
    }

    auto transitionResource = [&](ID3D12Resource* resource, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
        if (before == after) {
            return;
        }

        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
        barrier.Transition.pResource = resource;
        barrier.Transition.StateBefore = before;
        barrier.Transition.StateAfter = after;
        barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        commandList->ResourceBarrier(1, &barrier);
    };



    // 実行する処理は基底型から呼び、Bloomを含めた描画方法の違いを隠す。
    auto drawPostEffectPass = [&](PostEffectType type, uint32_t inputSrvIndex, D3D12_CPU_DESCRIPTOR_HANDLE output) {
        const auto& effect = postEffects_.at(static_cast<size_t>(type));
        const PostEffectDrawContext context{commandList,srvManager_,inputSrvIndex,
            bloomEmissionTexture_->GetSRVIndex(),depthSrvIndex_,
            dissolveMaskType_ == 0 ? dissolveMaskSrvIndex0_ : dissolveMaskSrvIndex1_,
            output,viewport,scissorRect};
        effect->Draw(context);
    };

    if (needsDepthTexture) {
        // DepthOutlineがある時だけ深度をシェーダーから読めるようにする
        transitionResource(depthResource, D3D12_RESOURCE_STATE_DEPTH_WRITE, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    }

    D3D12_RESOURCE_STATES sceneTextureState = D3D12_RESOURCE_STATE_RENDER_TARGET;
    D3D12_RESOURCE_STATES workTextureState = D3D12_RESOURCE_STATE_RENDER_TARGET;

    transitionResource(processedRenderTexture_->GetResource(), processedTextureState_, D3D12_RESOURCE_STATE_RENDER_TARGET);
    processedTextureState_ = D3D12_RESOURCE_STATE_RENDER_TARGET;
    if (IsBloomEnabled()) {
        // 指定した対象だけが描かれた画像を、Bloomの入力として読める状態へ切り替える。
        transitionResource(bloomEmissionTexture_->GetResource(), D3D12_RESOURCE_STATE_RENDER_TARGET,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    }

    for (size_t index = 0; index < activeEffectCount; ++index) {
        const bool isLastPass = index + 1 == activeEffectCount;
        const bool readSceneTexture = (index % 2) == 0;
        RenderTexture* inputTexture = readSceneTexture ? renderTexture_.get() : workRenderTexture_.get();
        D3D12_RESOURCE_STATES& inputState = readSceneTexture ? sceneTextureState : workTextureState;

        // 入力側をPixelShaderから読める状態にする
        transitionResource(inputTexture->GetResource(), inputState, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        inputState = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;

        if (isLastPass) {
            drawPostEffectPass(activeEffects[index], inputTexture->GetSRVIndex(), processedRenderTexture_->GetRTVHandle());
            continue;
        }

        RenderTexture* outputTexture = readSceneTexture ? workRenderTexture_.get() : renderTexture_.get();
        D3D12_RESOURCE_STATES& outputState = readSceneTexture ? workTextureState : sceneTextureState;

        // 出力側をRenderTargetとして書ける状態にする
        transitionResource(outputTexture->GetResource(), outputState, D3D12_RESOURCE_STATE_RENDER_TARGET);
        outputState = D3D12_RESOURCE_STATE_RENDER_TARGET;

        drawPostEffectPass(activeEffects[index], inputTexture->GetSRVIndex(), outputTexture->GetRTVHandle());
    }

    transitionResource(renderTexture_->GetResource(), sceneTextureState, D3D12_RESOURCE_STATE_RENDER_TARGET);
    transitionResource(workRenderTexture_->GetResource(), workTextureState, D3D12_RESOURCE_STATE_RENDER_TARGET);

    // 加工済み画像を通常画面へコピーし、ImGuiからも安全に読める状態で保持する。
    transitionResource(processedRenderTexture_->GetResource(), processedTextureState_, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    processedTextureState_ = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    drawPostEffectPass(PostEffectType::kCopy, processedRenderTexture_->GetSRVIndex(), backBufferRTVHandle);
    if (IsBloomEnabled()) {
        // 次のフレームで指定した光だけを描き直せるように戻す。
        transitionResource(bloomEmissionTexture_->GetResource(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
            D3D12_RESOURCE_STATE_RENDER_TARGET);
    }

    // タイトルの破片を黒背景へ描き、演出中は本編の読み込みを待つ。
    screenShatter_->Draw();

    if (needsDepthTexture) {
        transitionResource(depthResource, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_DEPTH_WRITE);
    }
}
void OffscreenRenderer::CreateRootSignature() {
    ID3D12Device* device = dxCommon_->GetDevice();

    D3D12_DESCRIPTOR_RANGE textureRange{};
    textureRange.BaseShaderRegister = 0;
    textureRange.NumDescriptors = 1;
    textureRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    textureRange.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

    D3D12_DESCRIPTOR_RANGE depthRange{};
    depthRange.BaseShaderRegister = 1;
    depthRange.NumDescriptors = 1;
    depthRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    depthRange.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

    D3D12_DESCRIPTOR_RANGE maskRange{};
    maskRange.BaseShaderRegister = 2;
    maskRange.NumDescriptors = 1;
    maskRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    maskRange.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

    D3D12_ROOT_PARAMETER rootParameters[postEffectBinding::kParameterCount]{};
    rootParameters[postEffectBinding::kColorTexture].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rootParameters[postEffectBinding::kColorTexture].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    rootParameters[postEffectBinding::kColorTexture].DescriptorTable.NumDescriptorRanges = 1;
    rootParameters[postEffectBinding::kColorTexture].DescriptorTable.pDescriptorRanges = &textureRange;

    rootParameters[postEffectBinding::kDepthTexture].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rootParameters[postEffectBinding::kDepthTexture].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    rootParameters[postEffectBinding::kDepthTexture].DescriptorTable.NumDescriptorRanges = 1;
    rootParameters[postEffectBinding::kDepthTexture].DescriptorTable.pDescriptorRanges = &depthRange;

    rootParameters[postEffectBinding::kMaskTexture].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rootParameters[postEffectBinding::kMaskTexture].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    rootParameters[postEffectBinding::kMaskTexture].DescriptorTable.NumDescriptorRanges = 1;
    rootParameters[postEffectBinding::kMaskTexture].DescriptorTable.pDescriptorRanges = &maskRange;

    rootParameters[postEffectBinding::kBlur].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    rootParameters[postEffectBinding::kBlur].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    rootParameters[postEffectBinding::kBlur].Descriptor.ShaderRegister = postEffectBinding::kBlur - postEffectBinding::kBlur;

    rootParameters[postEffectBinding::kDissolve].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    rootParameters[postEffectBinding::kDissolve].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    rootParameters[postEffectBinding::kDissolve].Descriptor.ShaderRegister = postEffectBinding::kDissolve - postEffectBinding::kBlur;

    rootParameters[postEffectBinding::kRandomNoise].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    rootParameters[postEffectBinding::kRandomNoise].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    rootParameters[postEffectBinding::kRandomNoise].Descriptor.ShaderRegister = postEffectBinding::kRandomNoise - postEffectBinding::kBlur;

    rootParameters[postEffectBinding::kShockwave].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    rootParameters[postEffectBinding::kShockwave].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    rootParameters[postEffectBinding::kShockwave].Descriptor.ShaderRegister = postEffectBinding::kShockwave - postEffectBinding::kBlur;

    rootParameters[postEffectBinding::kVignette].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    rootParameters[postEffectBinding::kVignette].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    rootParameters[postEffectBinding::kVignette].Descriptor.ShaderRegister = postEffectBinding::kVignette - postEffectBinding::kBlur;


    D3D12_STATIC_SAMPLER_DESC staticSamplers[2]{};

    staticSamplers[0].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    staticSamplers[0].AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    staticSamplers[0].AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    staticSamplers[0].AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    staticSamplers[0].ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
    staticSamplers[0].MaxLOD = D3D12_FLOAT32_MAX;
    staticSamplers[0].ShaderRegister = 0;
    staticSamplers[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    staticSamplers[1].Filter = D3D12_FILTER_MIN_MAG_MIP_POINT; // 深度は補間せずに読み取る。
    staticSamplers[1].AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    staticSamplers[1].AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    staticSamplers[1].AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    staticSamplers[1].ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
    staticSamplers[1].MaxLOD = D3D12_FLOAT32_MAX;
    staticSamplers[1].ShaderRegister = 1;
    staticSamplers[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    D3D12_ROOT_SIGNATURE_DESC rootSignatureDesc{};
    rootSignatureDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
    rootSignatureDesc.pParameters = rootParameters;
    rootSignatureDesc.NumParameters = _countof(rootParameters);
    rootSignatureDesc.pStaticSamplers = staticSamplers;
    rootSignatureDesc.NumStaticSamplers = _countof(staticSamplers);

    Microsoft::WRL::ComPtr<ID3DBlob> signatureBlob;
    Microsoft::WRL::ComPtr<ID3DBlob> errorBlob;

    HRESULT hr = D3D12SerializeRootSignature(
        &rootSignatureDesc,
        D3D_ROOT_SIGNATURE_VERSION_1,
        &signatureBlob,
        &errorBlob);
    if (FAILED(hr)) {
        if (errorBlob) {
            OutputDebugStringA(reinterpret_cast<char*>(errorBlob->GetBufferPointer()));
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


void OffscreenRenderer::CreateGraphicsPipelineState() {
    ID3D12Device* device = dxCommon_->GetDevice();

    auto vertexShaderBlob = dxCommon_->CompileShader(
        L"Resources/shaders/CopyImage.VS.hlsl",
        L"vs_6_0");
    auto copyPixelShaderBlob = dxCommon_->CompileShader(
        L"Resources/shaders/CopyImage.PS.hlsl",
        L"ps_6_0");

    auto grayscalePixelShaderBlob = dxCommon_->CompileShader(
        L"Resources/shaders/Grayscale.PS.hlsl",
        L"ps_6_0");

    auto sepiaPixelShaderBlob = dxCommon_->CompileShader(
        L"Resources/shaders/Sepia.PS.hlsl",
        L"ps_6_0");
    auto vignettePixelShaderBlob = dxCommon_->CompileShader(
        L"Resources/shaders/Vignette.PS.hlsl",
        L"ps_6_0");
    auto boxFilterPixelShaderBlob = dxCommon_->CompileShader(
        L"Resources/shaders/BoxFilter.PS.hlsl",
        L"ps_6_0");
    auto gaussianFilterPixelShaderBlob = dxCommon_->CompileShader(
        L"Resources/shaders/GaussianFilter.PS.hlsl",
        L"ps_6_0");
    auto depthOutlinePixelShaderBlob = dxCommon_->CompileShader(
        L"Resources/shaders/DepthBasedOutline.PS.hlsl",
        L"ps_6_0");
    auto radialBlurPixelShaderBlob = dxCommon_->CompileShader(
        L"Resources/shaders/RadialBlur.PS.hlsl",
        L"ps_6_0");
    auto dissolvePixelShaderBlob = dxCommon_->CompileShader(
        L"Resources/shaders/Dissolve.PS.hlsl",
        L"ps_6_0");
    auto randomNoisePixelShaderBlob = dxCommon_->CompileShader(
        L"Resources/shaders/RandomNoise.PS.hlsl",
        L"ps_6_0");
    auto shockwavePixelShaderBlob = dxCommon_->CompileShader(
        L"Resources/shaders/Shockwave.PS.hlsl",
        L"ps_6_0");
    auto deathBlurPixelShaderBlob = dxCommon_->CompileShader(
        L"Resources/shaders/DeathBlur.PS.hlsl",L"ps_6_0");

    D3D12_INPUT_LAYOUT_DESC inputLayout{};
    inputLayout.pInputElementDescs = nullptr;
    inputLayout.NumElements = 0;

    D3D12_BLEND_DESC blendDesc{};
    blendDesc.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;

    D3D12_RASTERIZER_DESC rasterizerDesc{};
    rasterizerDesc.CullMode = D3D12_CULL_MODE_NONE;
    rasterizerDesc.FillMode = D3D12_FILL_MODE_SOLID;

    D3D12_DEPTH_STENCIL_DESC depthStencilDesc{};
    depthStencilDesc.DepthEnable = false;
    depthStencilDesc.StencilEnable = false;

    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
    desc.pRootSignature = rootSignature_.Get();
    desc.InputLayout = inputLayout;
    desc.VS = { vertexShaderBlob->GetBufferPointer(), vertexShaderBlob->GetBufferSize() };
    desc.BlendState = blendDesc;
    desc.RasterizerState = rasterizerDesc;
    desc.DepthStencilState = depthStencilDesc;
    desc.NumRenderTargets = 1;
    desc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    desc.SampleDesc.Count = 1;
    desc.SampleMask = D3D12_DEFAULT_SAMPLE_MASK;
    desc.DSVFormat = DXGI_FORMAT_UNKNOWN;

    HRESULT hr = S_OK;

    desc.PS = {
        copyPixelShaderBlob->GetBufferPointer(),
        copyPixelShaderBlob->GetBufferSize()
    };
    hr = device->CreateGraphicsPipelineState(
        &desc,
        IID_PPV_ARGS(copyPipelineState_.GetAddressOf()));
    assert(SUCCEEDED(hr));

    // 死亡中の視界と、ゲームオーバー背景で同じぼかしを使う。
    desc.PS = { deathBlurPixelShaderBlob->GetBufferPointer(),deathBlurPixelShaderBlob->GetBufferSize() };
    hr = device->CreateGraphicsPipelineState(&desc,IID_PPV_ARGS(deathBlurPipelineState_.GetAddressOf()));
    assert(SUCCEEDED(hr));

    desc.PS = {
        grayscalePixelShaderBlob->GetBufferPointer(),
        grayscalePixelShaderBlob->GetBufferSize()
    };
    hr = device->CreateGraphicsPipelineState(
        &desc,
        IID_PPV_ARGS(grayscalePipelineState_.GetAddressOf()));
    assert(SUCCEEDED(hr));

    desc.PS = {
        sepiaPixelShaderBlob->GetBufferPointer(),
        sepiaPixelShaderBlob->GetBufferSize()
    };
    hr = device->CreateGraphicsPipelineState(
        &desc,
        IID_PPV_ARGS(sepiaPipelineState_.GetAddressOf()));
    assert(SUCCEEDED(hr));

    // 繝ｴ繧｣繝阪ャ繝・ぅ繝ｳ繧ｰ逕ｨ縺ｮ繝斐け繧ｻ繝ｫ繧ｷ繧ｧ繝ｼ繝繧定ｨｭ螳壹☆繧・
    desc.PS = {
        vignettePixelShaderBlob->GetBufferPointer(),
        vignettePixelShaderBlob->GetBufferSize()
    };

    // 繝ｴ繧｣繝阪ャ繝・ぅ繝ｳ繧ｰ逕ｨ縺ｮ繝代う繝励Λ繧､繝ｳ繧ｹ繝・・繝医ｒ菴懈・縺吶ｋ
    hr = device->CreateGraphicsPipelineState(
        &desc,
        IID_PPV_ARGS(vignettePipelineState_.GetAddressOf()));
    assert(SUCCEEDED(hr));
    // 繝懊ャ繧ｯ繧ｹ繝輔ぅ繝ｫ繧ｿ逕ｨ縺ｮ繝斐け繧ｻ繝ｫ繧ｷ繧ｧ繝ｼ繝繧定ｨｭ螳壹☆繧・
    desc.PS = {
        boxFilterPixelShaderBlob->GetBufferPointer(),
        boxFilterPixelShaderBlob->GetBufferSize()
    };

    // 繝懊ャ繧ｯ繧ｹ繝輔ぅ繝ｫ繧ｿ逕ｨ縺ｮ繝代う繝励Λ繧､繝ｳ繧ｹ繝・・繝医ｒ菴懈・縺吶ｋ
    hr = device->CreateGraphicsPipelineState(
        &desc,
        IID_PPV_ARGS(boxFilterPipelineState_.GetAddressOf()));
    assert(SUCCEEDED(hr));

    // 繧ｬ繧ｦ繧ｷ繧｢繝ｳ繝輔ぅ繝ｫ繧ｿ逕ｨ縺ｮ繝斐け繧ｻ繝ｫ繧ｷ繧ｧ繝ｼ繝繧定ｨｭ螳壹☆繧・
    desc.PS = {
        gaussianFilterPixelShaderBlob->GetBufferPointer(),
        gaussianFilterPixelShaderBlob->GetBufferSize()
    };

    // 繧ｬ繧ｦ繧ｷ繧｢繝ｳ繝輔ぅ繝ｫ繧ｿ逕ｨ縺ｮ繝代う繝励Λ繧､繝ｳ繧ｹ繝・・繝医ｒ菴懈・縺吶ｋ
    hr = device->CreateGraphicsPipelineState(
        &desc,
        IID_PPV_ARGS(gaussianFilterPipelineState_.GetAddressOf()));
    assert(SUCCEEDED(hr));
    // 繧｢繧ｦ繝医Λ繧､繝ｳ逕ｨ縺ｮ繝斐け繧ｻ繝ｫ繧ｷ繧ｧ繝ｼ繝
    desc.PS = {
    depthOutlinePixelShaderBlob->GetBufferPointer(),
    depthOutlinePixelShaderBlob->GetBufferSize()
    };

    hr = device->CreateGraphicsPipelineState(
        &desc,
        IID_PPV_ARGS(depthOutlinePipelineState_.GetAddressOf()));
    assert(SUCCEEDED(hr));

    // 繝ｩ繧ｸ繧｢繝ｫ繝悶Λ繝ｼ逕ｨ縺ｮ繝斐け繧ｻ繝ｫ繧ｷ繧ｧ繝ｼ繝繧定ｨｭ螳壹☆繧・
    desc.PS = {
        radialBlurPixelShaderBlob->GetBufferPointer(),
        radialBlurPixelShaderBlob->GetBufferSize()
    };

    // 繝ｩ繧ｸ繧｢繝ｫ繝悶Λ繝ｼ逕ｨ縺ｮ繝代う繝励Λ繧､繝ｳ繧ｹ繝・・繝医ｒ菴懈・縺吶ｋ
    hr = device->CreateGraphicsPipelineState(
        &desc,
        IID_PPV_ARGS(radialBlurPipelineState_.GetAddressOf()));
    assert(SUCCEEDED(hr));

    // 繝・ぅ繧ｾ繝ｫ繝也畑縺ｮ繝斐け繧ｻ繝ｫ繧ｷ繧ｧ繝ｼ繝繧定ｨｭ螳壹☆繧・
    desc.PS = {
        dissolvePixelShaderBlob->GetBufferPointer(),
        dissolvePixelShaderBlob->GetBufferSize()
    };

    // 繝・ぅ繧ｾ繝ｫ繝也畑縺ｮ繝代う繝励Λ繧､繝ｳ繧ｹ繝・・繝医ｒ菴懈・縺吶ｋ
    hr = device->CreateGraphicsPipelineState(
        &desc,
        IID_PPV_ARGS(dissolvePipelineState_.GetAddressOf()));
    assert(SUCCEEDED(hr));

    // 繝ｩ繝ｳ繝繝繝弱う繧ｺ逕ｨ縺ｮ繝斐け繧ｻ繝ｫ繧ｷ繧ｧ繝ｼ繝繧定ｨｭ螳壹☆繧・
    desc.PS = {
        randomNoisePixelShaderBlob->GetBufferPointer(),
        randomNoisePixelShaderBlob->GetBufferSize()
    };

    // 繝ｩ繝ｳ繝繝繝弱う繧ｺ逕ｨ縺ｮ繝代う繝励Λ繧､繝ｳ繧ｹ繝・・繝医ｒ菴懈・縺吶ｋ
    hr = device->CreateGraphicsPipelineState(
        &desc,
        IID_PPV_ARGS(randomNoisePipelineState_.GetAddressOf()));
    assert(SUCCEEDED(hr));

    // 発射時の空気の歪み用パイプラインステートを作る
    desc.PS = {
        shockwavePixelShaderBlob->GetBufferPointer(),
        shockwavePixelShaderBlob->GetBufferSize()
    };
    hr = device->CreateGraphicsPipelineState(
        &desc,
        IID_PPV_ARGS(shockwavePipelineState_.GetAddressOf()));
    assert(SUCCEEDED(hr));

}
void OffscreenRenderer::Update(float deltaTime, const Vector2& mousePosition, bool isMouseRightPressed) {
    if (vignetteData_) {
        // ポーズ中は時間を止め、HPが変わったときは赤い縁を滑らかに切り替える。
        vignetteData_->lowHealth += (lowHealthTarget_-vignetteData_->lowHealth)*
            std::clamp(deltaTime * kLowHealthResponse,0.0f,1.0f);
        if (std::abs(lowHealthTarget_-vignetteData_->lowHealth) < kLowHealthEpsilon) {
            vignetteData_->lowHealth = lowHealthTarget_;
        }
        // 体力が減るほど鼓動を速める。位相を積み上げ、HP変化で脈拍が飛ばないようにする。
        const float beatsPerSecond = kBaseHeartbeatRate + kExtraHeartbeatRate * vignetteData_->lowHealth;
        vignetteData_->time += deltaTime*beatsPerSecond;
        // 最初の衝撃を強くし、約0.2秒で自然にノイズを消す。
        damageNoiseRemaining_ = (std::max)(0.0f,damageNoiseRemaining_-deltaTime);
        const float remaining = damageNoiseRemaining_/damageNoiseDuration_;
        vignetteData_->damageNoise = damageNoiseStrength_*remaining*remaining;
    }
    // 画面破壊の時間を進め、タイトル側が終了を判定できるようにする。
    if (screenShatter_) { screenShatter_->Update(deltaTime); }
    // 繝ｩ繝ｳ繝繝繝弱う繧ｺ縺ｮ譎る俣繧帝ｲ繧√ｋ
    if (randomNoiseData_) {
        randomNoiseData_->time += deltaTime * randomNoiseData_->speed;
    }

    if (isShockwavePlaying_ && shockwaveData_) {
        shockwaveElapsedTime_ += deltaTime;

        float duration = std::max(shockwaveDuration_, kMinEffectDuration);
        float progress = std::clamp(shockwaveElapsedTime_ / duration, 0.0f, 1.0f);

        // 衝撃波を小さめに広げて、時間経過で歪みを弱くする
        shockwaveData_->progress = progress;
        shockwaveData_->radius = kShockwaveInitialRadius + currentShockwaveMaxRadius_ * progress;
        shockwaveData_->thickness = kShockwaveThickness;
        shockwaveData_->strength = kShockwaveInitialStrength * (1.0f - progress);
        shockwaveData_->whiteWave = shockwaveWhiteWaveEnabled_ ? 1.0f : 0.0f;

        if (progress >= 1.0f) {
            isShockwavePlaying_ = false;
            enabledPostEffects_[static_cast<size_t>(PostEffectType::kShockwave)] = false; // 再生が終わった衝撃波だけ無効にする
        }
    }

    // 右ボタンを離したフレームで回転状態が残らないようにここで即座に解除する
    if (!isMouseRightPressed) {
        isGameViewRotating_ = false;
        isGameViewRotationStarted_ = false;
        gameViewMouseDelta_ = { 0.0f, 0.0f };
    }

    // 現在はマウス座標はここでは使わない
    (void)mousePosition;

    if (!isDissolvePlaying_) {
        return;
    }

    dissolveElapsedTime_ += deltaTime;

    float duration = std::max(dissolveDuration_, kMinDissolveDuration);
    float progress = std::clamp(dissolveElapsedTime_ / duration, 0.0f, 1.0f);

    dissolveData_->threshold = progress;

    if (progress >= 1.0f) {
        isDissolvePlaying_ = false;
    }
}


void OffscreenRenderer::StartDissolve() {
    dissolveElapsedTime_ = 0.0f;
    dissolveData_->threshold = 0.0f;
    isDissolvePlaying_ = true;
}
void OffscreenRenderer::StartShockwave(const Vector2& centerUV) {
    // 通常設定の最大サイズで衝撃波を出す
    StartShockwave(centerUV, shockwaveMaxRadius_);
}

void OffscreenRenderer::StartShockwave(const Vector2& centerUV, float maxRadius) {
    if (!shockwaveData_) {
        return;
    }

    shockwaveElapsedTime_ = 0.0f;
    isShockwavePlaying_ = true;
    enabledPostEffects_[static_cast<size_t>(PostEffectType::kShockwave)] = true; // 他のポストエフェクトを残したまま衝撃波を重ねる

    currentShockwaveMaxRadius_ = std::max(maxRadius, 0.01f); // この1回の衝撃波だけに使う最大サイズを保存する

    shockwaveData_->center = {
        std::clamp(centerUV.x, 0.0f, 1.0f),
        std::clamp(centerUV.y, 0.0f, 1.0f)
    };
    shockwaveData_->radius = kShockwaveInitialRadius;
    shockwaveData_->thickness = kShockwaveThickness;
    shockwaveData_->strength = kShockwaveInitialStrength;
    shockwaveData_->progress = 0.0f;
    shockwaveData_->aspectRatio = static_cast<float>(WinApp::kClientWidth) / static_cast<float>(WinApp::kClientHeight);
    shockwaveData_->whiteWave = shockwaveWhiteWaveEnabled_ ? 1.0f : 0.0f;
}

void OffscreenRenderer::StopShockwave() {
    isShockwavePlaying_ = false;
    enabledPostEffects_[static_cast<size_t>(PostEffectType::kShockwave)] = false;
    if (postEffectType_ == PostEffectType::kShockwave) {
        postEffectType_ = PostEffectType::kCopy;
    }
    if (shockwaveData_) {
        // 歪みと白い波が残らないように強さと進行度をリセットする
        shockwaveData_->strength = 0.0f;
        shockwaveData_->progress = 1.0f;
    }
}
void OffscreenRenderer::SetDissolveElapsedTime(float seconds) {
    float duration = std::max(dissolveDuration_, kMinDissolveDuration);

    // 迴ｾ蝨ｨ遘呈焚縺・0 譛ｪ貅繧・怙螟ｧ遘呈焚雜・∴縺ｫ縺ｪ繧峨↑縺・ｈ縺・↓縺吶ｋ
    dissolveElapsedTime_ = std::clamp(seconds, 0.0f, duration);

    // 迴ｾ蝨ｨ遘呈焚縺ｫ蜷医ｏ縺帙※ threshold 繧よ峩譁ｰ縺吶ｋ
    dissolveData_->threshold = dissolveElapsedTime_ / duration;

    // 譛蠕後∪縺ｧ陦後▲縺ｦ縺・ｌ縺ｰ蛛懈ｭ｢縲√◎繧御ｻ･螟悶・蜀咲函荳ｭ謇ｱ縺・↓縺吶ｋ
    isDissolvePlaying_ = dissolveElapsedTime_ < duration;
}

void OffscreenRenderer::DrawImGui() {
#ifdef USE_IMGUI
    ImGui::Begin("Post Effect");

    const char* items[] = {
        "Copy",
        "Grayscale",
        "Sepia",
        "Vignette",
        "BoxFilter",
        "GaussianFilter",
        "RadialBlur",
        "Dissolve",
        "RandomNoise",
        "Shockwave",
        "DepthOutline",
        "Bloom",
        "DeathBlur",
    };

    ImGui::Text("Enabled Effects");
    for (std::int32_t index = 1; index < IM_ARRAYSIZE(items); ++index) {
        bool enabled = enabledPostEffects_[index];
        if (ImGui::Checkbox(items[index], &enabled)) {
            enabledPostEffects_[index] = enabled; // チェックしたポストエフェクトを同時に適用する
        }
    }

    const bool isDissolveSelected = IsPostEffectEnabled(PostEffectType::kDissolve) || postEffectType_ == PostEffectType::kDissolve;
    const bool isRandomNoiseSelected = IsPostEffectEnabled(PostEffectType::kRandomNoise) || postEffectType_ == PostEffectType::kRandomNoise;
    const bool isShockwaveSelected = IsPostEffectEnabled(PostEffectType::kShockwave) || postEffectType_ == PostEffectType::kShockwave;

    if (IsPostEffectEnabled(PostEffectType::kBloom) || postEffectType_ == PostEffectType::kBloom) {
        // 弾の光り方を実画面で調整できるよう、抽出・強さ・広がりを編集する。
        // 内部データではなくコピーを編集し、専用関数から反映する。
        auto parameters = bloom_->GetSettings();
        ImGui::SliderFloat("Bloom Threshold", &parameters.threshold, 0.0f, 1.0f);
        ImGui::SliderFloat("Bloom Soft Knee", &parameters.knee, 0.0f, Bloom::kMaxKnee);
        ImGui::SliderFloat("Bloom Intensity", &parameters.intensity, 0.0f, Bloom::kMaxIntensity);
        ImGui::SliderFloat("Bloom Radius", &parameters.radius, Bloom::kMinRadius, Bloom::kMaxRadius);
        bloom_->SetSettings(parameters);
    }

    if (isDissolveSelected) {
        const char* maskItems[] = { "noise0", "noise1" };
        if (ImGui::Combo("Mask", &dissolveMaskType_, maskItems, IM_ARRAYSIZE(maskItems))) {
        }

        ImGui::DragFloat("Duration", &dissolveDuration_, 0.1f, 0.1f, 10.0f);

        float maxSeconds = std::max(dissolveDuration_, kMinDissolveDuration);
        if (ImGui::SliderFloat("Current Time", &dissolveElapsedTime_, 0.0f, maxSeconds)) {
            SetDissolveElapsedTime(dissolveElapsedTime_);
        }

        if (ImGui::Button("Start")) {
            StartDissolve();
        }

        ImGui::Text("Playing: %s", isDissolvePlaying_ ? "true" : "false");
        ImGui::Text("Threshold: %.2f", dissolveData_ ? dissolveData_->threshold : 0.0f);
    }

    if (isRandomNoiseSelected) {
        ImGui::DragFloat("Intensity", &randomNoiseData_->intensity, 0.01f, 0.0f, 1.0f);
        ImGui::DragFloat("Speed", &randomNoiseData_->speed, 0.01f, 0.0f, 10.0f);
    }

    if (isShockwaveSelected) {
        ImGui::DragFloat2("Center UV", &shockwaveData_->center.x, 0.01f, 0.0f, 1.0f);
        ImGui::DragFloat("Duration", &shockwaveDuration_, kShockwaveEditorStep, kShockwaveEditorMinDuration, kShockwaveEditorMaxDuration);
        ImGui::DragFloat("Shockwave Size", &shockwaveMaxRadius_, kShockwaveEditorStep, kShockwaveEditorMinRadius, kShockwaveEditorMaxRadius);
        if (ImGui::Checkbox("White Wave", &shockwaveWhiteWaveEnabled_) && shockwaveData_) {
            shockwaveData_->whiteWave = shockwaveWhiteWaveEnabled_ ? 1.0f : 0.0f; // 白い波の表示設定をシェーダーへ反映する
        }
        if (ImGui::Button("Start Shockwave")) {
            StartShockwave(shockwaveData_->center);
        }
        ImGui::Text("Playing: %s", isShockwavePlaying_ ? "true" : "false");
    }

    ImGui::End();
#endif
}
void OffscreenRenderer::DrawDebugGameViewImGui() {
#ifdef USE_IMGUI
    if (!processedRenderTexture_) {
        return;
    }


    ImGui::Begin("Game View");

    ImVec2 availSize = ImGui::GetContentRegionAvail();
    float aspect = 16.0f / 9.0f;

    ImVec2 imageSize = availSize;
    imageSize.y = imageSize.x / aspect;

    if (imageSize.y > availSize.y) {
        imageSize.y = availSize.y;
        imageSize.x = imageSize.y * aspect;
    }

    ImTextureID textureId =
        static_cast<ImTextureID>(processedRenderTexture_->GetSRVGPUHandle().ptr);

    ImGui::Image(textureId, imageSize);

        // Game View 縺ｮ陦ｨ遉ｺ菴咲ｽｮ縺ｨ繧ｵ繧､繧ｺ縺縺代ｒ菫晏ｭ倥＠縺ｦ縺翫￥
    ImVec2 imageMin = ImGui::GetItemRectMin();
    ImVec2 imageSizeImGui = ImGui::GetItemRectSize();

    gameViewTopLeft_ = { imageMin.x, imageMin.y };
    gameViewSize_ = { imageSizeImGui.x, imageSizeImGui.y };

    // ImGui 縺檎｢ｺ螳壹＠縺溽洸蠖｢繧剃ｽｿ縺｣縺ｦ Game View 縺ｮ蜈･蜉帷憾諷九ｒ譖ｴ譁ｰ縺吶ｋ
    prevGameViewMousePosition_ = gameViewMousePosition_;

    // Image の hover 状態をそのまま Game View の hover として使う
    isGameViewHovered_ = ImGui::IsItemHovered();

    if (isGameViewHovered_ && imageSizeImGui.x > 0.0f && imageSizeImGui.y > 0.0f) {
        ImVec2 mousePos = ImGui::GetIO().MousePos;

        // Game View 蜀・〒縺ｮ繝槭え繧ｹ蠎ｧ讓吶ｒ譖ｴ譁ｰ縺吶ｋ
        gameViewMousePosition_.x = mousePos.x - imageMin.x;
        gameViewMousePosition_.y = mousePos.y - imageMin.y;

        // 0.0f 縺九ｉ 1.0f 縺ｮ UV 蠎ｧ讓吶ｂ譖ｴ譁ｰ縺吶ｋ
        gameViewMouseUV_.x = gameViewMousePosition_.x / imageSizeImGui.x;
        gameViewMouseUV_.y = gameViewMousePosition_.y / imageSizeImGui.y;
    } else {
        // Game View 縺ｮ螟悶〒縺ｯ繝槭え繧ｹ髢｢騾｣縺ｮ蛟､繧偵Μ繧ｻ繝・ヨ縺吶ｋ
        gameViewMousePosition_ = { 0.0f, 0.0f };
        gameViewMouseUV_ = { 0.0f, 0.0f };
    }

    // Game View 上で右クリックを始めた瞬間だけ回転開始フラグを立てる
    if (isGameViewHovered_ && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
        isGameViewRotationStarted_ = true;
    }

    // 右ボタンを離したら回転終了にする
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
        isGameViewRotationStarted_ = false;
    }

    // 回転開始後は、右ボタンを離すまで回転状態を維持する
    isGameViewRotating_ = isGameViewRotationStarted_;

    if (isGameViewRotating_) {
        // Game View 内でのマウス移動量を更新する
        gameViewMouseDelta_.x = gameViewMousePosition_.x - prevGameViewMousePosition_.x;
        gameViewMouseDelta_.y = gameViewMousePosition_.y - prevGameViewMousePosition_.y;
    } else {
        // 回転していない時は移動量を 0 に戻す
        gameViewMouseDelta_ = { 0.0f, 0.0f };
    }

    ImGui::End();
#endif
}

void OffscreenRenderer::InitializePostEffects() {
    // 共通パスの差は設定表へ集め、シェーダーごとの空の派生クラスを増やさない。
    struct Registration {
        PostEffectType type;
        ID3D12PipelineState* pipeline;
        ID3D12Resource* blur;
        bool requiresDepth;
    };
    const Registration registrations[] = {
        {PostEffectType::kCopy,copyPipelineState_.Get(),radialBlurResource_.Get(),false},
        {PostEffectType::kGrayscale,grayscalePipelineState_.Get(),radialBlurResource_.Get(),false},
        {PostEffectType::kSepia,sepiaPipelineState_.Get(),radialBlurResource_.Get(),false},
        {PostEffectType::kVignette,vignettePipelineState_.Get(),radialBlurResource_.Get(),false},
        {PostEffectType::kBoxFilter,boxFilterPipelineState_.Get(),radialBlurResource_.Get(),false},
        {PostEffectType::kGaussianFilter,gaussianFilterPipelineState_.Get(),radialBlurResource_.Get(),false},
        {PostEffectType::kRadialBlur,radialBlurPipelineState_.Get(),radialBlurResource_.Get(),false},
        {PostEffectType::kDissolve,dissolvePipelineState_.Get(),radialBlurResource_.Get(),false},
        {PostEffectType::kRandomNoise,randomNoisePipelineState_.Get(),radialBlurResource_.Get(),false},
        {PostEffectType::kShockwave,shockwavePipelineState_.Get(),radialBlurResource_.Get(),false},
        {PostEffectType::kDepthOutline,depthOutlinePipelineState_.Get(),radialBlurResource_.Get(),true},
        {PostEffectType::kDeathBlur,deathBlurPipelineState_.Get(),deathBlurResource_.Get(),false},
    };
    for (const auto& registration : registrations) {
        const std::array<D3D12_GPU_VIRTUAL_ADDRESS, postEffectBinding::kConstantBufferCount> constants{
            registration.blur->GetGPUVirtualAddress(),dissolveResource_->GetGPUVirtualAddress(),
            randomNoiseResource_->GetGPUVirtualAddress(),shockwaveResource_->GetGPUVirtualAddress(),
            vignetteResource_->GetGPUVirtualAddress()};
        postEffects_[static_cast<size_t>(registration.type)] = std::make_unique<SinglePassPostEffect>(
            rootSignature_.Get(),registration.pipeline,constants,registration.requiresDepth);
    }
    postEffects_[static_cast<size_t>(PostEffectType::kBloom)] = std::make_unique<BloomPostEffect>(*bloom_);
}

} // cg2Engine 名前空間の終わり
