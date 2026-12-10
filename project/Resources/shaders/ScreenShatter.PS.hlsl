#include "ScreenShatterKinds.h"

Texture2D<float4> titleTexture : register(t0);
SamplerState linearSampler : register(s0);
cbuffer Parameters : register(b0) {
    float2 impactUV;
    float elapsed;
    float aspect;
    float breakTime;
};
struct Input {
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
    float3 barycentric : TEXCOORD1;
    float2 appearance : TEXCOORD2;
};

// 着弾点は弾の熱を感じる黄・橙・赤、それ以外の光は白でそろえる。
static const float3 kWhite = float3(1.0, 1.0, 1.0);
// シャッターの緑を、砕けた破片の縁の反射にも使う。
static const float3 kEnergyGreen = float3(0.16, 1.0, 0.42);
static const float3 kHotYellow = float3(1.0, 0.9, 0.35);
static const float3 kHotOrange = float3(1.0, 0.42, 0.05);
static const float3 kHotRed = float3(0.75, 0.06, 0.02);
// 亀裂の伝播、発光、破砕後の減衰を調整する。
static const float kBreakFadeRate = 6.0;
static const float kBulletCoreExponent = 2.5;
static const float kBulletEdgeExponent = 1.2;
static const float kSparkCoreExponent = 1.5;
static const float kChipEdgeSoftness = 0.12;
static const float kChipGlintSlope = 0.45;
static const float kChipGlintExponent = 10.0;
static const float kMinEdgeDerivative = 0.00001;
static const float kCrackEdgeStart = 0.35;
static const float kCrackEdgeEnd = 1.3;
static const float kCrackPropagationRate = 4.5;
static const float kCrackFrontSoftness = 0.035;
static const float kCrackTipFalloff = 40.0;
static const float kCrackFlickerBase = 0.75;
static const float kCrackFlickerAmount = 0.25;
static const float kCrackFlickerFrequency = 55.0;
static const float kCrackWhiteMix = 0.9;
static const float kCrackGreenMix = 0.45;
static const float kCrackGlowBeforeBreak = 0.9;
static const float kCrackGlowAfterBreak = 0.7;
static const float kCrackTipGlow = 2.0;

// 銃弾が作る穴、欠け、熱と閃光の見た目。
static const float kHoleRadius = 0.014;
static const float kHoleWideWobble = 0.19;
static const float kHoleFineWobble = 0.12;
static const float kHoleWideFrequency = 9.0;
static const float kHoleFineFrequency = 17.0;
static const float kChipRadius = 0.030;
static const float kChipWideWobble = 0.18;
static const float kChipFineWobble = 0.10;
static const float kChipWideFrequency = 13.0;
static const float kChipFineFrequency = 23.0;
static const float kChipFadeWidth = 0.008;
static const float kChipGrainBase = 0.65;
static const float kChipGrainAmount = 0.35;
static const float kChipAngularGrain = 31.0;
static const float kChipRadialGrain = 1100.0;
static const float kChipBlend = 0.9;
static const float kHeatRadius = 0.055;
static const float kHeatWideWobble = 0.15;
static const float kHeatFineWobble = 0.08;
static const float kHeatWideFrequency = 7.0;
static const float kHeatFineFrequency = 19.0;
static const float kHeatPhase = 1.7;
static const float kHeatBase = 0.55;
static const float kHeatBrighten = 0.45;
static const float kHeatDecay = 2.5;
static const float kHeatBlendGain = 1.3;
static const float kHeatGlowGain = 0.8;
static const float kHoleEdgeWidth = 0.002;
static const float3 kHoleColor = float3(0.02,0.004,0.0);
static const float kRimFalloff = 600.0;
static const float kRimBrightness = 1.5;
static const float kImpactFlashDecay = 75.0;
static const float kImpactGlowFalloff = 24.0;
static const float kSparkNarrowFalloff = 700.0;
static const float kSparkLongFalloff = 36.0;
static const float kImpactGlowGain = 2.8;
static const float kImpactAmbientDecay = 20.0;
static const float kImpactAmbientGain = 0.85;
static const float kBreakFlashDecay = 16.0;
static const float kBreakFlashGain = 0.9;
static const float kSweepDelay = 0.12;
static const float kSweepSpeed = 1.5;
static const float kSweepStartOffset = 0.2;
static const float kSweepSharpness = 8.0;
static const float kSweepGlow = 0.6;


// 中心からの距離で、黄→橙→赤へ変わる熱の色を返す。
float3 HeatColor(float t) {
    return t < 0.5 ? lerp(kHotYellow, kHotOrange, t * 2.0) : lerp(kHotOrange, kHotRed, t * 2.0 - 1.0);
}

float4 main(Input input) : SV_TARGET {
    float afterBreak = elapsed - breakTime;
    float broken = saturate(afterBreak * kBreakFadeRate);

    // 飛んでいく弾の曳光。先端ほど白く熱く、尾へ向かって橙から赤へ細く消える。
    if (input.appearance.x < CG2_SHATTER_BULLET_APPEARANCE + 0.5f) {
        float along = input.uv.x;
        float across = 1.0 - abs(input.uv.y * 2.0 - 1.0);
        float core = pow(across, kBulletCoreExponent);
        float3 color = lerp(HeatColor(1.0 - along), float3(1.0, 1.0, 0.9), core * along);
        return float4(color * (1.0 + core * along), saturate(pow(across, kBulletEdgeExponent) * (0.25 + 0.75 * along)));
    }

    // 火花は着弾の熱で黄から赤へ、小片は白いガラスとして別々に描く。
    if (input.appearance.x < 0.0) {
        float2 local = input.uv*2.0-1.0;
        if (input.appearance.x > (CG2_SHATTER_SPARK_APPEARANCE + CG2_SHATTER_CHIP_APPEARANCE) * 0.5f) {
            float core = pow(saturate(1.0-abs(local.y)),kSparkCoreExponent);
            float taper = saturate(1.0-abs(local.x));
            return float4(lerp(HeatColor(1.0 - input.appearance.y), kHotYellow, core),
                core*taper*input.appearance.y);
        }
        float chipMask = 1.0-smoothstep(0.0,kChipEdgeSoftness,abs(local.x)-(local.y+1.0)*0.5);
        float glint = pow(saturate(1.0-abs(local.x+local.y*kChipGlintSlope)),kChipGlintExponent);
        return float4(lerp(float3(0.7,0.7,0.7),kWhite,glint),
            chipMask*input.appearance.y);
    }
    float3 color = titleTexture.Sample(linearSampler, input.uv).rgb * input.appearance.x;
    // 弾が届く前は、ヒビも閃光もない元のタイトル画面のままにする。
    if (elapsed < 0.0) {
        return float4(color, input.appearance.y);
    }
    float2 offset = (input.uv-impactUV)*float2(aspect,1.0);
    float radius = length(offset);

    // 三角形の境界を白く光るヒビにし、溜めの間に着弾点から外へ走らせる。
    float3 edgeDistance = input.barycentric / max(fwidth(input.barycentric), kMinEdgeDerivative);
    float edge = 1.0-smoothstep(kCrackEdgeStart,kCrackEdgeEnd,min(edgeDistance.x,min(edgeDistance.y,edgeDistance.z)));
    float front = elapsed * kCrackPropagationRate;
    float crack = edge*(1.0-smoothstep(front,front+kCrackFrontSoftness,radius));
    // ヒビの先端をひときわ明るくし、走っている勢いを見せる。
    float tip = edge * exp(-abs(radius - front) * kCrackTipFalloff) * (1.0 - broken);
    // 溜めの間はヒビを細かく明滅させ、割れた後は破片の縁として白く光らせる。
    float flicker = kCrackFlickerBase + kCrackFlickerAmount * sin(elapsed * kCrackFlickerFrequency);
    color = lerp(color, kWhite, crack * kCrackWhiteMix);
    // ヒビの先端と割れた縁を、白と緑の強い光で浮かび上がらせる。
    color += lerp(kWhite, kEnergyGreen, broken*kCrackGreenMix)
        * (crack * lerp(kCrackGlowBeforeBreak * flicker, kCrackGlowAfterBreak, broken) + tip * kCrackTipGlow);

    // 黒い弾痕を大きめに残し、その周囲を白く砕いて着弾箇所を読み取りやすくする。
    float angle = atan2(offset.y,offset.x);
    float holeRadius = kHoleRadius*(1.0+kHoleWideWobble*sin(angle*kHoleWideFrequency)+kHoleFineWobble*sin(angle*kHoleFineFrequency));
    float chippedRadius = kChipRadius*(1.0+kChipWideWobble*sin(angle*kChipWideFrequency)+kChipFineWobble*sin(angle*kChipFineFrequency));
    float chipped = 1.0-smoothstep(chippedRadius-kChipFadeWidth,chippedRadius,radius);
    float grain = kChipGrainBase+kChipGrainAmount*sin(angle*kChipAngularGrain+radius*kChipRadialGrain);
    color = lerp(color,float3(0.85,0.85,0.85)*grain,chipped*kChipBlend);

    // 弾痕のまわりは弾の熱で赤熱させる。内側ほど黄色く、外へ向かって赤く冷め、時間とともに暗くなる。
    float heatRadius = kHeatRadius * (1.0 + kHeatWideWobble * sin(angle * kHeatWideFrequency + kHeatPhase) + kHeatFineWobble * sin(angle * kHeatFineFrequency));
    float heatT = saturate((radius - holeRadius) / heatRadius);
    float heat = (1.0 - smoothstep(0.0, 1.0, heatT)) * (kHeatBase + kHeatBrighten * exp(-elapsed * kHeatDecay));
    color = lerp(color, HeatColor(heatT), saturate(heat * kHeatBlendGain));
    color += HeatColor(heatT) * heat * kHeatGlowGain;

    float hole = 1.0-smoothstep(holeRadius,holeRadius+kHoleEdgeWidth,radius);
    color = lerp(color,kHoleColor,hole);
    // 弾痕の縁は一番熱い黄色で光らせる。
    float rim = exp(-abs(radius-holeRadius-kHoleEdgeWidth)*kRimFalloff);
    color += rim*kHotYellow*kRimBrightness;

    // 撃った瞬間は画面全体を白く光らせ、着弾点には橙の強い光を残す。
    float flash = exp(-elapsed*kImpactFlashDecay);
    float glow = exp(-radius*kImpactGlowFalloff);
    float spark = exp(-abs(offset.x)*kSparkNarrowFalloff)*exp(-abs(offset.y)*kSparkLongFalloff)
        + exp(-abs(offset.y)*kSparkNarrowFalloff)*exp(-abs(offset.x)*kSparkLongFalloff);
    color += flash*(glow*kImpactGlowGain+spark)*lerp(kHotOrange, kHotYellow, glow);
    color += exp(-elapsed*kImpactAmbientDecay)*kImpactAmbientGain;

    // 割れる瞬間にもう一度白く光らせ、画面が砕けた手応えを強める。
    color += step(0.0, afterBreak) * exp(-max(afterBreak, 0.0) * kBreakFlashDecay) * kBreakFlashGain;

    // 割れた後は、白い光が破片の表面を斜めに横切って反射する。
    float sweepPos = (afterBreak - kSweepDelay) * kSweepSpeed - kSweepStartOffset;
    float sweep = exp(-pow((input.uv.x * 0.8 + input.uv.y * 0.6 - sweepPos) * kSweepSharpness, 2.0));
    color += sweep * broken * kWhite * kSweepGlow;
    return float4(color,input.appearance.y);
}
