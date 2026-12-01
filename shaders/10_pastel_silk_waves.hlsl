#include "common.hlsli"

// 10_pastel_silk_waves.hlsl — Bright Apple/macOS-style silky pastel ribbons & pearlescent glow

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

    float t = iTime * 0.38f * speed;
    float bass = iAudioEnergy.x * audioReact;
    float mid  = iAudioEnergy.y * audioReact;

    // Bright pearl-sky pastel base blended softly with user's custom gradient
    float3 pastelBase = lerp(float3(0.92f, 0.95f, 0.99f), float3(0.98f, 0.91f, 0.96f), saturate(uv.x * 0.6f + uv.y * 0.4f));
    float3 customTint = saturate(BgGradient(uv) * 1.45f + 0.42f);
    float3 col = lerp(pastelBase, customTint, 0.30f);

    // Interactive gentle silk warp around mouse cursor
    float2 toMouse = p - mouseP;
    float mDist = length(toMouse);
    float push = exp(-mDist * 3.8f) * 0.14f * mouseReact * (iMouse.z > 0.5f ? 1.8f : 1.0f);
    float2 wp = p + normalize(toMouse + 1e-4f) * push;

    // 5 overlapping pearlescent satin waves
    float3 ribbonCols[5] = {
        float3(0.45f, 0.80f, 1.00f), // Sky cyan
        float3(0.76f, 0.60f, 1.00f), // Soft lavender
        float3(1.00f, 0.68f, 0.82f), // Rose quartz
        float3(1.00f, 0.84f, 0.62f), // Warm peach
        float3(0.55f, 0.93f, 0.86f)  // Mint aqua
    };

    [unroll]
    for (int i = 0; i < 5; ++i) {
        float fi = (float)i;
        float freq = (1.6f + fi * 0.38f) * scale;
        float phase = t * (0.9f + fi * 0.16f) + fi * 1.25f;
        float waveY = (fi - 2.0f) * 0.13f
                    + 0.14f * sin(wp.x * freq + phase)
                    + 0.06f * cos(wp.x * freq * 1.9f - phase * 1.2f + bass * 1.6f);

        float dist = wp.y - waveY;
        float softness = 0.09f + 0.045f * blurGlow;
        float ribbon = smoothstep(softness, -softness * 0.35f, abs(dist));
        float sheen = exp(-abs(dist) * (16.0f / max(blurGlow, 0.35f)));

        float3 rCol = ribbonCols[i];
        col = lerp(col, rCol, ribbon * 0.38f * min(intensity, 1.6f));
        col += (rCol * 0.35f + 0.45f) * sheen * (0.22f + mid * 0.18f) * intensity;
    }

    // Soft glowing cursor pearl highlight
    float cursorGlow = exp(-mDist * 5.2f) * 0.18f * mouseReact;
    col += float3(1.0f, 0.97f, 0.95f) * cursorGlow;

    col = HueShift(col, colorShift);
    // Very gentle light-mode vignette
    col *= saturate(1.0f - 0.16f * vignette * dot(p, p));
    return float4(saturate(col), 1.0f);
}
