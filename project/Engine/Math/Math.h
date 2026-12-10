#pragma once

namespace cg2Engine {

struct Vector4 {
	float x, y, z, w;
};

struct Vector3 {
	float x, y, z;
};

struct Vector2 {
	float x, y;
};

struct Quaternion {
	float x, y, z, w;
};


struct Matrix4x4 {
	float m[4][4];
};

struct Matrix3x3 {
	float m[3][3];
};

struct Transform {
	Vector3 scale;
	Vector3 rotate;
	Vector3 translate;
};

struct EulerTransform {
	Vector3 scale;
	Vector3 rotate;
	Vector3 translate;
};

struct QuaternionTransform {
	Vector3 scale;
	Quaternion rotate;
	Vector3 translate;
};


Matrix4x4 MakeIdentity4x4();
Matrix4x4 MakeAffineMatrix(const Vector3& scale, const Vector3& rotate, const Vector3& translate);
Matrix4x4 MakePerspectiveFovMatrix(float fovY, float aspect, float nearZ, float farZ);
Matrix4x4 MakeOrthographicMatrix(float left, float top, float right, float bottom, float nearZ, float farZ);
Matrix4x4 Multiply(const Matrix4x4& a, const Matrix4x4& b);
Matrix4x4 Inverse(const Matrix4x4& m);
Vector3 Normalize(const Vector3& v);
Quaternion Normalize(const Quaternion& q);
Matrix4x4 MakeScaleMatrix(const Vector3& scale);
Matrix4x4 MakeRotateZMatrix(float angle);
Matrix4x4 MakeTranslateMatrix(const Vector3& translate);
Vector3 Add(const Vector3& a, const Vector3& b);
Vector3 AddVector(const Vector3& v, float scalar);
// Math.h

Matrix4x4 MakeRotateYMatrix(float radian);   // ★追加

Vector3 Lerp(const Vector3& a, const Vector3& b, float t);
float Dot(const Quaternion& q0, const Quaternion& q1);
Quaternion Slerp(const Quaternion& q0, const Quaternion& q1, float t);

Matrix4x4 MakeRotateMatrix(const Quaternion& quaternion);
Matrix4x4 MakeAffineMatrix(const Vector3& scale, const Quaternion& rotate, const Vector3& translate);

} // cg2Engine 名前空間の終わり
