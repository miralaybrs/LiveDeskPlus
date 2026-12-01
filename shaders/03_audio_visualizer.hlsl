#include "common.hlsli"

// 03_audio_visualizer.hlsl — Audio-reactive circular neon spectrum & bass pulse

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

    // Subtle parallax tilt with mouse
    uv -= mouseUV * 0.04f * mouseReact;
    uv /= max(scale, 0.3f);

    float bass    = iAudioEnergy.x * audioReact;
    float mid     = iAudioEnergy.y * audioReact;
    float treble  = iAudioEnergy.z * audioReact;
    float overall = iAudioEnergy.w * audioReact;
    float t       = iTime * speed;

    float r = length(uv);
    float angle = atan2(uv.y, uv.x); // [-PI, PI]

    // Symmetric mirrored angle in [0, 1] so left and right halves mirror cleanly
    float normAngle = abs(angle) / PI;
    float rotatedAngle = frac(normAngle + t * 0.02f + colorShift);

    // Sample 64-band FFT spectrum with gentle idle breathing when audio is silent
    float idleWave = 0.04f + 0.025f * sin(normAngle * 18.0f - t * 2.5f) * cos(normAngle * 7.0f + t);
    float audioBar = SampleAudioSmooth(normAngle * 0.92f) * audioReact;
    float amp = max(audioBar, idleWave);

    // User-customizable gradient background
    float3 col = BgGradient(input.uv);

    // Subtle perspective grid lines in background
    float2 gridUV = uv * 8.0f;
    float2 grid = abs(frac(gridUV - 0.5f) - 0.5f) / max(fwidth(gridUV), 1e-4f);
    float gridLine = 1.0f - min(min(grid.x, grid.y), 1.0f);
    col += float3(0.06f, 0.14f, 0.28f) * gridLine * (0.12f + 0.25f * bass) * exp(-r * 1.4f);

    // Base ring radius expands with bass energy
    float baseRadius = 0.21f + bass * 0.055f;
    float barHeight = amp * (0.24f + 0.08f * overall);

    // Quantize into 64 crisp radial segments
    float segCount = 64.0f;
    float segPhase = frac(normAngle * segCount);
    float barMask = smoothstep(0.08f, 0.22f, segPhase) * smoothstep(0.92f, 0.78f, segPhase);

    // Neon color palette cycling around the circle
    float3 spectrumCol = CosinePalette(
        rotatedAngle * 0.85f + iTime * 0.08f,
        float3(0.50f, 0.50f, 0.55f),
        float3(0.50f, 0.45f, 0.45f),
        float3(1.00f, 1.00f, 1.00f),
        float3(0.00f, 0.30f, 0.65f)
    );

    // Radial spectrum bars extending outward from baseRadius
    float outerEdge = baseRadius + barHeight;
    float inBar = smoothstep(baseRadius - 0.004f, baseRadius + 0.004f, r) *
                  smoothstep(outerEdge + 0.006f, outerEdge - 0.004f, r);
    float barGlow = exp(-abs(r - clamp(r, baseRadius, outerEdge)) * 45.0f);

    col += spectrumCol * inBar * barMask * (1.25f + 0.85f * amp);
    col += spectrumCol * barGlow * (0.22f + 0.38f * amp);

    // Bright tip caps at the outer edge of each bar
    float tipGlow = exp(-abs(r - outerEdge) * 140.0f) * barMask;
    col += (spectrumCol + 0.35f) * tipGlow * (0.75f + 0.8f * treble);

    // Inner glowing energy ring
    float innerRing = 0.0045f / (abs(r - baseRadius) + 0.0035f);
    col += lerp(float3(0.15f, 0.65f, 1.0f), float3(1.0f, 0.25f, 0.75f), bass) * innerRing * (0.45f + bass * 0.75f);

    // Expanding bass shockwave ripple
    float shockRadius = baseRadius + frac(iTime * 0.45f) * 0.55f;
    float shockFade = 1.0f - frac(iTime * 0.45f);
    float shockRing = exp(-abs(r - shockRadius) * 60.0f) * shockFade * (0.12f + bass * 1.15f);
    col += float3(0.35f, 0.75f, 1.0f) * shockRing;

    // Pulsing central core
    float core = exp(-r * (7.5f - bass * 2.5f));
    float coreSwirl = 0.5f + 0.5f * sin(angle * 3.0f - iTime * 2.2f + r * 18.0f);
    col += lerp(float3(0.10f, 0.25f, 0.65f), float3(0.85f, 0.20f, 0.65f), coreSwirl) *
           core * (0.35f + mid * 0.65f + bass * 0.55f);

    // Filmic tone mapping, hue shift & subtle vignette
    col = 1.0f - exp(-col * 1.1f * intensity * max(blurGlow, 0.35f));
    col = HueShift(col, colorShift);
    col *= saturate(1.0f - 0.60f * vignette * dot(uv, uv));

    return float4(saturate(col), 1.0f);
}
