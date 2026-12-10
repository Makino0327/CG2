#include "CopyImage.hlsli"
#include "RenderDimensions.h"

Texture2D<float4> gTexture : register(t0);
SamplerState gSampler : register(s0);

cbuffer VignetteData : register(b4)
{
    float gVignetteIntensity;
    float gLowHealth;
    float gTime;
    float gDamageNoise;
};

struct PixelShaderOutput
{
    float4 color : SV_TARGET0;
};

// 被弾ノイズの更新速度と、低体力時の鼓動の設定。
static const float kNoiseFramesPerSecond = 48.0f;
static const float kNoiseBandHeight = 3.0f;
static const float kHorizontalDisruption = 0.008f;
static const float kChromaticShift = 0.003f;
static const float kUvEdgeInset = 0.001f;
static const float kUvEdgeLimit = 0.999f;
static const float2 kGrainFrameOffset = float2(37.0f,19.0f);
static const float kVignetteNormalization = 16.0f;
static const float kVignetteExponent = 0.8f;
static const float2 kHeartbeatPhases = float2(0.12f,0.31f);
static const float2 kHeartbeatWidths = float2(0.05f,0.075f);
static const float kSecondBeatStrength = 0.65f;
static const float kMinBorderWidth = 0.12f;
static const float kMaxBorderWidth = 0.26f;
static const float kBeatBorderExpansion = 0.018f;
static const float kBorderOpacity = 0.30f;
static const float kBeatOpacityGain = 0.42f;
static const float3 kDangerBorderColor = float3(0.22f,0.002f,0.006f);
static const float2 kDamageHashDirection = float2(127.1f,311.7f);
static const float kDamageHashMultiplier = 43758.5453f;

// フレームと画素の位置から、砂嵐と横方向の乱れを作る。
float DamageRandom(float2 position)
{
    return frac(sin(dot(position,kDamageHashDirection))*kDamageHashMultiplier);
}

PixelShaderOutput main(VertexShaderOutput input)
{
    PixelShaderOutput output;

    float2 uv = input.texcoord;
    // 固定解像度の画面を基準にノイズのピクセル座標を求める。
    const float2 pixelPosition = input.texcoord * float2(CG2_RENDER_WIDTH, CG2_RENDER_HEIGHT);
    const float noiseFrame = floor(gTime*kNoiseFramesPerSecond);
    if (gDamageNoise > 0.0f)
    {
        // 被弾直後だけ数ピクセル横に乱し、細い色ずれを加える。
        const float row = floor(pixelPosition.y/kNoiseBandHeight);
        uv.x += (DamageRandom(float2(row,noiseFrame))-0.5f)*gDamageNoise*kHorizontalDisruption;
    }
    uv = clamp(uv,kUvEdgeInset,kUvEdgeLimit);
    output.color = gTexture.Sample(gSampler,uv);
    if (gDamageNoise > 0.0f)
    {
        const float shift = gDamageNoise*kChromaticShift;
        output.color.r = gTexture.Sample(gSampler,clamp(uv+float2(shift,0),kUvEdgeInset,kUvEdgeLimit)).r;
        output.color.b = gTexture.Sample(gSampler,clamp(uv-float2(shift,0),kUvEdgeInset,kUvEdgeLimit)).b;
        const float grain = DamageRandom(floor(pixelPosition)+noiseFrame*kGrainFrameOffset)-0.5f;
        output.color.rgb = saturate(output.color.rgb+grain*gDamageNoise);
    }

    // 中心から離れるほど小さくなる値を作る
    float2 correct = input.texcoord * (1.0f - input.texcoord.yx);

    // 中心付近が1.0、端に近いほど0.0に近づく値に調整する
    float vignette = correct.x * correct.y * kVignetteNormalization;

    // powで暗くなり方を調整し、saturateで0.0から1.0の範囲に収める
    vignette = saturate(pow(vignette, kVignetteExponent));

    // 元画像のRGBにヴィネッティング係数を掛けて、画面端を暗くする
    float vignetteRate = saturate(gVignetteIntensity);
    output.color.rgb *= lerp(1.0f, vignette, vignetteRate);

    // 二つの短い山で「ドクッ、ドクッ」という鼓動を作り、余韻を残して弱まらせる。
    const float phase = frac(gTime);
    const float2 beatDistance = (phase-kHeartbeatPhases)/kHeartbeatWidths;
    const float2 beats = exp(-beatDistance*beatDistance);
    const float heartbeat = saturate(beats.x+beats.y*kSecondBeatStrength);
    const float danger = saturate(gLowHealth);
    // 体力が減るほど赤い範囲と濃さを増やし、鼓動に合わせて縁が少し内側へ広がる。
    const float2 borderDistance = min(input.texcoord,1.0f-input.texcoord);
    const float borderWidth = lerp(kMinBorderWidth,kMaxBorderWidth,danger)+heartbeat*kBeatBorderExpansion*danger;
    const float border = 1.0f-smoothstep(0.0f,borderWidth,min(borderDistance.x,borderDistance.y));
    const float redOpacity = border*danger*(kBorderOpacity+kBeatOpacityGain*heartbeat);
    // 赤の明るさを抑え、暗い血の色に近い落ち着いた縁にする。
    output.color.rgb = lerp(output.color.rgb,kDangerBorderColor,redOpacity);

    return output;
}
