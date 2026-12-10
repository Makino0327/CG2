cbuffer Effect : register(b0)
{
    float time;
    float width;
    float height;
    float opacity;
};
struct Input
{
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
    float4 color : COLOR0;
    nointerpolation float kind : TEXCOORD1;
};

// ノイズと煙、赤い帯の反射を調整する係数。
static const float2 kHashDirection = float2(127.1f,311.7f);
static const float kHashMultiplier = 43758.5453f;
static const float2 kStillCenter = float2(0.5f,0.51f);
static const float2 kStillRadii = float2(0.49f,0.34f);
static const float kBorderNear = 0.58f;
static const float kBorderFar = 1.12f;
static const float kMistLocalScale = 2.3f;
static const float kMistScreenScale = 4.0f;
static const float kMistDriftX = 0.035f;
static const float kMistDriftY = 0.055f;
static const float kMistBaseWeight = 0.56f;
static const float kMistDetailScale = 2.13f;
static const float kMistDetailWeight = 0.29f;
static const float kMistFineScale = 4.31f;
static const float kMistFineWeight = 0.15f;
static const float kMistVisibleMin = 0.22f;
static const float kMistVisibleMax = 0.78f;
static const float kTendrilCorePower = 3.0f;
static const float kTendrilGrainBase = 0.77f;
static const float kTendrilGrainAmount = 0.23f;
static const float kTendrilGrainFrequency = 190.0f;
static const float kTendrilHighlightCenter = 0.24f;
static const float kTendrilHighlightWidth = 3.5f;
static const float kTendrilHighlightPower = 18.0f;
static const float3 kTendrilHighlightColor = float3(0.32f,0.13f,0.12f);
static const float kTendrilCoreAlpha = 0.86f;
static const float kTendrilEdgeAlpha = 0.14f;

float Hash(float2 p)
{
    return frac(sin(dot(p,kHashDirection)) * kHashMultiplier);
}
float Noise(float2 p)
{
    float2 cell = floor(p);
    float2 f = frac(p);
    f = f * f * (3.0f - 2.0f * f);
    return lerp(lerp(Hash(cell),Hash(cell+float2(1,0)),f.x),
        lerp(Hash(cell+float2(0,1)),Hash(cell+1.0f),f.x),f.y);
}

float4 main(Input input) : SV_TARGET
{
    // 中央は静かな黒に保ち、見出しと選択肢の読みやすさを優先する。
    const float2 screen = input.position.xy / float2(width,height);
    const float center = length((screen-kStillCenter)/kStillRadii);
    const float edge = smoothstep(kBorderNear,kBorderFar,center);
    float3 color = input.color.rgb;
    float alpha;
    if (input.kind > 0.5f)
    {
        // 粒子内部の濃淡を数式で作り、丸い画像を並べた見た目にしない。
        float2 p = input.uv * kMistLocalScale + screen * kMistScreenScale;
        p += float2(time*kMistDriftX,-time*kMistDriftY);
        const float smoke = Noise(p)*kMistBaseWeight + Noise(p*kMistDetailScale)*kMistDetailWeight + Noise(p*kMistFineScale)*kMistFineWeight;
        const float falloff = pow(saturate(1.0f-dot(input.uv,input.uv)),2.0f);
        alpha = falloff * smoothstep(kMistVisibleMin,kMistVisibleMax,smoke) * input.color.a;
    }
    else
    {
        // 帯の断面に濃い縁と細い反射を付け、濡れた赤い筋に見せる。
        const float crossSection = saturate(1.0f-abs(input.uv.y));
        const float core = pow(crossSection,kTendrilCorePower);
        const float grain = kTendrilGrainBase+kTendrilGrainAmount*Noise(float2(input.uv.x*kTendrilGrainFrequency,input.uv.y*3.0f));
        const float highlight = pow(saturate(1.0f-abs(input.uv.y-kTendrilHighlightCenter)*kTendrilHighlightWidth),kTendrilHighlightPower);
        color = color * (0.30f+core*0.70f) * grain;
        color += kTendrilHighlightColor*highlight*grain;
        alpha = (core*kTendrilCoreAlpha+crossSection*kTendrilEdgeAlpha)*input.color.a;
    }
    return float4(color,alpha*edge*opacity);
}
