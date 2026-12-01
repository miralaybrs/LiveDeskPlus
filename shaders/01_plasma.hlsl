#include "common.hlsli"

// 01_plasma.hlsl — Interactive neon plasma & volumetric light pillars

float4 main(PSIn input) : SV_Target {
    float2 res = max(iResolution, float2(1.0f, 1.0f));
    float2 uv = (input.pos.xy - 0.5f * res) / res.y;
    float2 mouseUV = (iMouse.xy - 0.5f * res) / res.y;

    float speed      = iParams0.x;
    float intensity  = iParams0.y;
    float scale      = iParams0.z;
    float mouseReact = iParams0.w;
    float audioReact = iParams1.x;
    float blurGlow   = iParams1.y;
    float colorShift = iParams1.z;
    float vignette   = iParams1.w;

    float bass = iAudioEnergy.x * audioReact;
    float mid  = iAudioEnergy.y * audioReact;
    float clickBoost = (iMouse.z > 0.5f ? 1.8f : 1.0f) * mouseReact;
    float t = iTime * 0.45f * speed;

    // Gentle gravitational warp toward the mouse cursor
    float2 toMouse = uv - mouseUV;
    float mouseDist = length(toMouse);
    float warpStrength = 0.14f * clickBoost / (mouseDist * mouseDist + 0.12f);
    float2 p = (uv + normalize(toMouse + 1e-4f) * warpStrength * 0.25f) * scale;

    // Layered domain-warped neon plasma over user's customizable gradient background
    float2 q = p;
    float accum = 0.0f;
    float3 col = BgGradient(input.uv) * 0.95f;

    [unroll]
    for (int i = 0; i < 4; ++i) {
        float fi = (float)i;
        q = mul(q, Rot2D(0.35f + fi * 0.22f + t * 0.12f));
        q.x += 0.35f * sin(q.y * (2.6f + fi * 0.7f) + t * (1.2f + fi * 0.35f) + bass * 2.0f);
        q.y += 0.35f * cos(q.x * (2.4f + fi * 0.6f) - t * (1.0f + fi * 0.28f));

        float wave = abs(sin(q.x * 2.2f + q.y * 1.8f + t));
        float glow = 0.035f / (wave + 0.045f);
        float3 bandCol = CosinePalette(
            fi * 0.23f + length(q) * 0.25f + t * 0.15f,
            float3(0.5f, 0.5f, 0.5f),
            float3(0.5f, 0.5f, 0.5f),
            float3(1.0f, 1.0f, 1.0f),
            float3(0.00f, 0.33f, 0.67f)
        );
        col += bandCol * glow * (0.28f + 0.22f * mid);
        accum += glow;
    }

    // Volumetric neon light pillars drifting across the horizon
    [unroll]
    for (int j = 0; j < 6; ++j) {
        float fj = (float)j;
        float xPos = sin(t * (0.35f + fj * 0.09f) + fj * 1.9f) * 0.85f;
        float distX = abs(uv.x - xPos);
        float pillarWidth = 0.006f + 0.004f * sin(t * 2.0f + fj) + bass * 0.008f;
        float verticalFade = exp(-abs(uv.y) * (1.4f + 0.3f * sin(fj + t)));
        float pillar = (pillarWidth / (distX + pillarWidth)) * verticalFade;
        float3 pillarCol = CosinePalette(
            fj * 0.18f + t * 0.1f,
            float3(0.45f, 0.45f, 0.55f),
            float3(0.45f, 0.45f, 0.45f),
            float3(1.0f, 1.0f, 1.0f),
            float3(0.15f, 0.45f, 0.78f)
        );
        col += pillarCol * pillar * (0.38f + bass * 0.45f);
    }

    // Interactive cursor aura
    float cursorHalo = exp(-mouseDist * (5.5f / max(clickBoost, 0.2f))) * (0.45f * clickBoost);
    col += float3(0.35f, 0.75f, 1.0f) * cursorHalo * blurGlow;

    // Subtle filmic tone mapping, hue shift & vignette
    col = 1.0f - exp(-col * 1.15f * intensity);
    col = HueShift(col, colorShift);
    float vig = 1.0f - 0.64f * vignette * dot(uv, uv);
    col *= saturate(vig);

    return float4(saturate(col), 1.0f);
}
