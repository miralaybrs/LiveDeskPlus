#include "common.hlsli"

// 12_prism_caustics.hlsl — Bright sunlit turquoise lagoon & shimmering rainbow water caustics

float CausticPattern(float2 uv, float t) {
    float2 p = fmod(uv * TAU, TAU) - 250.0f;
    float2 i = p;
    float c = 1.0f;
    float inten = 0.005f;

    [unroll]
    for (int n = 0; n < 4; ++n) {
        float tn = t * (1.0f - (3.5f / (float)(n + 1)));
        i = p + float2(
            cos(tn - i.x) + sin(tn + i.y),
            sin(tn - i.y) + cos(tn + i.x)
        );
        c += 1.0f / max(length(float2(
            p.x / (sin(i.x + tn) / inten),
            p.y / (cos(i.y + tn) / inten)
        )), 0.0001f);
    }

    c /= 4.0f;
    c = 1.17f - pow(max(c, 0.0f), 1.4f);
    return pow(abs(c), 8.0f);
}

float4 main(PSIn input) : SV_Target {
    float2 res = max(iResolution, float2(1.0f, 1.0f));
    float2 uv = input.uv;
    float2 p = (input.pos.xy - 0.5f * res) / res.y;
    float2 mouseP = (iMouse.xy - 0.5f * res) / res.y;

    float speed      = iParams0.x;
    float intensity  = iParams0.y;
    float scale      = iParams0.z;
    float mouseReact = iParams0.w;
    float audioReact = iParams1.x;
    float blurGlow   = iParams1.y;
    float colorShift = iParams1.z;
    float vignette   = iParams1.w;

    float t = iTime * 0.45f * speed;
    float bass = iAudioEnergy.x * audioReact;

    // Gentle interactive wave distortion around mouse
    float2 toMouse = p - mouseP;
    float mDist = length(toMouse);
    float ripple = sin(mDist * 26.0f - iTime * 6.0f * speed) * exp(-mDist * 4.5f) * 0.025f * mouseReact;
    float2 cUV = (p + normalize(toMouse + 1e-4f) * ripple) * 0.95f * scale + float2(0.5f, 0.5f);

    // Chromatic RGB caustic dispersion for crystal-clear sunlit water feel
    float disp = 0.008f * intensity;
    float cR = CausticPattern(cUV + float2(disp, 0.0f), t);
    float cG = CausticPattern(cUV, t);
    float cB = CausticPattern(cUV - float2(disp, 0.0f), t);
    float3 caustics = float3(cR, cG, cB);

    // Bright tropical turquoise / aquamarine water gradient (tinted gently by user's BgGradient)
    float3 shallowWater = float3(0.48f, 0.92f, 0.96f);
    float3 midWater     = float3(0.18f, 0.72f, 0.88f);
    float3 waterBase = lerp(shallowWater, midWater, saturate(uv.y * 0.85f + 0.1f));
    float3 customWater = saturate(BgGradient(uv) * 1.55f + 0.30f);
    waterBase = lerp(waterBase, customWater, 0.28f);

    // Combine sunlit water + shimmering prismatic caustic web
    float3 col = waterBase + caustics * (0.48f + bass * 0.25f) * intensity * max(blurGlow, 0.35f);

    // Soft sunlit glow at top-center
    float sunGlow = exp(-length(p - float2(0.0f, -0.45f)) * 2.0f) * 0.22f * blurGlow;
    col += float3(0.95f, 1.00f, 1.00f) * sunGlow;

    col = HueShift(col, colorShift);
    col *= saturate(1.0f - 0.18f * vignette * dot(p, p));
    return float4(saturate(col), 1.0f);
}
