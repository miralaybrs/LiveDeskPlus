#include "common.hlsli"

// 04_fluid_feedback.hlsl — Interactive fluid/ink trail using Ping-Pong feedback (iPrevFrame)

float2 CurlVelocity(float2 p, float t) {
    float eps = 0.01f;
    float n1 = sin(p.x * 3.2f + t * 0.7f) * cos(p.y * 3.1f - t * 0.5f)
             + 0.5f * sin((p.x + p.y) * 5.4f - t * 0.9f);
    float nx = sin((p.x + eps) * 3.2f + t * 0.7f) * cos(p.y * 3.1f - t * 0.5f)
             + 0.5f * sin((p.x + eps + p.y) * 5.4f - t * 0.9f);
    float ny = sin(p.x * 3.2f + t * 0.7f) * cos((p.y + eps) * 3.1f - t * 0.5f)
             + 0.5f * sin((p.x + p.y + eps) * 5.4f - t * 0.9f);

    float dndx = (nx - n1) / eps;
    float dndy = (ny - n1) / eps;
    return float2(dndy, -dndx);
}

float4 main(PSIn input) : SV_Target {
    float2 res = max(iResolution, float2(1.0f, 1.0f));
    float2 uv = input.uv;
    float2 texel = 1.0f / res;
    float aspect = res.x / res.y;

    float dt = clamp(iDeltaTime, 0.001f, 0.05f);
    float speed      = iParams0.x;
    float intensity  = iParams0.y;
    float scale      = iParams0.z;
    float mouseReact = iParams0.w;
    float audioReact = iParams1.x;
    float blurGlow   = iParams1.y;
    float colorShift = iParams1.z;

    float bass = iAudioEnergy.x * audioReact;
    float mid  = iAudioEnergy.y * audioReact;
    float t    = iTime * speed;

    // Aspect-corrected coordinates for curl field and distance checks
    float2 p = (uv - 0.5f) * float2(aspect, 1.0f);
    float2 mouseUV = iMouse.xy / res;
    float2 mouseP = (mouseUV - 0.5f) * float2(aspect, 1.0f);

    // Advect previous frame along curl-noise velocity + subtle vortex around mouse
    float2 vel = CurlVelocity(p * 1.4f * scale, t) * (0.045f + bass * 0.035f) * speed;

    float2 toMouse = p - mouseP;
    float mouseDist = length(toMouse);
    float2 swirl = float2(-toMouse.y, toMouse.x) / (mouseDist + 0.08f);
    float swirlAmt = (iMouse.z > 0.5f ? 0.12f : 0.035f) * mouseReact * exp(-mouseDist * 4.0f);
    vel += swirl * swirlAmt;

    float2 prevUV = saturate(uv - vel * dt * float2(1.0f / aspect, 1.0f));

    // Slight multi-tap diffusion + chromatic advection on iPrevFrame
    float3 cCenter = iPrevFrame.Sample(iSampler, prevUV).rgb;
    float3 cL = iPrevFrame.Sample(iSampler, saturate(prevUV - float2(texel.x, 0.0f))).rgb;
    float3 cR = iPrevFrame.Sample(iSampler, saturate(prevUV + float2(texel.x, 0.0f))).rgb;
    float3 cU = iPrevFrame.Sample(iSampler, saturate(prevUV - float2(0.0f, texel.y))).rgb;
    float3 cD = iPrevFrame.Sample(iSampler, saturate(prevUV + float2(0.0f, texel.y))).rgb;

    float3 prevCol = cCenter * 0.68f + (cL + cR + cU + cD) * 0.08f;

    // Gentle decay toward the user's custom gradient background (never pitch black)
    float trailBoost = lerp(0.955f, 0.985f, saturate(blurGlow * 0.5f));
    float3 decay = pow(float3(trailBoost - 0.008f, trailBoost, trailBoost + 0.004f), dt * 60.0f);
    float3 bgCol = BgGradient(uv) * 0.85f;
    float3 col = lerp(bgCol, prevCol, decay);

    // Interactive mouse ink brush
    float brushRadius = (iMouse.z > 0.5f ? 0.048f : 0.022f) * max(mouseReact, 0.1f) + bass * 0.012f;
    float brush = mouseReact > 0.01f ? exp(-pow(mouseDist / brushRadius, 2.0f)) : 0.0f;
    float3 mouseInkCol = CosinePalette(
        t * 0.18f + colorShift + (iMouse.w > 0.5f ? 0.5f : 0.0f),
        float3(0.50f, 0.50f, 0.55f),
        float3(0.50f, 0.45f, 0.45f),
        float3(1.00f, 1.00f, 1.00f),
        float3(0.05f, 0.35f, 0.72f)
    );
    col += mouseInkCol * brush * (iMouse.z > 0.5f ? 0.48f : 0.24f) * intensity;

    // Two graceful ambient orbital emitters so the fluid lives even when the mouse is idle
    [unroll]
    for (int i = 0; i < 2; ++i) {
        float fi = (float)i;
        float ang = t * (0.55f + fi * 0.23f) + fi * PI;
        float2 emitterP = float2(
            cos(ang) * (0.34f + 0.12f * sin(t * 0.37f + fi)),
            sin(ang * 1.3f) * (0.24f + 0.08f * cos(t * 0.29f))
        );
        float d = length(p - emitterP);
        float orb = exp(-pow(d / (0.024f + bass * 0.015f), 2.0f));
        float3 orbCol = CosinePalette(
            t * 0.12f + colorShift + fi * 0.48f,
            float3(0.45f, 0.45f, 0.55f),
            float3(0.45f, 0.45f, 0.45f),
            float3(1.00f, 1.00f, 1.00f),
            float3(0.10f, 0.42f, 0.75f)
        );
        col += orbCol * orb * (0.16f + mid * 0.22f) * intensity;
    }

    // Soft clamp to avoid runaway HDR accumulation while preserving rich glow
    col = min(col, float3(1.35f, 1.35f, 1.35f));

    return float4(col, 1.0f);
}
