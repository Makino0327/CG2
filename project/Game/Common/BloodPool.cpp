#include "BloodPool.h"
#include <numbers>

#include <algorithm>
#include <random>

#include "../../Engine/Graphics3D/Model/ModelManager.h"

namespace {
    constexpr char kBloodPoolA[] = "blood/bloodPoolA.obj";
    constexpr char kBloodPoolB[] = "blood/bloodPoolB.obj";
}

void BloodPool::PreloadAssets() {
    auto* models = cg2Engine::ModelManager::GetInstance();
    models->LoadModel(kBloodPoolA);
    models->LoadModel(kBloodPoolB);
}

void BloodPool::Start(cg2Engine::Object3dCommon* object3dCommon, cg2Engine::Camera* camera, Layers layers) {
    time_ = 0.0f;
    layers_ = {};
    layerCount_ = layers == Layers::kMainOnly ? 1 : layers_.size();
    static std::mt19937 sRandomEngine{ std::random_device{}() };
    std::uniform_real_distribution<float> angle(0.0f, (2.0f * std::numbers::pi_v<float>));
    std::uniform_real_distribution<float> variation(0.88f, 1.12f);
    const float sideSign = (sRandomEngine() & 1u) ? 1.0f : -1.0f;

    // 胴体の下の大きな溜まりに、胸側と腰側の小さな溜まりを時間差で重ねる。
    struct LayerSetting {
        const char* model;
        float side, forward, scale, delay, duration;
    };
    const std::array<LayerSetting, 3> settings{{
        { kBloodPoolA, 0.0f, 0.5f, 3.2f, 0.3f, 2.4f },
        { kBloodPoolB, 0.8f * sideSign, 1.6f, 2.2f, 0.6f, 2.8f },
        { kBloodPoolB, -1.0f * sideSign, -0.8f, 1.6f, 0.9f, 3.0f }
    }};

    float heightOffset = 0.012f;
    for (size_t i = 0; i < layerCount_; ++i) {
        const LayerSetting& setting = settings[i];
        Layer& layer = layers_[i];
        layer.object = std::make_unique<cg2Engine::Object3d>();
        layer.object->Initialize(object3dCommon);
        layer.object->SetModel(setting.model);
        if (camera) { layer.object->SetCamera(camera); }
        layer.object->SetLightingType(cg2Engine::LightingType::kHalfLambert);
        // 同じ板を使う別の層と、色や透明度の定数バッファを共有しない。
        layer.object->EnablePerObjectMeshMaterials();
        layer.object->SetRotate({ 0.0f, angle(sRandomEngine), 0.0f });
        layer.side = setting.side;
        layer.forward = setting.forward;
        layer.maxScale = setting.scale * variation(sRandomEngine);
        layer.delay = setting.delay;
        layer.duration = setting.duration * variation(sRandomEngine);
        layer.heightOffset = heightOffset;
        // 板が重なった場所でちらつかないよう、少しずつ高さを変える。
        heightOffset += 0.004f;
    }
}

void BloodPool::SetAnchor(const cg2Engine::Vector3& groundCenter, const cg2Engine::Vector3& forward) {
    groundCenter_ = groundCenter;
    forward_ = forward;
}

void BloodPool::Update(float deltaTime) {
    if (!IsActive()) { return; }

    // 全ての層が広がって色も落ち着いたら、床に残った形を再利用する。
    constexpr float kDarkenTime = 10.0f;
    const float finishTime = kDarkenTime + layers_[layerCount_ - 1].delay;
    if (time_ >= finishTime) { return; }
    time_ = (std::min)(time_ + deltaTime, finishTime);

    const cg2Engine::Vector3 right{ forward_.z, 0.0f, -forward_.x };
    for (size_t i = 0; i < layerCount_; ++i) {
        Layer& layer = layers_[i];
        const float elapsed = time_ - layer.delay;
        if (elapsed <= 0.0f) { continue; }

        // 広がり始めは速く、時間が経つほどゆっくり広がる。
        const float progress = std::clamp(elapsed / layer.duration, 0.0f, 1.0f);
        const float inverse = 1.0f - progress;
        const float scale = layer.maxScale * (0.12f + 0.88f * (1.0f - inverse * inverse * inverse));
        const float alpha = std::clamp(elapsed / 0.3f, 0.0f, 1.0f);
        // 出始めは薄く、乾くにつれて赤黒くなる。
        const float brightness = 2.4f - 0.5f * std::clamp(elapsed / kDarkenTime, 0.0f, 1.0f);

        layer.object->SetTranslate({
            groundCenter_.x + right.x * layer.side + forward_.x * layer.forward,
            groundCenter_.y + layer.heightOffset,
            groundCenter_.z + right.z * layer.side + forward_.z * layer.forward });
        layer.object->SetScale({ scale, 1.0f, scale });
        layer.object->SetColor({ brightness, brightness, brightness, alpha });
    }
}

void BloodPool::Draw() {
    for (size_t i = 0; i < layerCount_; ++i) {
        const Layer& layer = layers_[i];
        // 広がり始める前の層は、床の奥行きに影響しないよう描画を待つ。
        if (time_ <= layer.delay) { continue; }
        layer.object->UpdateTransform();
        layer.object->Draw();
    }
}
