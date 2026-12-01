#include "common.hlsli"

// 05_photo_rain.hlsl — Lively Wallpaper-style realistic rain droplets & foggy glass over your photo

// Returns float3(refractOffset.xy, dropMask)
float3 SlidingRainLayer(float2 uv, float t, float scale) {
    float2 aspect = float2(2.0f, 1.0f);
    float2 st = uv * scale * aspect;
    st.y += t * 0.24f;

    float2 id = floor(st);
    float n = Hash21(id);
    t += n * TAU;

    float2 gv = frac(st) - 0.5f;

    // Horizontal wiggle as droplet runs down the window
    float w = uv.y * 10.0f;
    float x = (n - 0.5f) * 0.72f;
    x += (0.4f - abs(x)) * sin(3.0f * w) * pow(max(sin(w), 0.0f), 6.0f) * 0.45f;

    // Gravity slide with realistic stick-slip pauses
    float y = -sin(t + sin(t + sin(t) * 0.5f)) * 0.42f;
    y -= (gv.x - x) * (gv.x - x);

    float2 dropPos = (gv - float2(x, y)) / aspect;
    float drop = smoothstep(0.058f, 0.026f, length(dropPos));

    // Micro-droplets left behind in the trail
    float2 trailPos = (gv - float2(x, t * 0.24f)) / aspect;
    trailPos.y = (frac(trailPos.y * 8.0f) - 0.5f) / 8.0f;
    float trail = smoothstep(0.026f, 0.011f, length(trailPos));
    float fogTrail = smoothstep(-0.05f, 0.05f, dropPos.y);
    fogTrail *= smoothstep(0.5f, y, gv.y);
    trail *= fogTrail;
    fogTrail *= smoothstep(0.05f, 0.028f, abs(dropPos.x));

    float2 offset = drop * dropPos + trail * trailPos * 0.65f;
    float mask = saturate(drop + trail * 0.65f + fogTrail * 0.45f);
    return float3(offset, mask);
}

// Static condensation droplets that appear and slowly fade
float3 StaticDropsLayer(float2 uv, float t) {
    float2 st = uv * 28.0f;
    float2 id = floor(st);
    float2 gv = frac(st) - 0.5f;
    float2 rnd = Hash22(id);

    float2 p = gv - (rnd - 0.5f) * 0.65f;
    float phase = frac(t * 0.08f + rnd.x);
    float fade = smoothstep(0.0f, 0.12f, phase) * smoothstep(1.0f, 0.65f, phase);
    float size = lerp(0.10f, 0.24f, rnd.y) * fade;
    float d = smoothstep(size, size * 0.35f, length(p));
    return float3(p * d * 0.25f, d * 0.5f);
}

float4 main(PSIn input) : SV_Target {
    float2 res = max(iResolution, float2(1.0f, 1.0f));
    float2 aspectUV = (input.pos.xy - 0.5f * res) / res.y;
    float2 mouseAspectUV = (iMouse.xy - 0.5f * res) / res.y;

    float speed      = iParams0.x;
    float intensity  = iParams0.y;
    float scale      = iParams0.z;
    float mouseReact = iParams0.w;
    float audioReact = iParams1.x;
    float blurGlow   = iParams1.y;
    float colorShift = iParams1.z;
    float vignette   = iParams1.w;

    float t = iTime * 0.55f * speed + iAudioEnergy.x * 0.12f * audioReact;

    // Flip Y into Y-up space so gravity pulls all raindrops cleanly DOWNWARD on DX11 screens
    float2 rainUV = float2(aspectUV.x, -aspectUV.y);

    // Multi-layer sliding raindrops + static condensation
    float3 r1 = SlidingRainLayer(rainUV, t, 5.2f * scale);
    float3 r2 = SlidingRainLayer(rainUV * 1.32f + float2(1.9f, 2.7f), t * 1.15f, 7.2f * scale);
    float3 r3 = SlidingRainLayer(rainUV * 0.82f - float2(2.1f, 0.8f), t * 0.86f, 3.8f * scale);
    float3 st = StaticDropsLayer(rainUV * scale, iTime * max(speed, 0.2f));

    float2 refractOffset = r1.xy * 1.35f + r2.xy * 0.80f + r3.xy * 1.05f + st.xy * 0.60f;
    refractOffset.y = -refractOffset.y;
    float dropMask = saturate(r1.z + r2.z * 0.72f + r3.z * 0.80f + st.z * 0.55f);

    // Interactive mouse glass wiper (stronger when left-clicking)
    float wipeRadius = (iMouse.z > 0.5f ? 0.24f : 0.13f) * mouseReact;
    float mouseWipe = mouseReact > 0.01f ? smoothstep(wipeRadius, wipeRadius * 0.35f, length(aspectUV - mouseAspectUV)) : 0.0f;

    // Hardware mip-blurred photo for foggy condensation, crisp mip 0 inside droplets & wiped area
    float clarity = saturate(dropMask * 0.95f + mouseWipe * 0.90f);
    float mipLevel = lerp(3.2f * blurGlow, 0.0f, clarity);

    float2 bgUV = CoverUV(input.uv);
    float2 refractedUV = saturate(bgUV - refractOffset * 1.65f * intensity);

    // Sample refracted photo with subtle chromatic dispersion through water
    float3 col;
    col.r = iBackground.SampleLevel(iSampler, saturate(refractedUV + refractOffset * 0.12f * intensity), mipLevel).r;
    col.g = iBackground.SampleLevel(iSampler, refractedUV, mipLevel).g;
    col.b = iBackground.SampleLevel(iSampler, saturate(refractedUV - refractOffset * 0.12f * intensity), mipLevel).b;

    // Specular rim highlight on raindrops
    float3 nrm = normalize(float3(refractOffset * 26.0f, 1.0f));
    float spec = pow(max(dot(nrm, normalize(float3(-0.35f, -0.75f, 0.55f))), 0.0f), 20.0f);
    col += float3(0.75f, 0.88f, 1.0f) * spec * dropMask * 0.45f * intensity;

    // Subtle neutral glass condensation softness (preserves original photo colors faithfully)
    float fogAmount = 1.0f - clarity;
    col = lerp(col, col * 0.96f + float3(0.015f, 0.015f, 0.018f), saturate(fogAmount * 0.30f * blurGlow));

    // Subtle distant lightning flash reacting to bass peaks
    float flash = smoothstep(0.78f, 1.0f, iAudioEnergy.x * audioReact) * 0.14f;
    col += float3(0.85f, 0.90f, 1.0f) * flash;

    col = HueShift(col, colorShift);
    col *= saturate(1.0f - 0.44f * vignette * dot(aspectUV, aspectUV));
    return float4(saturate(col), 1.0f);
}
