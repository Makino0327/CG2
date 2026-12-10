#pragma once
#include "../../Engine/Math/Math.h"
#include <cmath>

namespace cg2Engine {

class Camera {
private:
    Transform transform_;
    Matrix4x4 worldMatrix_{};
    Matrix4x4 viewMatrix_{};
    Matrix4x4 viewProjectionMatrix_;

    // === プロジェクション行列関連 ===
    Matrix4x4 projectionMatrix_;
    float fovY_;
    float aspectRatio_;
    float nearClip_;
    float farClip_;

    Matrix4x4 billboardMatrix_;

public:
    Camera();

    // 更新
    void Update();


    // === Transform 関連 ===
    void SetRotate(const Vector3& rotate) {
        transform_.rotate = rotate;
    }

    void SetTranslate(const Vector3& translate) {
        transform_.translate = translate;
    }

    // === Projection 関連 ===
    void SetFovY(float fovY) {
        // 透視投影が成立する範囲の角度だけを受け付ける。
        if (std::isfinite(fovY) && fovY > 0.0f && fovY < 3.14159265f) { fovY_ = fovY; }
    }

    void SetAspectRatio(float aspect) {
        // ゼロ除算や無効な縦横比による投影行列の破損を防ぐ。
        if (std::isfinite(aspect) && aspect > 0.0f) { aspectRatio_ = aspect; }
    }

    void SetNearClip(float nearClip) {
        // 手前の面は正の距離とし、奥の面より手前に保つ。
        if (std::isfinite(nearClip) && nearClip > 0.0f && nearClip < farClip_) { nearClip_ = nearClip; }
    }

    void SetFarClip(float farClip) {
        // 奥の面が手前の面を越える状態だけを受け付ける。
        if (std::isfinite(farClip) && farClip > nearClip_) { farClip_ = farClip; }
    }

    // 書き換えは SetRotate / SetTranslate を通し、ここでは読み取りだけを許す
    const Transform& GetTransform() const { return transform_; }

    // === 行列の getter ===
    const Matrix4x4& GetWorldMatrix() const {
        return worldMatrix_;
    }

    const Matrix4x4& GetViewMatrix() const {
        return viewMatrix_;
    }

    const Matrix4x4& GetProjectionMatrix() const {
        return projectionMatrix_;
    }

    const Matrix4x4& GetViewProjectionMatrix() const {
        return viewProjectionMatrix_;
    }

    // === transform材料の getter ===
    Vector3 GetRotate() const {
        return transform_.rotate;
    }

    Vector3 GetTranslate() const {
        return transform_.translate;
    }

    const Matrix4x4& GetBillboardMatrix() const { return billboardMatrix_; }
};

} // cg2Engine 名前空間の終わり
