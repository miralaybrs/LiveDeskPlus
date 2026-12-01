#include "common.hlsli"

// 02_rain_on_glass.hlsl — Procedural rain droplets on glass with refraction & bokeh backdrop

float3 CityBokehBackdrop(float2 uv, float blurAmount) {
    // User-customizable rainy sky gradient
    float2 gradUV = saturate(uv + 0.5f);
    float3 bg = BgGradient(gradUV);

    // Horizon glow tinted by secondary gradient color
    float horizon = exp(-abs(uv.y + 0.08f) * 4.5f);
    bg += (iBgColorB.rgb * 0.35f + float3(0.06f, 0.04f, 0.09f)) * horizon;

    // Procedural out-of-focus neon city lights
    [unroll]
    for (int i = 0; i < 18; ++i) {
        float fi = (float)i;
        float2 seed = Hash22(float2(fi * 17.3f, fi * 31.7f));
        float2 lightPos = float2(
            (seed.x - 0.5f) * 1.85f + sin(iTime * 0.15f + fi) * 0.04f,
            (seed.y - 0.5f) * 0.95f
        );

        float radius = lerp(0.04f, 0.13f, frac(seed.x * 7.13f)) * blurAmount;
        float d = length(uv - lightPos);
        float bokeh = smoothstep(radius, radius * 0.25f, d);
        float ring = smoothstep(radius, radius * 0.72f, d) * smoothstep(radius * 0.45f, radius * 0.85f, d);

        float3 lightCol = CosinePalette(
            seed.x * 0.85f + 0.1f,
            float3(0.55f, 0.48f, 0.52f),
            float3(0.45f, 0.42f, 0.45f),
            float3(1.0f, 0.9f, 0.8f),
            float3(0.02f, 0.28f, 0.62f)
        );

        float pulse = 0.82f + 0.18f * sin(iTime * (1.2f + seed.y * 2.0f) + fi);
        bg += lightCol * (bokeh * 0.24f + ring * 0.18f) * pulse;
    }

    return bg;
}

// Returns float3(offset.xy, mask) for a layer of sliding raindrops + trailing micro-drops
float3 RainLayer(float2 uv, float t, float scale) {
    float2 aspect = float2(2.0f, 1.0f);
    float2 st = uv * scale * aspect;
    st.y += t * 0.25f;

    float2 id = floor(st);
    float n = Hash21(id);
    t += n * TAU;

    // Slight vertical stagger per column
    float2 gv = frac(st) - 0.5f;

    // Horizontal wiggle as the droplet slides down the glass
    float w = uv.y * 10.0f;
    float x = (n - 0.5f) * 0.72f;
    x += (0.4f - abs(x)) * sin(3.0f * w) * pow(max(sin(w), 0.0f), 6.0f) * 0.45f;

    // Sawtooth-like gravity drop motion (pauses then slides down)
    float y = -sin(t + sin(t + sin(t) * 0.5f)) * 0.42f;
    y -= (gv.x - x) * (gv.x - x);

    float2 dropPos = (gv - float2(x, y)) / aspect;
    float drop = smoothstep(0.055f, 0.028f, length(dropPos));

    // Trailing micro-droplets behind the main drop
    float2 trailPos = (gv - float2(x, t * 0.25f)) / aspect;
    trailPos.y = (frac(trailPos.y * 8.0f) - 0.5f) / 8.0f;
    float trail = smoothstep(0.028f, 0.012f, length(trailPos));
    float fogTrail = smoothstep(-0.05f, 0.05f, dropPos.y);
    fogTrail *= smoothstep(0.5f, y, gv.y);
    trail *= fogTrail;
    fogTrail *= smoothstep(0.05f, 0.03f, abs(dropPos.x));

    float2 offset = drop * dropPos + trail * trailPos * 0.6f;
    float mask = saturate(drop + trail * 0.65f + fogTrail * 0.35f);
    return float3(offset, mask);
}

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

    float t = iTime * 0.55f * speed + iAudioEnergy.x * 0.15f * audioReact;

    // Flip Y into Y-up space so gravity pulls raindrops cleanly DOWNWARD on DX11 screens
    float2 rainUV = float2(uv.x, -uv.y);

    // Multi-layer procedural rain drops
    float3 layer1 = RainLayer(rainUV, t, 5.5f * scale);
    float3 layer2 = RainLayer(rainUV * 1.35f + float2(1.7f, 3.1f), t * 1.18f, 7.5f * scale);
    float3 layer3 = RainLayer(rainUV * 0.8f - float2(2.3f, 0.9f), t * 0.85f, 4.0f * scale);

    float2 refractOffset = layer1.xy * 1.45f + layer2.xy * 0.85f + layer3.xy * 1.15f;
    refractOffset.y = -refractOffset.y;
    float dropMask = saturate(layer1.z + layer2.z * 0.7f + layer3.z * 0.8f);

    // Mouse glass-wiper clear circle (stronger when left-clicking)
    float wipeRadius = (iMouse.z > 0.5f ? 0.22f : 0.12f) * mouseReact;
    float mouseClear = mouseReact > 0.01f ? smoothstep(wipeRadius, wipeRadius * 0.35f, length(uv - mouseUV)) : 0.0f;

    // Clearer, sharper backdrop inside droplets & wiped area; fogged glass elsewhere
    float blurFactor = lerp(1.35f * max(blurGlow, 0.25f), 0.68f, saturate(dropMask + mouseClear * 0.75f));
    float2 refractedUV = uv - refractOffset * 2.8f * intensity;

    // Subtle chromatic dispersion through water droplets
    float3 col;
    col.r = CityBokehBackdrop(refractedUV + refractOffset * 0.18f * intensity, blurFactor).r;
    col.g = CityBokehBackdrop(refractedUV, blurFactor).g;
    col.b = CityBokehBackdrop(refractedUV - refractOffset * 0.18f * intensity, blurFactor).b;

    // Specular rim highlight on droplets
    float spec = saturate(dot(normalize(float3(refractOffset * 22.0f, 1.0f)), normalize(float3(-0.4f, -0.7f, 0.6f))));
    spec = pow(max(spec, 0.0f), 18.0f) * dropMask * 0.55f * intensity;
    col += float3(0.65f, 0.82f, 1.0f) * spec;

    // Subtle cool condensation tint on unwiped foggy glass
    float fogTint = (1.0f - saturate(dropMask * 0.85f + mouseClear * 0.85f)) * 0.06f * blurGlow;
    col += float3(0.18f, 0.26f, 0.38f) * fogTint;

    // Filmic tone mapping, hue shift & vignette
    col = 1.0f - exp(-col * 1.35f);
    col = HueShift(col, colorShift);
    col *= saturate(1.0f - 0.70f * vignette * dot(uv, uv));

    return float4(saturate(col), 1.0f);
}
