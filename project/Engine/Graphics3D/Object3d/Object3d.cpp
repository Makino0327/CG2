#include <cstdint>
#include "Object3d.h"
#include "Object3dBindings.h"
#include "../../../Resources/shaders/ComputeThreadGroups.h"
#include "../../Utils/FrameTiming.h"
#include "Object3dCommon.h"
#include "../Model/Model.h"
#include "../Model/ModelManager.h"
#include <algorithm>

#ifdef USE_IMGUI
#include "../../../externals/imgui/imgui.h"
#endif

namespace cg2Engine {

// Shared light intensity for all Object3d instances.
float Object3d::sLightIntensity = 0.5f;

void Object3d::Initialize(Object3dCommon* object3dCommon) {
    object3dCommon_ = object3dCommon;

    camera_ = object3dCommon_->GetDefaultCamera();

    transform_ = { {1.0f, 1.0f, 1.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f} };
    cameraTransform_ = { {1.0f, 1.0f, 1.0f}, {0.3f, 0.0f, 0.0f}, {0.0f, 3.0f, -10.0f} };

    InitializeTransformationMatrix();
    InitializeDirectionalLight();
    InitializeCameraForGPU();
    InitializeMaterial();
    SetEnvironmentTexture(environmentTextureFilePath_);
    InitializeSkinningInformation();

}

void Object3d::Update(const AnimationPoseLayer& poseLayer) {
    assert(transformationMatrixData_);

    Quaternion animationRotate = { 0.0f, 0.0f, 0.0f, 1.0f };
    bool hasAnimationRotate = false;

    if (isAnimationPlaying_ && animation_.duration > 0.0f) {
        // ひとまず 60fps 前提で時刻を進める
        animationTime_ += frameTiming::kSecondsPerFrame;

        // 一度きりの動作は末尾で止め、歩行などだけを繰り返す。
        animationTime_ = isAnimationLooping_
            ? std::fmod(animationTime_, animation_.duration)
            : (std::min)(animationTime_, animation_.duration);
    }

    if (hasSkeleton_ && isAnimationPlaying_ && !animation_.nodeAnimations.empty()) {
        // Skeleton に animation を適用する
        ApplyAnimation(skeleton_, animation_, animationTime_);
    }

    if (hasSkeleton_ && isAnimationPlaying_ && isAnimationOverlayPlaying_) {
        // 足の動作を進めた後、反動に必要な上半身の骨だけを上書きする。
        animationOverlayTime_ += frameTiming::kSecondsPerFrame;
        if (animationOverlayTime_ >= animationOverlay_.duration) {
            animationOverlayTime_ = animationOverlay_.duration;
            isAnimationOverlayPlaying_ = false;
        }
        ApplyAnimation(skeleton_, animationOverlay_, animationOverlayTime_);
    }

    if (!hasSkeleton_ && isAnimationPlaying_ && !animation_.nodeAnimations.empty()) {
        auto it = animation_.nodeAnimations.find(animationNodeName_);

        // 指定した node 名の Animation があるときだけ再生する
        if (it != animation_.nodeAnimations.end()) {
            const NodeAnimation& nodeAnimation = it->second;

            // translate のキーがあれば現在時刻の値を反映する
            if (!nodeAnimation.translate.keyframes.empty()) {
                transform_.translate =
                    CalculateValue(nodeAnimation.translate.keyframes, animationTime_);
            }

            // scale のキーがあれば現在時刻の値を反映する
            if (!nodeAnimation.scale.keyframes.empty()) {
                transform_.scale =
                    CalculateValue(nodeAnimation.scale.keyframes, animationTime_);
            }

            // rotate のキーがあれば現在時刻の値を取得する
            if (!nodeAnimation.rotate.keyframes.empty()) {
                animationRotate =
                    CalculateValue(nodeAnimation.rotate.keyframes, animationTime_);
                hasAnimationRotate = true;
            }
        }
    }

    if (hasSkeleton_) {
        // 構えと射撃の両方を適用してから、腰の回転だけを補正する。
        if (isAnimationParentCorrectionEnabled_ && animationCorrectionJoint_ >= 0) {
            CorrectJointParentRotation(skeleton_, animationCorrectionJoint_, animationReferenceParent_);
        }
        if (isAnimationPlaying_ && animationBlendDuration_ > 0.0f) {
            // 腰の補正と反動を含めた完成姿勢へ補間し、構えの切り替えも滑らかにする。
            animationBlendTime_ += frameTiming::kSecondsPerFrame;
            BlendSkeletonPose(skeleton_, animationBlendSource_, animationBlendTime_ / animationBlendDuration_);
            if (animationBlendTime_ >= animationBlendDuration_) {
                animationBlendDuration_ = 0.0f;
                animationBlendSource_.clear();
            }
        }
        // 移動方向の切り替えを補間した後で、斬撃の姿勢を指定の骨だけに重ねる。
        if (poseLayer.animation) {
            ApplyAnimation(skeleton_, *poseLayer.animation, poseLayer.time, poseLayer.weight);
        }
        // animation 適用後の transform から Skeleton 行列を更新する
        UpdateSkeleton(skeleton_);
    }

    if (hasSkinCluster_) {
        // 現在の Skeleton 状態から SkinCluster を更新する
        UpdateSkinCluster(skinCluster_, skeleton_);
        ApplySkinningCompute();

    }


    Matrix4x4 worldMatrix;


    if (hasAnimationRotate) {
        // アニメーション回転があるときは Quaternion 版を使う
        worldMatrix =
            MakeAffineMatrix(transform_.scale, animationRotate, transform_.translate);
    } else {
        // これまで通り Euler 角版を使う
        worldMatrix =
            MakeAffineMatrix(transform_.scale, transform_.rotate, transform_.translate);
    }

    UpdateTransformMatrix(worldMatrix);
}

void Object3d::UpdateTransform() {
    // 押し戻しの反復回数によって、歩行や射撃の再生速度を変えない。
    UpdateTransformMatrix(MakeAffineMatrix(transform_.scale, transform_.rotate, transform_.translate));
}

void Object3d::UpdateTransform(const Matrix4x4& parentWorld) {
    const auto local = MakeAffineMatrix(transform_.scale, transform_.rotate, transform_.translate);
    UpdateTransformMatrix(Multiply(local, parentWorld));
}

void Object3d::UpdateTransformMatrix(const Matrix4x4& baseWorldMatrix) {
    assert(transformationMatrixData_);
    // モデルの拡大時も足元を合わせ、当たり判定が使うtransformは維持する。
    const Matrix4x4 worldMatrix = Multiply(MakeTranslateMatrix(modelOffset_), baseWorldMatrix);

    Matrix4x4 worldViewProjectionMatrix;

    if (camera_) {
        const Matrix4x4& vp = camera_->GetViewProjectionMatrix();
        viewProjectionMatrix_ = vp;
        worldViewProjectionMatrix = Multiply(worldMatrix, vp);
    } else {
        worldViewProjectionMatrix = worldMatrix;
        viewProjectionMatrix_ = MakeIdentity4x4();
    }

    transformationMatrixData_->wvp = worldViewProjectionMatrix;
    transformationMatrixData_->world = worldMatrix;

    if (cameraData_) {
        cameraData_->worldPosition = camera_ ? camera_->GetTranslate() : Vector3{ 0.0f, 0.0f, 0.0f };
        cameraData_->padding = 0.0f;
    }
}

// 省略するメッシュ名の接頭辞を描画中だけ参照する。
void Object3d::Draw(const std::string_view& hiddenMeshPrefix) {
    assert(object3dCommon_);
    DirectXCommon* dxCommon = object3dCommon_->GetDxCommon();
    ID3D12GraphicsCommandList* commandList = dxCommon->GetCommandList();

    object3dCommon_->CommonDrawSetting();

    // 明るさと影の向きに、同じ平行光源を使う。
    directionalLightData_->direction = object3dCommon_->GetLightDirection();
    directionalLightData_->intensity = sLightIntensity;

    commandList->SetGraphicsRootConstantBufferView(
        object3dBinding::kMaterial, materialResource_->GetGPUVirtualAddress());
    commandList->SetGraphicsRootConstantBufferView(
        object3dBinding::kDirectionalLight, directionalLightResource_->GetGPUVirtualAddress());
    commandList->SetGraphicsRootConstantBufferView(
        object3dBinding::kTransform, transformationMatrixResource_->GetGPUVirtualAddress());
    commandList->SetGraphicsRootConstantBufferView(
        object3dBinding::kCamera, cameraResource_->GetGPUVirtualAddress());
    // このオブジェクト専用のディゾルブ設定をb4へ渡す
    commandList->SetGraphicsRootConstantBufferView(
        object3dBinding::kDissolve, dissolveResource_->GetGPUVirtualAddress());

    if (model_) {
        // モデルに設定されているテクスチャを t1 に設定する
        commandList->SetGraphicsRootDescriptorTable(
            object3dBinding::kModelTexture,
            TextureManager::GetInstance()->GetSrvHandleGPU(
                model_->GetModelData().material.textureFilePath));
    }

    // 環境マップを t2 に設定する
    commandList->SetGraphicsRootDescriptorTable(
        object3dBinding::kEnvironment,
        TextureManager::GetInstance()->GetSrvHandleGPU(environmentTextureFilePath_));

    if (model_) {
        if (hasSkinCluster_) {
            // Skinning 用の influence VBV も渡して描画する。メッシュごとの色は専用のバッファへ書く。
            model_->DrawWithSkinnedVertexBuffer(skinCluster_.skinnedVertexBufferView, materialData_->color,
                hiddenMeshPrefix, PrepareMeshMaterials());

        } else {
            // 個別の色が必要なモデルだけ、専用の定数バッファを使う。
            model_->Draw(materialData_->color,
                usePerObjectMeshMaterials_ ? PrepareMeshMaterials() : Model::MeshMaterialBuffer{});
        }
    }
}




MaterialData Object3d::LoadMaterialTemplateFile(
    const std::string& directoryPath,
    const std::string& mtlFileName,
    MaterialData& material) {
    std::ifstream file(directoryPath + "/" + mtlFileName);
    if (!file.is_open()) {
        return material;
    }

    std::string line;
    while (std::getline(file, line)) {
        std::istringstream s(line);
        std::string id;
        s >> id;

        if (id == "map_Kd") {
            std::string texName;
            s >> texName;
            material.textureFilePath = directoryPath + "/" + texName;
        }
    }

    return material;
}

void Object3d::InitializeTransformationMatrix() {
    DirectXCommon* dxCommon = object3dCommon_->GetDxCommon();

    transformationMatrixResource_ =
        dxCommon->CreateBufferResource(sizeof(TransformationMatrix));

    transformationMatrixResource_->Map(
        0, nullptr,
        reinterpret_cast<void**>(&transformationMatrixData_));

    transformationMatrixData_->wvp = MakeIdentity4x4();
    transformationMatrixData_->world = MakeIdentity4x4();
}

void Object3d::InitializeDirectionalLight() {
    DirectXCommon* dxCommon = object3dCommon_->GetDxCommon();

    directionalLightResource_ =
        dxCommon->CreateBufferResource(sizeof(DirectionalLight));

    directionalLightResource_->Map(
        0, nullptr,
        reinterpret_cast<void**>(&directionalLightData_));

    directionalLightData_->color = Vector4(1.0f, 1.0f, 1.0f, 1.0f);
    directionalLightData_->direction = Vector3(0.0f, -1.0f, 0.0f);
    directionalLightData_->intensity = sLightIntensity;
}

void Object3d::InitializeCameraForGPU() {
    DirectXCommon* dxCommon = object3dCommon_->GetDxCommon();

    cameraResource_ = dxCommon->CreateBufferResource(sizeof(CameraForGPU));
    cameraResource_->Map(0, nullptr, reinterpret_cast<void**>(&cameraData_));

    cameraData_->worldPosition = { 0.0f, 0.0f, 0.0f };
    cameraData_->padding = 0.0f;
}

Object3d::~Object3d() {
    // スキニングの命令はこのフレームの更新中に積まれている可能性があるため、
    // 命令が参照する定数バッファもGPUの完了まで残す。
    if (object3dCommon_) {
        if (hasSkinCluster_) { object3dCommon_->RetireResource(skinningInformationResource_); }
        object3dCommon_->RetireResource(meshMaterialResource_);
    }
    ReleaseSkinCluster();
}

Model::MeshMaterialBuffer Object3d::PrepareMeshMaterials() {
    if (!model_ || !object3dCommon_) { return {}; }
    const size_t meshCount = model_->GetModelData().meshes.size();
    if (!meshMaterialResource_ || meshMaterialCount_ != meshCount) {
        // 差し替え前のバッファは、すでに積んだ描画命令が参照している可能性がある。
        object3dCommon_->RetireResource(meshMaterialResource_);
        meshMaterialResource_ = object3dCommon_->GetDxCommon()->CreateBufferResource(
            Model::kMeshMaterialStride * meshCount);
        meshMaterialResource_->Map(0, nullptr, reinterpret_cast<void**>(&meshMaterialData_));
        meshMaterialCount_ = meshCount;
    }
    return { meshMaterialData_, meshMaterialResource_->GetGPUVirtualAddress() };
}

void Object3d::ReleaseSkinCluster() {
    if (!hasSkinCluster_) { return; }
    hasSkinCluster_ = false;
    // 敵の出現や再読み込みで作り直してもSRVの番号を使い切らないよう、使い終わったら返す。
    // このフレームの更新で積んだスキニングの命令が残っているため、解放は次のフレームまで待つ。
    if (object3dCommon_) { object3dCommon_->RetireSkinCluster(std::move(skinCluster_)); }
    skinCluster_ = {};
}

void Object3d::SetModel(const std::string& filePath) {
    model_ = ModelManager::GetInstance()->FindModel(filePath);

    hasSkeleton_ = false;
    ReleaseSkinCluster();

    if (model_) {
        const ModelData& modelData = model_->GetModelData();

        // rootNode に名前や子が入っていれば Skeleton を作る
        if (!modelData.rootNode.name.empty() || !modelData.rootNode.children.empty()) {
            skeleton_ = CreateSkeleton(modelData.rootNode);
            UpdateSkeleton(skeleton_);
            hasSkeleton_ = true;
        }

        // Skeleton と skinClusterData の両方があるなら SkinCluster を作る
        if (hasSkeleton_ && !modelData.skinClusterData.empty()) {
            skinCluster_ = CreateSkinCluster(
                object3dCommon_->GetDxCommon(),
                object3dCommon_->GetSrvManager(),
                skeleton_,
                modelData);

            hasSkinCluster_ = true;
        }
    }
}

void Object3d::ResetSkeletonPose() {
    // 初期化や復活で姿勢を戻す場合は、以前の切り替えを引き継がない。
    animationBlendDuration_ = 0.0f;
    animationBlendSource_.clear();
    if (!model_) {
        return;
    }

    const ModelData& modelData = model_->GetModelData();
    if (modelData.rootNode.name.empty() && modelData.rootNode.children.empty()) {
        return;
    }

    // Skeletonをモデル読み込み時のTRSへ作り直してTポーズに戻す
    skeleton_ = CreateSkeleton(modelData.rootNode);
    UpdateSkeleton(skeleton_);
    hasSkeleton_ = true;
}

void Object3d::TransitionToAnimation(const Animation& animation, float seconds, bool preservePhase) {
    const float phase = preservePhase && animation_.duration > 0.0f
        ? animationTime_ / animation_.duration : 0.0f;
    // 補間途中に別の操作が来ても、最後に表示した姿勢から次の切り替えを始める。
    std::vector<QuaternionTransform> displayedPose;
    displayedPose.reserve(skeleton_.joints.size());
    for (const Joint& joint : skeleton_.joints) { displayedPose.push_back(joint.transform); }
    ResetSkeletonPose();
    animation_ = animation;
    animationTime_ = phase * animation_.duration;
    isAnimationPlaying_ = true;
    if (hasSkeleton_ && seconds > 0.0f && displayedPose.size() == skeleton_.joints.size()) {
        animationBlendSource_ = std::move(displayedPose);
        animationBlendTime_ = 0.0f;
        animationBlendDuration_ = seconds;
    }
}

void Object3d::SetAnimationParentReference(const std::string& jointName, const Animation& reference) {
    animationCorrectionJoint_ = -1;
    const auto found = skeleton_.jointMap.find(jointName);
    if (!hasSkeleton_ || found == skeleton_.jointMap.end()) { return; }
    Skeleton referenceSkeleton = skeleton_;
    ApplyAnimation(referenceSkeleton, reference, 0.0f);
    animationCorrectionJoint_ = found->second;
    const auto parent = referenceSkeleton.joints[animationCorrectionJoint_].parent;
    animationReferenceParent_ = parent
        ? GetJointModelRotation(referenceSkeleton, *parent)
        : Quaternion{ 0.0f, 0.0f, 0.0f, 1.0f };
}
void Object3d::SetTexture(const std::string& filePath) {
    TextureManager* texMan = TextureManager::GetInstance();
    texMan->LoadTexture(filePath);

    if (model_) {
        model_->SetTextureIndex(texMan->GetTextureIndexByFilePath(filePath));
    }
}

void Object3d::InitializeMaterial() {
    DirectXCommon* dxCommon = object3dCommon_->GetDxCommon();

    materialResource_ = dxCommon->CreateBufferResource(sizeof(Material));
    materialResource_->Map(0, nullptr, reinterpret_cast<void**>(&materialData_));

    materialData_->color = Vector4(1, 1, 1, 1);
    materialData_->lightingType = static_cast<std::int32_t>(LightingType::kHalfLambert);
    materialData_->environmentCoefficient = 0.0f;
    materialData_->uvTransform = MakeIdentity4x4();

    // ディゾルブを使わない通常表示の状態で初期化する
    dissolveResource_ = dxCommon->CreateBufferResource(sizeof(DissolveData));
    dissolveResource_->Map(0, nullptr, reinterpret_cast<void**>(&dissolveData_));
    dissolveData_->threshold = 0.0f;
    dissolveData_->edgeWidth = 0.04f;
    dissolveData_->isEnabled = 0;
    dissolveData_->padding = 0.0f;
    dissolveData_->edgeColor = Vector4(1.0f, 0.85f, 0.35f, 1.0f);
}

void Object3d::SetColor(const Vector4& color) {
    if (materialData_) {
        materialData_->color = color;
    }
}

void Object3d::SetEnvironmentTexture(const std::string& filePath) {
    environmentTextureFilePath_ = filePath;
    TextureManager::GetInstance()->LoadTexture(environmentTextureFilePath_);
}

void Object3d::SetLightingType(LightingType lightingType) {
    if (materialData_) {
        materialData_->lightingType = static_cast<std::int32_t>(lightingType);
    }
}

void Object3d::SetEnvironmentCoefficient(float coefficient) {
    if (materialData_) {
        materialData_->environmentCoefficient = coefficient;
    }
}

void Object3d::SetDissolveEnabled(bool enabled) {
    if (dissolveData_) {
        // HLSL側で扱いやすいように真偽値を0か1で保存する
        dissolveData_->isEnabled = enabled ? 1u : 0u;
    }
}

void Object3d::SetDissolveThreshold(float threshold) {
    if (dissolveData_) {
        // 想定外の値で全体が消えないよう0.0fから1.0fへ制限する
        if (threshold < 0.0f) {
            threshold = 0.0f;
        } else if (threshold > 1.0f) {
            threshold = 1.0f;
        }
        dissolveData_->threshold = threshold;
    }
}

void Object3d::SetDissolveEdgeWidth(float edgeWidth) {
    if (dissolveData_) {
        // 境界幅が負にならないようにする
        dissolveData_->edgeWidth = edgeWidth < 0.0f ? 0.0f : edgeWidth;
    }
}

void Object3d::SetDissolveEdgeColor(const Vector4& edgeColor) {
    if (dissolveData_) {
        // ディゾルブ境界へ加算する色を保存する
        dissolveData_->edgeColor = edgeColor;
    }
}

void Object3d::DrawInstanced(UINT instanceCount) {
    assert(object3dCommon_);
    DirectXCommon* dxCommon = object3dCommon_->GetDxCommon();
    ID3D12GraphicsCommandList* commandList = dxCommon->GetCommandList();

    object3dCommon_->CommonDrawSetting();

    // インスタンシング描画も、影と同じ光の向きにそろえる。
    directionalLightData_->direction = object3dCommon_->GetLightDirection();
    directionalLightData_->intensity = sLightIntensity;

    commandList->SetGraphicsRootConstantBufferView(
        object3dBinding::kMaterial, materialResource_->GetGPUVirtualAddress());
    commandList->SetGraphicsRootConstantBufferView(
        object3dBinding::kDirectionalLight, directionalLightResource_->GetGPUVirtualAddress());
    commandList->SetGraphicsRootConstantBufferView(
        object3dBinding::kTransform, transformationMatrixResource_->GetGPUVirtualAddress());
    commandList->SetGraphicsRootConstantBufferView(
        object3dBinding::kCamera, cameraResource_->GetGPUVirtualAddress());
    // インスタンシング描画でも同じディゾルブ設定をb4へ渡す
    commandList->SetGraphicsRootConstantBufferView(
        object3dBinding::kDissolve, dissolveResource_->GetGPUVirtualAddress());

    if (model_) {
        // モデルに設定されているテクスチャを t1 に設定する
        commandList->SetGraphicsRootDescriptorTable(
            object3dBinding::kModelTexture,
            TextureManager::GetInstance()->GetSrvHandleGPU(
                model_->GetModelData().material.textureFilePath));
    }

    // 環境マップを t2 に設定する
    commandList->SetGraphicsRootDescriptorTable(
        object3dBinding::kEnvironment,
        TextureManager::GetInstance()->GetSrvHandleGPU(environmentTextureFilePath_));

    if (model_) {
        if (hasSkinCluster_) {
            // Skinning 用の influence VBV も渡して描画する
            model_->DrawInstancedWithSkinnedVertexBuffer(
                instanceCount,
                skinCluster_.skinnedVertexBufferView,
                materialData_->color,
                PrepareMeshMaterials());

        } else {
            // 通常のインスタンシング描画を行う
            model_->DrawInstanced(instanceCount, materialData_->color);
        }
    }
}




// ComputeShader に渡す頂点数情報の定数バッファを初期化する
void Object3d::InitializeSkinningInformation() {
    DirectXCommon* dxCommon = object3dCommon_->GetDxCommon();

    skinningInformationResource_ =
        dxCommon->CreateBufferResource(sizeof(SkinningInformationForGPU));

    skinningInformationResource_->Map(
        0,
        nullptr,
        reinterpret_cast<void**>(&skinningInformationData_));

    skinningInformationData_->numVertices = 0;
    skinningInformationData_->padding[0] = 0;
    skinningInformationData_->padding[1] = 0;
    skinningInformationData_->padding[2] = 0;
}

// ComputeShader でスキニングを実行する
void Object3d::ApplySkinningCompute() {
    if (!hasSkinCluster_ || !model_) {
        return;
    }

    ID3D12GraphicsCommandList* commandList =
        object3dCommon_->GetDxCommon()->GetCommandList();

    const ModelData& modelData = model_->GetModelData();
    uint32_t vertexCount = GetSkinClusterVertexCount(modelData);

    // 頂点が無い場合は ComputeShader を起動しない
    if (vertexCount == 0) {
        return;
    }

    // ComputeShader に渡す頂点数を更新する
    skinningInformationData_->numVertices = vertexCount;

    // ComputeShader 用の RootSignature と PSO を設定する
    object3dCommon_->SkinningComputeSetting();

    // UAV へ書き込む前に Compute 用状態へ遷移する
    D3D12_RESOURCE_BARRIER barrierToUav{};
    barrierToUav.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrierToUav.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
    barrierToUav.Transition.pResource = skinCluster_.skinnedVertexResource.Get();
    barrierToUav.Transition.StateBefore = skinCluster_.skinnedVertexCurrentState;
    barrierToUav.Transition.StateAfter = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    barrierToUav.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    commandList->ResourceBarrier(1, &barrierToUav);

    // 現在の ResourceState を更新する
    skinCluster_.skinnedVertexCurrentState = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;


    // t0 : MatrixPalette
    commandList->SetComputeRootDescriptorTable(
        skinningBinding::kMatrixPalette,
        skinCluster_.paletteSrvHandle.second);

    // t1 : InputVertices
    commandList->SetComputeRootDescriptorTable(
        skinningBinding::kInputVertices,
        model_->GetCombinedVertexSrvHandleGPU());


    // t2 : Influences
    commandList->SetComputeRootDescriptorTable(
        skinningBinding::kInfluences,
        skinCluster_.influenceSrvHandle.second);


    // u0 : OutputVertices
    commandList->SetComputeRootDescriptorTable(
        skinningBinding::kOutputVertices,
        skinCluster_.skinnedVertexUavHandle.second);

    // b0 : SkinningInformation
    commandList->SetComputeRootConstantBufferView(
        skinningBinding::kInformation,
        skinningInformationResource_->GetGPUVirtualAddress());

    // 端数の要素も処理できるよう、グループ数を切り上げる。
    constexpr uint32_t kThreadsPerGroup = CG2_SKINNING_THREADS_PER_GROUP;
    commandList->Dispatch((vertexCount + kThreadsPerGroup - 1) / kThreadsPerGroup, 1, 1);


    // UAV 書き込み完了を保証する
    D3D12_RESOURCE_BARRIER uavBarrier{};
    uavBarrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    uavBarrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
    uavBarrier.UAV.pResource = skinCluster_.skinnedVertexResource.Get();
    commandList->ResourceBarrier(1, &uavBarrier);

    // 描画で読める状態へ戻す
    D3D12_RESOURCE_BARRIER barrierToVertexAndConstantBuffer{};
    barrierToVertexAndConstantBuffer.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrierToVertexAndConstantBuffer.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
    barrierToVertexAndConstantBuffer.Transition.pResource = skinCluster_.skinnedVertexResource.Get();
    barrierToVertexAndConstantBuffer.Transition.StateBefore = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    barrierToVertexAndConstantBuffer.Transition.StateAfter = D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER;
    barrierToVertexAndConstantBuffer.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    commandList->ResourceBarrier(1, &barrierToVertexAndConstantBuffer);

    // 描画用の ResourceState へ戻したことを記録する
    skinCluster_.skinnedVertexCurrentState = D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER;

}

void Object3d::DrawLightImGui() {
#ifdef USE_IMGUI
    if (!directionalLightData_) {
        return;
    }

    ImGui::Begin("Object Light");

    // Edit the shared light intensity from ImGui.
    ImGui::DragFloat("Intensity", &sLightIntensity, 0.01f, 0.0f, 3.0f);

    ImGui::End();
#endif
}

} // cg2Engine 名前空間の終わり
