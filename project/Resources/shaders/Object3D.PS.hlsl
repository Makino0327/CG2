#include "Object3d.hlsli"
#include "ShadowMap.hlsli"

struct Material
{
    float4 color;
    int lightingType;
    float3 padding;
    float environmentCoefficient;
    float3 padding2;
    float4x4 uvTransform;
};

ConstantBuffer<Material> gMaterial : register(b0);
ConstantBuffer<DirectionalLight> gDirectionalLight : register(b1);
ConstantBuffer<CameraForGPU> gCamera : register(b3);
Texture2D<float4> gTexture : register(t1);
TextureCube<float4> gEnvironmentTexture : register(t2);

SamplerState gSampler : register(s0);

// C++のMuzzleLightParametersと同じ配置。発射時だけ周囲を照らす。
cbuffer MuzzleLightParameters : register(b6)
{
    float3 gMuzzleLightPosition;
    float gMuzzleLightRadius;
    float3 gMuzzleLightColor;
    float gMuzzleLightIntensity;
};

// オブジェクトごとに設定されるディゾルブ用パラメータ
cbuffer DissolveParameter : register(b4)
{
    float gDissolveThreshold;
    float gDissolveEdgeWidth;
    uint gDissolveEnabled;
    float gDissolvePadding;
    float4 gDissolveEdgeColor;
};


// アルファ抜きと銃口ライトの減衰・鏡面反射を調整する。
static const float kAlphaCutoff = 0.1f;
static const float kMuzzleDistanceEpsilon = 0.001f;
static const float kMuzzleFalloff = 0.08f;
static const float kHalfVectorEpsilon = 0.0001f;
static const float kMuzzleSpecularExponent = 24.0f;
static const float kMuzzleSpecularGain = 0.18f;

struct PixelShaderOutput
{
    float4 color : SV_TARGET0;
};

PixelShaderOutput main(VertexShaderOutput input)
{
    PixelShaderOutput output;

    float4 uv = mul(float4(input.texcoord, 0, 1), gMaterial.uvTransform);
    float4 textureColor = gTexture.Sample(gSampler, uv.xy);

    if (textureColor.a <= kAlphaCutoff)
    {
        discard;
    }

    float dissolveEdge = 0.0f;
    if (gDissolveEnabled != 0)
    {
        // UV座標からオブジェクトごとに使える疑似ノイズを作る
        float dissolveMask =
            frac(sin(dot(input.texcoord, float2(12.9898f, 78.233f))) * 43758.5453f);

        // 進行度より小さいノイズ領域を描画しない
        if (dissolveMask < gDissolveThreshold)
        {
            discard;
        }

        // 消える領域との境界だけを発光色として残す
        dissolveEdge = 1.0f - smoothstep(
            gDissolveThreshold,
            gDissolveThreshold + gDissolveEdgeWidth,
            dissolveMask);
    }

    float3 normal = normalize(input.normal);
    float3 lightDir = normalize(-gDirectionalLight.direction);

    float ndotl = saturate(dot(normal, lightDir));

    float lighting = 1.0f; // None用

    if (gMaterial.lightingType == 1)
    {
        // Lambert
        lighting = ndotl;
    }
    else if (gMaterial.lightingType == 2)
    {
        // Half Lambert
        lighting = pow(ndotl * 0.5f + 0.5f, 2.0f);
    }
    else
    {
        // None: ライト計算しない
        lighting = 1.0f;
    }

    float3 baseColor = gMaterial.color.rgb * textureColor.rgb;
    float3 cameraToPosition = normalize(input.worldPosition - gCamera.worldPosition);
    float3 reflectedVector = reflect(cameraToPosition, normal);
    float3 environmentColor =
        gEnvironmentTexture.Sample(gSampler, reflectedVector).rgb *
        gMaterial.environmentCoefficient;

    float3 finalColor =
        (gMaterial.lightingType == 0)
        ? baseColor
        : baseColor * gDirectionalLight.color.rgb * gDirectionalLight.intensity * lighting;

    // 光を遮られた面だけ暗くし、環境反射や発光色はそのまま残す。
    if (gMaterial.lightingType != 0) {
        finalColor *= GetShadowVisibility(input.worldPosition, normal);

        // 銃口へ向いた面だけを照らし、距離が離れるほど滑らかに弱める。
        // 太陽用の影とは分け、日陰にいる時も発射炎の光が当たるようにする。
        if (gMuzzleLightIntensity > 0.0f) {
            float3 toMuzzle = gMuzzleLightPosition - input.worldPosition;
            float distanceToMuzzle = length(toMuzzle);
            float3 muzzleDirection = toMuzzle / max(distanceToMuzzle, kMuzzleDistanceEpsilon);
            float rangeFalloff = saturate(1.0f - distanceToMuzzle / max(gMuzzleLightRadius, kMuzzleDistanceEpsilon));
            float attenuation = rangeFalloff * rangeFalloff /
                (1.0f + distanceToMuzzle * distanceToMuzzle * kMuzzleFalloff);
            float diffuse = saturate(dot(normal, muzzleDirection));

            // 暗い銃にも発射光の反射が見えるよう、面の明るさに小さなハイライトを加える。
            float3 halfVector = muzzleDirection - cameraToPosition;
            halfVector *= rsqrt(max(dot(halfVector, halfVector), kHalfVectorEpsilon));
            float specular = pow(saturate(dot(normal, halfVector)), kMuzzleSpecularExponent) * diffuse;
            finalColor += (baseColor * diffuse + kMuzzleSpecularGain * specular) * gMuzzleLightColor *
                gMuzzleLightIntensity * attenuation;
        }
    }
    finalColor += environmentColor;

    // ディゾルブ境界色はライトの影響を受けない加算色として扱う
    finalColor += dissolveEdge * gDissolveEdgeColor.rgb;

    output.color = float4(finalColor, gMaterial.color.a * textureColor.a);
    return output;
}




