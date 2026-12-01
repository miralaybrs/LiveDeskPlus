#include "common.hlsli"

// 13_photo_sunbeams.hlsl — Warm sunlit volumetric god-rays & floating pastel light petals over your photo

float PetalLayer(float2 uv, float t, float scale, float2 drift) {
    // Downward-falling gentle petals (Y-down DX11 -> subtract t from st.y to fall downward)
    float2 st = uv * scale;
    st.y -= t * 0.35f;
    st.x += sin(t * 0.8f + st.y * 0.9f) * 0.35f + drift.x;

    float2 id = floor(st);
    float2 gv = frac(st) - 0.5f;
    float2 rnd = Hash22(id);

    float2 pos = (rnd - 0.5f) * 0.60f;
    float2 d = mul(gv - pos, Rot2D(t * (1.2f + rnd.x * 1.5f) + rnd.y * TAU));
    // Soft oval petal shape
    float oval = length(d * float2(1.0f, 2.2f));
    float radius = lerp(0.045f, 0.105f, rnd.x);
    float shape = smoothstep(radius, radius * 0.25f, oval);
    float keep = step(0.64f, Hash21(id + 41.2f));
    return shape * keep;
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

    float t = iTime * speed;
    float bass = iAudioEnergy.x * audioReact;

    // 1. Sample user's photo cleanly with original colors & gentle breathing
    float zoom = 0.985f - 0.008f * sin(t * 0.35f);
    float2 bgUV = (CoverUV(uv) - 0.5f) * zoom + 0.5f;
    float3 col = iBackground.SampleLevel(iSampler, saturate(bgUV), 0.0f).rgb;

    // 2. Volumetric sunlit god-rays radiating from upper-left / mouse-steered sun
    float2 sunOrigin = float2(-0.55f, -0.52f) + mouseP * 0.28f * mouseReact;
    float2 toPixel = p - sunOrigin;
    float dist = length(toPixel);
    float ang = atan2(toPixel.y, toPixel.x);

    float rays1 = 0.5f + 0.5f * sin(ang * 9.0f * scale + t * 0.45f);
    float rays2 = 0.5f + 0.5f * sin(ang * 16.0f * scale - t * 0.32f + 1.4f);
    float rayBeam = pow(max(rays1 * 0.65f + rays2 * 0.35f, 0.0f), 2.4f);
    float rayFade = exp(-dist * 1.15f);

    float3 warmSun = float3(1.00f, 0.94f, 0.80f);
    float sunGlow = exp(-dist * 2.2f) * 0.32f;
    col += warmSun * (rayBeam * rayFade * (0.28f + bass * 0.16f) + sunGlow) * intensity * blurGlow;

    // 3. Soft drifting pastel blossom / sunlit light petals falling gently downward
    float2 wind = float2(mouseP.x * 0.25f * mouseReact, 0.0f);
    float pet1 = PetalLayer(p, t, 5.2f * scale, wind);
    float pet2 = PetalLayer(p + float2(2.1f, 0.7f), t * 1.28f, 8.0f * scale, wind * 1.5f);

    float3 petalCol1 = float3(1.00f, 0.88f, 0.93f); // Soft sakura pink-white
    float3 petalCol2 = float3(1.00f, 0.96f, 0.86f); // Warm sunlit cream
    col = lerp(col, petalCol1, saturate(pet1 * 0.72f * intensity));
    col += petalCol2 * pet2 * 0.55f * blurGlow;

    col = HueShift(col, colorShift);
    col *= saturate(1.0f - 0.22f * vignette * dot(p, p));
    return float4(saturate(col), 1.0f);
}
