#include "common.hlsli"

// 16_cyber_synthwave.hlsl — Retro-futuristic neon Synthwave sun, laser grid & horizon mountains

float MountainHeight(float x) {
    float h = 0.0f;
    h += 0.065f * sin(x * 2.1f + 0.5f);
    h += 0.035f * sin(x * 5.3f - 1.2f);
    h += 0.018f * abs(sin(x * 11.7f + 2.4f));
    return abs(h) + 0.015f;
}

float4 main(PSIn input) : SV_Target {
    float2 res = max(iResolution, float2(1.0f, 1.0f));
    float2 uv = input.uv;
    // Y-up space for clean horizon math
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

    // Slight camera pan with mouse
    p.x -= mouseP.x * 0.10f * mouseReact;
    float horizonY = -0.04f + mouseP.y * 0.04f * mouseReact;

    float3 col = float3(0.0f, 0.0f, 0.0f);

    if (p.y > horizonY) {
        // --- SKY ---
        float skyT = saturate((p.y - horizonY) / 0.55f);
        float3 skyBot = float3(0.32f, 0.06f, 0.36f) + iBgColorB.rgb * 0.35f;
        float3 skyTop = float3(0.03f, 0.02f, 0.12f) + iBgColorA.rgb * 0.45f;
        col = lerp(skyBot, skyTop, pow(skyT, 0.72f));

        // Twinkling stars
        float2 starGrid = floor((p + float2(t * 0.008f, 0.0f)) * 95.0f);
        float starRnd = Hash21(starGrid);
        if (starRnd > 0.985f) {
            float twinkle = 0.5f + 0.5f * sin(t * 4.0f + starRnd * 120.0f);
            col += float3(0.85f, 0.92f, 1.0f) * twinkle * smoothstep(0.12f, 0.42f, skyT) * 0.9f;
        }

        // Giant striped retro sunset sun
        float2 sunCenter = float2(0.0f, horizonY + 0.17f);
        float sunR = 0.21f + bass * 0.018f;
        float sunDist = length(p - sunCenter);

        // Sun outer glow
        col += float3(1.00f, 0.22f, 0.55f) * exp(-sunDist * 4.5f) * (0.48f + bass * 0.35f) * blurGlow;

        if (sunDist < sunR) {
            float sunGrad = saturate((p.y - (sunCenter.y - sunR)) / (2.0f * sunR));
            float3 sunCol = lerp(float3(1.00f, 0.14f, 0.52f), float3(1.00f, 0.88f, 0.24f), sunGrad);
            // Iconic horizontal synthwave scanline cutouts in lower half of sun
            float stripeWave = sin((p.y - horizonY) * 95.0f - t * 2.5f);
            float stripeMask = smoothstep(-0.25f, 0.15f, stripeWave + sunGrad * 1.45f - 0.55f);
            float edge = smoothstep(sunR, sunR - 0.006f, sunDist);
            col = lerp(col, sunCol * (1.1f + mid * 0.3f), edge * stripeMask);
        }

        // Distant glowing neon-rimmed mountain range
        float mH = horizonY + MountainHeight(p.x * 1.4f * scale) * (1.0f + bass * 0.15f);
        if (p.y < mH) {
            float rim = exp(-abs(p.y - mH) * 160.0f);
            col = float3(0.05f, 0.02f, 0.11f) + float3(0.20f, 0.88f, 1.00f) * rim * 1.4f * blurGlow;
        }
    } else {
        // --- INFINITE PERSPECTIVE NEON LASER GRID ---
        float depth = max(horizonY - p.y, 0.004f);
        float z = 0.26f / depth;
        float x = p.x * z * scale;
        float zScroll = z + t * 2.2f;

        // Anti-aliased perspective grid lines
        float2 g = abs(frac(float2(x, zScroll) - 0.5f) - 0.5f) / max(fwidth(float2(x, zScroll)), 1e-4f);
        float lineMask = 1.0f - min(min(g.x, g.y), 1.0f);

        float distFade = exp(-depth * 0.6f) * smoothstep(0.004f, 0.035f, depth);
        float3 gridFloor = float3(0.04f, 0.01f, 0.10f) + iBgColorA.rgb * 0.18f;
        float3 gridNeon = lerp(float3(0.95f, 0.18f, 0.80f), float3(0.15f, 0.88f, 1.00f), saturate(abs(p.x) * 1.2f));

        col = gridFloor + gridNeon * lineMask * distFade * (1.35f + bass * 0.85f) * intensity;
        // Sunset reflection strip down the center of the floor
        float sunRefl = exp(-abs(p.x) * 6.5f) * exp(-depth * 3.5f);
        col += float3(1.00f, 0.30f, 0.58f) * sunRefl * 0.42f * blurGlow;
    }

    // Bright laser horizon glow line
    float hLine = exp(-abs(p.y - horizonY) * 90.0f) * (0.9f + bass * 0.8f) * blurGlow;
    col += float3(0.45f, 0.92f, 1.00f) * hLine;

    col = 1.0f - exp(-col * 1.15f * intensity);
    col = HueShift(col, colorShift);
    col *= saturate(1.0f - 0.38f * vignette * dot(p, p));
    return float4(saturate(col), 1.0f);
}
