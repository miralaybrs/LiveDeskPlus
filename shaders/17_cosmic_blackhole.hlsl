#include "common.hlsli"

// 17_cosmic_blackhole.hlsl — Interstellar swirling accretion disk & gravitational-lensing starfield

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

    float t = iTime * 0.65f * speed;
    float bass = iAudioEnergy.x * audioReact;
    float mid  = iAudioEnergy.y * audioReact;

    // Gentle orbital tilt steered by mouse
    float2 center = mouseP * 0.12f * mouseReact;
    float2 q = (p - center) / max(scale, 0.35f);
    float r = length(q);
    float ang = atan2(q.y, q.x);

    // Deep cosmic background tinted gently by BgGradient
    float3 col = BgGradient(uv) * 0.28f;

    // Gravitational-lensed starfield curving around the event horizon
    float lensPull = 0.045f / max(r * r, 0.018f);
    float2 starUV = q * (1.0f - min(lensPull, 0.7f));
    float2 sCell = floor(starUV * 65.0f);
    float2 sFrac = frac(starUV * 65.0f) - 0.5f;
    float sRnd = Hash21(sCell);
    if (sRnd > 0.94f) {
        float2 sPos = (Hash22(sCell) - 0.5f) * 0.65f;
        float sd = length(sFrac - sPos);
        float twinkle = 0.6f + 0.4f * sin(t * 4.5f + sRnd * 90.0f);
        float star = smoothstep(0.12f, 0.01f, sd) * twinkle;
        col += lerp(float3(0.75f, 0.88f, 1.0f), float3(1.0f, 0.88f, 0.70f), frac(sRnd * 17.3f)) * star * smoothstep(0.15f, 0.28f, r);
    }

    // Relativistic bent upper/lower photon ring halo (Interstellar Gargantua look)
    float ehRadius = 0.145f + bass * 0.008f;
    float ringDist = abs(r - ehRadius * 1.18f);
    float photonRing = exp(-ringDist * 42.0f) * (1.15f + bass * 0.7f);
    float spiralNoise = 0.5f + 0.5f * sin(ang * 5.0f - t * 2.4f + r * 24.0f) * cos(ang * 3.0f + t * 1.5f);
    float3 warmPlasma = lerp(float3(1.00f, 0.42f, 0.12f), float3(1.00f, 0.90f, 0.62f), spiralNoise);
    float3 coolPlasma = float3(0.22f, 0.72f, 1.00f);

    col += lerp(warmPlasma, coolPlasma, 0.25f) * photonRing * 0.95f * blurGlow;

    // Tilted equatorial accretion disk swirling in front of and behind the black hole
    float2 diskP = mul(q, Rot2D(-0.22f + mouseP.x * 0.18f * mouseReact));
    float diskY = diskP.y * 4.2f;
    float diskR = length(float2(diskP.x, diskY));
    float diskAng = atan2(diskY, diskP.x);

    float diskSwirl1 = 0.5f + 0.5f * sin(diskAng * 4.0f - t * 3.2f + diskR * 28.0f);
    float diskSwirl2 = 0.5f + 0.5f * cos(diskAng * 7.0f - t * 4.6f - diskR * 18.0f);
    float diskBand = exp(-abs(diskY) * 14.0f) * smoothstep(ehRadius * 0.9f, ehRadius * 1.6f, diskR) * exp(-diskR * 2.2f);
    float doppler = 0.75f + 0.45f * saturate(-diskP.x * 2.2f + 0.5f); // Relativistic beaming on approaching side

    float3 diskCol = lerp(float3(0.98f, 0.35f, 0.10f), float3(1.00f, 0.92f, 0.72f), diskSwirl1 * 0.65f + diskSwirl2 * 0.35f);
    diskCol = lerp(diskCol, coolPlasma, 0.18f * mid);

    // Mask event horizon shadow (except front accretion disk crossing in front)
    float shadowMask = smoothstep(ehRadius - 0.008f, ehRadius + 0.015f, r);
    col *= shadowMask;

    // Add front-crossing glowing accretion disk
    col += diskCol * diskBand * doppler * (1.85f + bass * 0.9f) * intensity;

    // Soft outer gravitational corona
    float corona = exp(-abs(r - ehRadius) * 7.0f) * 0.28f * blurGlow * shadowMask;
    col += lerp(warmPlasma, coolPlasma, 0.45f) * corona;

    col = 1.0f - exp(-col * 1.15f);
    col = HueShift(col, colorShift);
    col *= saturate(1.0f - 0.36f * vignette * dot(p, p));
    return float4(saturate(col), 1.0f);
}
