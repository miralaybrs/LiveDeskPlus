#include "common.hlsli"

// 11_sunlit_clouds.hlsl — Bright daylight azure sky & fluffy sunlit volumetric clouds

float ValueNoise(float2 p) {
    float2 i = floor(p);
    float2 f = frac(p);
    f = f * f * (3.0f - 2.0f * f);

    float a = Hash21(i);
    float b = Hash21(i + float2(1.0f, 0.0f));
    float c = Hash21(i + float2(0.0f, 1.0f));
    float d = Hash21(i + float2(1.0f, 1.0f));
    return lerp(lerp(a, b, f.x), lerp(c, d, f.x), f.y);
}

float CloudFbm(float2 p) {
    float val = 0.0f;
    float amp = 0.52f;
    float2x2 rot = float2x2(0.80f, -0.60f, 0.60f, 0.80f);
    [unroll]
    for (int i = 0; i < 5; ++i) {
        val += amp * ValueNoise(p);
        p = mul(p, rot) * 2.05f + float2(1.7f, 9.2f);
        amp *= 0.50f;
    }
    return val;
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

    float t = iTime * 0.14f * speed;
    float bass = iAudioEnergy.x * audioReact;

    // Bright serene daylight sky gradient (softly tinted by custom BgGradient)
    float3 skyTop = float3(0.32f, 0.64f, 0.96f);
    float3 skyHorizon = float3(0.86f, 0.93f, 1.00f);
    float3 sky = lerp(skyTop, skyHorizon, pow(saturate(uv.y), 0.85f));
    float3 customSky = saturate(BgGradient(uv) * 1.4f + 0.35f);
    sky = lerp(sky, customSky, 0.25f);

    // Warm sun position (subtly shifts with mouse)
    float2 sunPos = float2(0.42f, -0.26f) + mouseP * 0.08f * mouseReact;
    float sunDist = length(p - sunPos);
    float sunCore = exp(-sunDist * 14.0f) * 0.95f;
    float sunHalo = exp(-sunDist * 2.6f) * (0.45f + bass * 0.18f) * blurGlow;
    sky += float3(1.00f, 0.95f, 0.82f) * sunHalo + float3(1.00f, 0.99f, 0.94f) * sunCore;

    // Two parallax cloud layers drifting across the sky
    float2 cloudUV1 = (p - mouseP * 0.03f * mouseReact) * 2.4f * scale + float2(t * 1.0f, t * 0.15f);
    float2 cloudUV2 = (p - mouseP * 0.06f * mouseReact) * 4.2f * scale + float2(t * 1.8f + 4.3f, -t * 0.12f);

    float n1 = CloudFbm(cloudUV1);
    float n2 = CloudFbm(cloudUV2);

    float density1 = smoothstep(0.46f, 0.78f, n1);
    float density2 = smoothstep(0.50f, 0.82f, n2);

    // Directional sunlight shading on cloud puffs
    float2 toSun = normalize(sunPos - p + 1e-4f);
    float n1Sun = CloudFbm(cloudUV1 + toSun * 0.14f);
    float lit1 = saturate(0.55f + (n1 - n1Sun) * 2.4f * intensity);

    float3 cloudShadow = float3(0.74f, 0.82f, 0.94f);
    float3 cloudBright = float3(1.00f, 0.99f, 0.97f);
    float3 cloudWarm   = float3(1.00f, 0.93f, 0.82f);

    float3 c1Col = lerp(cloudShadow, lerp(cloudBright, cloudWarm, exp(-sunDist * 1.8f) * 0.6f), lit1);
    float3 c2Col = lerp(float3(0.82f, 0.88f, 0.96f), cloudBright, saturate(n2 * 1.2f));

    float3 col = lerp(sky, c1Col, density1 * 0.88f);
    col = lerp(col, c2Col, density2 * 0.52f);

    // Subtle sunlit atmospheric bloom
    col += float3(1.00f, 0.95f, 0.86f) * exp(-sunDist * 3.8f) * 0.16f * blurGlow;

    col = HueShift(col, colorShift);
    col *= saturate(1.0f - 0.18f * vignette * dot(p, p));
    return float4(saturate(col), 1.0f);
}
