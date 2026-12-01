#include "common.hlsli"

// 06_photo_water_ripples.hlsl — Interactive water ripples & wake refraction over your photo

float ExpandingRipple(float2 p, float2 center, float age, float speed, float freq, float strength) {
    float dist = length(p - center);
    float radius = age * speed;
    float band = exp(-pow((dist - radius) * 18.0f, 2.0f));
    float wave = sin((dist - radius) * freq) * band;
    float fade = exp(-age * 1.45f) * smoothstep(0.0f, 0.06f, age);
    return wave * fade * strength;
}

float AmbientRipplesHeight(float2 p, float t) {
    float h = 0.0f;
    // 6 staggered ambient raindrops creating expanding concentric ripples
    [unroll]
    for (int i = 0; i < 6; ++i) {
        float fi = (float)i;
        float period = 3.2f + fi * 0.47f;
        float cycle = floor(t / period);
        float age = frac(t / period) * period;
        float2 rnd = Hash22(float2(cycle * 13.7f + fi * 29.3f, fi * 71.1f + cycle * 5.1f));
        float2 center = (rnd - 0.5f) * float2(1.55f, 0.88f);
        h += ExpandingRipple(p, center, age, 0.26f, 44.0f, 0.55f);
    }
    return h;
}

float4 main(PSIn input) : SV_Target {
    float2 res = max(iResolution, float2(1.0f, 1.0f));
    float2 uv = input.uv;
    float2 texel = 1.0f / res;
    float2 aspectUV = (input.pos.xy - 0.5f * res) / res.y;
    float2 mouseAspectUV = (iMouse.xy - 0.5f * res) / res.y;

    float dt = clamp(iDeltaTime, 0.001f, 0.05f);
    float speed      = iParams0.x;
    float intensity  = iParams0.y;
    float scale      = iParams0.z;
    float mouseReact = iParams0.w;
    float audioReact = iParams1.x;
    float blurGlow   = iParams1.y;
    float colorShift = iParams1.z;
    float vignette   = iParams1.w;

    // 1. Persistent interactive mouse water-wake field stored in iPrevFrame.a (RGBA16F)
    float wC = iPrevFrame.Sample(iSampler, uv).a;
    float wL = iPrevFrame.Sample(iSampler, saturate(uv - float2(texel.x * 2.5f, 0.0f))).a;
    float wR = iPrevFrame.Sample(iSampler, saturate(uv + float2(texel.x * 2.5f, 0.0f))).a;
    float wU = iPrevFrame.Sample(iSampler, saturate(uv - float2(0.0f, texel.y * 2.5f))).a;
    float wD = iPrevFrame.Sample(iSampler, saturate(uv + float2(0.0f, texel.y * 2.5f))).a;

    float diffusedWake = wC * 0.44f + (wL + wR + wU + wD) * 0.14f;
    float wake = diffusedWake * pow(0.945f, dt * 60.0f);

    // Mouse cursor injects smooth circular wake (much stronger on left click)
    float mouseDist = length(aspectUV - mouseAspectUV);
    float clickBoost = (iMouse.z > 0.5f ? 2.2f : 1.0f) * mouseReact;
    float mouseRing = sin(mouseDist * 55.0f * scale - iTime * 10.0f * speed) * exp(-mouseDist * (14.0f / max(clickBoost, 0.25f)));
    wake += mouseRing * 0.35f * clickBoost;
    wake = clamp(wake, -1.5f, 1.5f);

    // 2. Combine persistent wake gradient + analytical ambient ripples gradient
    float eps = 0.004f;
    float tAnim = iTime * speed;
    float hC = AmbientRipplesHeight(aspectUV * scale, tAnim);
    float hX = AmbientRipplesHeight((aspectUV + float2(eps, 0.0f)) * scale, tAnim);
    float hY = AmbientRipplesHeight((aspectUV + float2(0.0f, eps)) * scale, tAnim);

    float2 gradAmbient = float2(hX - hC, hY - hC) / eps;
    float2 gradWake = float2(wR - wL, wD - wU) * 18.0f;

    // Gentle global water surface breeze
    float2 breeze = float2(
        sin(aspectUV.y * 9.0f * scale + tAnim * 1.4f),
        cos(aspectUV.x * 8.0f * scale - tAnim * 1.2f)
    ) * (0.08f + iAudioEnergy.x * 0.18f * audioReact);

    float2 normalXY = (gradAmbient * 0.14f + gradWake * 0.22f + breeze * 0.06f) * intensity;

    // 3. Refract user photo through water surface
    float2 bgUV = CoverUV(uv);
    float2 refractUV = saturate(bgUV + normalXY * 0.032f);

    float mip = max(blurGlow - 1.0f, 0.0f) * 1.2f;
    float3 col;
    col.r = iBackground.SampleLevel(iSampler, saturate(refractUV + normalXY * 0.003f), mip).r;
    col.g = iBackground.SampleLevel(iSampler, refractUV, mip).g;
    col.b = iBackground.SampleLevel(iSampler, saturate(refractUV - normalXY * 0.003f), mip).b;

    // 4. Crisp neutral specular water highlights (preserves original photo colors faithfully)
    float3 nrm = normalize(float3(-normalXY * 1.8f, 1.0f));
    float3 lightDir = normalize(float3(-0.35f, 0.65f, 0.68f));
    float spec = pow(max(dot(nrm, lightDir), 0.0f), 42.0f);

    col += float3(0.95f, 0.97f, 1.0f) * spec * 0.45f * blurGlow;

    col = HueShift(col, colorShift);
    col *= saturate(1.0f - 0.35f * vignette * dot(aspectUV, aspectUV));

    // Output visual photo in RGB, carry wake field forward in A
    return float4(saturate(col), wake);
}
