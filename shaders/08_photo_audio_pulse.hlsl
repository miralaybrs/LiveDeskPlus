#include "common.hlsli"

// 08_photo_audio_pulse.hlsl — Lively-style Audio-Reactive Photo (Bass Zoom, RGB Kick & Spectrum Overlay)

float4 main(PSIn input) : SV_Target {
    float2 res = max(iResolution, float2(1.0f, 1.0f));
    float2 uv = input.uv;
    float2 aspectUV = (input.pos.xy - 0.5f * res) / res.y;

    float speed      = iParams0.x;
    float intensity  = iParams0.y;
    float scale      = iParams0.z;
    float audioReact = iParams1.x;
    float blurGlow   = iParams1.y;
    float colorShift = iParams1.z;
    float vignette   = iParams1.w;

    float bass    = iAudioEnergy.x * audioReact;
    float mid     = iAudioEnergy.y * audioReact;
    float treble  = iAudioEnergy.z * audioReact;
    float overall = iAudioEnergy.w * audioReact;

    float t = iTime * speed;

    // 1. Dynamic bass zoom + subtle beat camera shake
    float zoom = 1.0f - min(bass * 0.055f * intensity, 0.18f) - 0.008f * sin(t * 0.6f);
    float2 shake = float2(
        sin(t * 37.0f),
        cos(t * 43.0f)
    ) * max(bass - 0.45f, 0.0f) * 0.006f * intensity;

    float2 bgUV = (CoverUV(uv) - 0.5f) * zoom + 0.5f + shake;

    // 2. Chromatic RGB split on bass kicks
    float caAmount = (0.0015f + bass * bass * 0.012f) * intensity;
    float2 dir = normalize(aspectUV + 1e-4f) * caAmount;

    float3 col;
    col.r = iBackground.SampleLevel(iSampler, saturate(bgUV + dir), 0.0f).r;
    col.g = iBackground.SampleLevel(iSampler, saturate(bgUV), 0.0f).g;
    col.b = iBackground.SampleLevel(iSampler, saturate(bgUV - dir), 0.0f).b;

    // 3. Subtle neon edge-detection glow reacting to mids & treble
    float2 texel = 2.0f / res;
    float3 cL = iBackground.SampleLevel(iSampler, saturate(bgUV - float2(texel.x, 0.0f)), 0.0f).rgb;
    float3 cR = iBackground.SampleLevel(iSampler, saturate(bgUV + float2(texel.x, 0.0f)), 0.0f).rgb;
    float3 cU = iBackground.SampleLevel(iSampler, saturate(bgUV - float2(0.0f, texel.y)), 0.0f).rgb;
    float3 cD = iBackground.SampleLevel(iSampler, saturate(bgUV + float2(0.0f, texel.y)), 0.0f).rgb;
    float edge = length(cR - cL) + length(cD - cU);

    float3 edgeNeon = CosinePalette(
        uv.x * 0.65f + t * 0.12f + colorShift,
        float3(0.5f, 0.5f, 0.5f),
        float3(0.5f, 0.5f, 0.5f),
        float3(1.0f, 1.0f, 1.0f),
        float3(0.00f, 0.33f, 0.67f)
    );
    col += edgeNeon * smoothstep(0.18f, 0.85f, edge) * (0.08f + mid * 0.35f + treble * 0.25f) * blurGlow;

    // 4. Sleek translucent bottom audio spectrum visualizer overlaid cleanly on the photo
    float barZoneY = 1.0f - uv.y;
    if (barZoneY < 0.36f) {
        float symX = abs(uv.x - 0.5f) * 2.0f;
        float idle = 0.012f + 0.008f * sin(symX * 22.0f - t * 2.4f);
        float amp = max(SampleAudioSmooth(symX * 0.90f) * audioReact, idle);

        float barCount = 48.0f * scale;
        float barPhase = frac(symX * barCount);
        float barMask = smoothstep(0.10f, 0.24f, barPhase) * smoothstep(0.90f, 0.76f, barPhase);

        float barH = 0.015f + min(amp * 0.20f * intensity, 0.30f);
        float inBar = smoothstep(barH + 0.004f, barH - 0.003f, barZoneY) * smoothstep(0.006f, 0.014f, barZoneY);
        float glow = exp(-abs(barZoneY - min(barZoneY, barH)) * 45.0f) * smoothstep(0.32f, 0.0f, barZoneY);

        float3 barCol = CosinePalette(
            symX * 0.8f + t * 0.1f + colorShift,
            float3(0.55f, 0.55f, 0.60f),
            float3(0.45f, 0.45f, 0.45f),
            float3(1.0f, 1.0f, 1.0f),
            float3(0.02f, 0.32f, 0.68f)
        );

        float scrim = smoothstep(0.22f, 0.0f, barZoneY) * 0.32f;
        col *= (1.0f - scrim);
        col += barCol * inBar * barMask * (0.75f + 0.45f * amp);
        col += barCol * glow * (0.16f + 0.22f * overall) * blurGlow;
    }

    col = HueShift(col, colorShift);
    col *= saturate(1.0f - max(0.48f * vignette - bass * 0.08f, 0.0f) * dot(aspectUV, aspectUV));
    return float4(saturate(col), 1.0f);
}
