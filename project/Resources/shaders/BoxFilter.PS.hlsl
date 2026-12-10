#include "CopyImage.hlsli"
#include "RenderDimensions.h"

Texture2D<float4> gTexture : register(t0);
SamplerState gSampler : register(s0);

struct PixelShaderOutput
{
    float4 color : SV_TARGET0;
};

PixelShaderOutput main(VertexShaderOutput input)
{
    PixelShaderOutput output;

    // 中心の周りを一定の半径で走査し、各テクセルに同じ重みを使う。
    static const int kKernelRadius = 2;
    static const int kKernelWidth = kKernelRadius * 2 + 1;
    static const float kSampleWeight = 1.0f / (kKernelWidth * kKernelWidth);

    // 1テクセル分のUV移動量を画面サイズから計算する
    const float2 uvStepSize = 1.0f / float2(CG2_RENDER_WIDTH, CG2_RENDER_HEIGHT);

    // 25マス分の色を足していくため、最初は0で初期化する
    output.color = float4(0.0f, 0.0f, 0.0f, 1.0f);

    // 周囲5x5のテクセルを取得して平均色を作る
    for (int x = 0; x < kKernelWidth; ++x)
    {
        for (int y = 0; y < kKernelWidth; ++y)
        {
            // x,yの0から4を、-2から2の範囲に変換する
            float2 index = float2(float(x - kKernelRadius), float(y - kKernelRadius));

            // 現在のUVから、周囲テクセル分だけずらしたUVを作る
            float2 texcoord = input.texcoord + index * uvStepSize;

            // ずらしたUV位置の色を取得する
            float3 fetchColor = gTexture.Sample(gSampler, texcoord).rgb;

            // 取得した色にカーネルの重みを掛けて加算する
            output.color.rgb += fetchColor * kSampleWeight;
        }
    }

    // アルファ値は元画像の中心ピクセルをそのまま使う
    output.color.a = gTexture.Sample(gSampler, input.texcoord).a;

    return output;
}
