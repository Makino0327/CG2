#include "CopyImage.hlsli"
#include "RenderDimensions.h"

Texture2D<float4> gTexture : register(t0);
Texture2D<float> gDepthTexture : register(t1);
SamplerState gSampler : register(s0);
SamplerState gSamplerPoint : register(s1);

struct PixelShaderOutput
{
    float4 color : SV_TARGET0;
};

PixelShaderOutput main(VertexShaderOutput input)
{
    PixelShaderOutput output;

    // 輪郭検出に使うPrewittフィルターの幅と重み。
    static const int kKernelWidth = 3;
    static const float kPrewittWeight = 1.0f / 6.0f;
    static const float kOutlineStrength = 100.0f;

    static const float kPrewittHorizontalKernel[kKernelWidth][kKernelWidth] =
    {
        { -kPrewittWeight, 0.0f, kPrewittWeight },
        { -kPrewittWeight, 0.0f, kPrewittWeight },
        { -kPrewittWeight, 0.0f, kPrewittWeight }
    };

    static const float kPrewittVerticalKernel[kKernelWidth][kKernelWidth] =
    {
        { -kPrewittWeight, -kPrewittWeight, -kPrewittWeight },
        { 0.0f, 0.0f, 0.0f },
        { kPrewittWeight, kPrewittWeight, kPrewittWeight }
    };

    const float2 uvStepSize = 1.0f / float2(CG2_RENDER_WIDTH, CG2_RENDER_HEIGHT);
    float2 difference = float2(0.0f, 0.0f);

    for (int x = 0; x < kKernelWidth; ++x)
    {
        for (int y = 0; y < kKernelWidth; ++y)
        {
            float2 texcoord = input.texcoord + float2(x - 1, y - 1) * uvStepSize;
            float depth = gDepthTexture.Sample(gSamplerPoint, texcoord);
            difference.x += depth * kPrewittHorizontalKernel[x][y];
            difference.y += depth * kPrewittVerticalKernel[x][y];
        }
    }

    float weight = saturate(length(difference) * kOutlineStrength);
    float3 color = gTexture.Sample(gSampler, input.texcoord).rgb;

    output.color.rgb = (1.0f - weight) * color; // エッジが強いほど黒くする
    output.color.a = 1.0f;

    return output;
}
