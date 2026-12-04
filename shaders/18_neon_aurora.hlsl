#include "common.hlsli"

// 18_neon_aurora.hlsl — Shimmering Northern Lights (Aurora Borealis) & glossy lake reflection

float AuroraCurtain(float2 p, float t, float freq, float offset) {
    float wave = sin(p.x * freq + t * 0.55f + offset) * 0.14f
               + cos(p.x * freq * 1.8f - t * 0.35f + offset * 1.7f) * 0.07f;
    float d = p.y - (0.16f + wave);
    // Crisp bright lower edge, tall ethereal upward fading rays
    float vertical = smoothstep(-0.04f, 0.02f, d) * exp(-max(d, 0.0f) * 5.2f);
    float rays = 0.55f + 0.45f * sin(p.x * 26.0f + sin(p.x * 7.0f + t) * 2.5f + t * 1.4f + offset);
    return vertical * rays;
}

float4 main(PSIn input) : SV_Target {
    float2 res = max(iResolution, float2(1.0f, 1.0f));
    float2 uv = input.uv;
    // Y-up space
    float2 p = float2((input.pos.xy.x - 0.5f * res.x) / res.y, (0.5f * res.y - input.pos.xy.y) / res.y);
    float2 mouseP = float2((iMouse.x - 0.5f * res.x) / res.y, (0.5f * res.y - iMouse.y) / res.y);

    float speed      = iParams0.x;
    float intensity  = iParams0.y;
    float scale      = iParams0.z;
    float mouseReact = iParams0.w;
    float audioReact = iParams1.x;
    float blurGlow   = iParams1.y;
    float colorShift = iParams1.z;
    float vignette   = iParams1.w;

    float t = iTime * speed;
    float bass = iAudioEnergy.x * audioReact;
    float mid  = iAudioEnergy.y * audioReact;

    float waterLine = -0.14f;
    bool isWater = (p.y < waterLine);

    float2 sampleP = p;
    if (isWater) {
        // Mirror sky into rippling dark arctic lake
        float depth = waterLine - p.y;
        float ripple = sin(depth * 95.0f - t * 3.5f + p.x * 12.0f) * 0.008f * (1.0f + depth * 4.0f);
        sampleP.y = waterLine + depth;
        sampleP.x += ripple;
    }

    // Subtle mouse horizontal sway
    sampleP.x += mouseP.x * 0.08f * mouseReact;

    // Deep arctic twilight sky tinted gently by BgGradient
    float skyT = saturate((sampleP.y - waterLine) / 0.65f);
    float3 col = lerp(float3(0.03f, 0.08f, 0.16f), float3(0.02f, 0.03f, 0.09f), skyT) + BgGradient(uv) * 0.25f;

    // Crisp starfield
    float2 sId = floor(sampleP * 95.0f);
    float sRnd = Hash21(sId);
    if (sRnd > 0.982f && !isWater) {
        float twinkle = 0.55f + 0.45f * sin(t * 3.2f + sRnd * 80.0f);
        col += float3(0.85f, 0.94f, 1.0f) * twinkle * smoothstep(0.05f, 0.35f, skyT) * 0.85f;
    }

    // 3 layered shimmering aurora curtains (emerald -> electric cyan -> violet/magenta)
    float a1 = AuroraCurtain(sampleP * float2(scale, 1.0f), t, 2.2f, 0.0f);
    float a2 = AuroraCurtain((sampleP - float2(0.0f, 0.07f)) * float2(scale, 1.0f), t * 1.15f, 3.1f, 2.3f);
    float a3 = AuroraCurtain((sampleP - float2(0.0f, 0.14f)) * float2(scale, 1.0f), t * 0.85f, 1.7f, 4.7f);

    float3 emerald = float3(0.10f, 0.95f, 0.58f);
    float3 cyan    = float3(0.15f, 0.80f, 1.00f);
    float3 magenta = float3(0.85f, 0.25f, 0.95f);

    float3 aurora = emerald * a1 * (1.15f + bass * 0.55f)
                  + cyan    * a2 * (0.95f + mid  * 0.55f)
                  + magenta * a3 * 0.72f;

    col += aurora * intensity * max(blurGlow, 0.45f);

    // Distant dark pine/mountain silhouette at waterline
    float ridge = waterLine + 0.025f + 0.025f * sin(p.x * 4.5f) + 0.012f * sin(p.x * 13.0f);
    if (!isWater && p.y < ridge) {
        col = float3(0.015f, 0.022f, 0.042f);
    }

    if (isWater) {
        // Glossy lake darkening & subtle horizon sheen
        col *= 0.68f;
        col += float3(0.08f, 0.25f, 0.30f) * exp(-abs(p.y - waterLine) * 40.0f) * 0.35f;
    }

    col = 1.0f - exp(-col * 1.2f);
    col = HueShift(col, colorShift);
    col *= saturate(1.0f - 0.35f * vignette * dot(p, p));
    return float4(saturate(col), 1.0f);
}
