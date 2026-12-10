#pragma once

#include <array>
#include <memory>

#include "../../engine/3d/obj3d/Object3d.h"

// プレイヤーとゾンビが倒れたとき、床に広がる血だまりを描く。
class BloodPool {
public:
    // 大きな血だまりだけを出すか、小さい血だまりも重ねるかを選ぶ。
    enum class Layers { All, MainOnly };
    static void PreloadAssets();
    void Start(CG2Engine::Object3dCommon* object3dCommon, CG2Engine::Camera* camera = nullptr, Layers layers = Layers::All);
    void SetAnchor(const CG2Engine::Vector3& groundCenter, const CG2Engine::Vector3& forward);
    void Update(float deltaTime);
    void Draw();

    bool IsActive() const { return layerCount_ > 0; }
    float GetTime() const { return time_; }

private:
    struct Layer {
        std::unique_ptr<CG2Engine::Object3d> object;
        float side = 0.0f;
        float forward = 0.0f;
        float maxScale = 1.0f;
        float delay = 0.0f;
        float duration = 1.0f;
        float heightOffset = 0.0f;
    };

    std::array<Layer, 3> layers_{};
    size_t layerCount_ = 0;
    CG2Engine::Vector3 groundCenter_{};
    CG2Engine::Vector3 forward_{ 0.0f, 0.0f, 1.0f };
    float time_ = 0.0f;
};
