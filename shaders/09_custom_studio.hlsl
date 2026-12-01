#include "common.hlsli"

// 09_custom_studio.hlsl — All-in-One Customizable Photo FX Studio
// Mix 3D Parallax + Downward Rain + Floating Glowing Embers + Audio Pulse directly from the Studio sliders!

float EstimateDepth(float2 bgUV) {
    float3 blurCol = iBackground.SampleLevel(iSampler, saturate(bgUV), 3.5f).rgb;
    float luma = dot(blurCol, float3(0.299f, 0.587f, 0.114f));
    return saturate(luma * 0.55f + smoothstep(0.05f, 0.95f, bgUV.y) * 0.45f);
}

float3 RainDropLayer(float2 uv, float t, float scale) {
    float2 aspect = float2(2.0f, 1.0f);
    float2 st = uv * scale * aspect;
    st.y += t * 0.24f;
    float2 id = floor(st);
    float n = Hash21(id);
    t += n * TAU;
    float2 gv = frac(st) - 0.5f;
    float x = (n - 0.5f) * 0.70f;
    float y = -sin(t + sin(t + sin(t) * 0.5f)) * 0.42f;
    y -= (gv.x - x) * (gv.x - x);
    float2 dropPos = (gv - float2(x, y)) / aspect;
    float drop = smoothstep(0.055f, 0.025f, length(dropPos));
    return float3(drop * dropPos, drop);
}

float EmberLayer(float2 uv, float t, float scale, float2 offset) {
    float2 st = (uv + offset) * scale;
    st.y += t * 0.22f; // Gently rising warm/neon embers
    st.x += sin(t * 0.4f + st.y * 0.7f) * 0.25f;
    float2 id = floor(st);
    float2 gv = frac(st) - 0.5f;
    float2 rnd = Hash22(id);
    float d = length(gv - (rnd - 0.5f) * 0.65f);
    float r = lerp(0.014f, 0.055f, rnd.x);
    float glow = smoothstep(r, r * 0.15f, d);
    float twinkle = 0.55f + 0.45f * sin(t * (1.8f + rnd.y * 3.0f) + rnd.x * TAU);
    return glow * twinkle * step(0.66f, Hash21(id + 7.1f));
}

float4 main(PSIn input) : SV_Target {
    float2 res = max(iResolution, float2(1.0f, 1.0f));
    float2 uv = input.uv;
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

    float t = iTime * speed;
    float bass = iAudioEnergy.x * audioReact;
    float mid  = iAudioEnergy.y * audioReact;

    // 1. 3D Parallax + Audio Breathing Zoom
    float2 mouseNorm = (iMouse.xy / res) * 2.0f - 1.0f;
    float2 camOffset = (mouseNorm * 0.85f * mouseReact + float2(sin(t * 0.3f), cos(t * 0.22f)) * 0.15f) * 0.018f * intensity;
    float zoom = 0.945f - min(bass * 0.04f, 0.12f) - 0.008f * sin(t * 0.45f);
    float2 baseUV = (CoverUV(uv) - 0.5f) * zoom + 0.5f;
    float depth = EstimateDepth(baseUV);
    float2 pUV = baseUV - camOffset * (depth - 0.5f) * 1.2f;

    // 2. Downward Rain Refraction (Y-up space -> falls cleanly downward)
    float2 rainUV = float2(aspectUV.x, -aspectUV.y);
    float3 r1 = RainDropLayer(rainUV, t * 0.55f, 4.8f * scale);
    float3 r2 = RainDropLayer(rainUV * 1.35f + 1.7f, t * 0.65f, 6.8f * scale);
    float2 refractOffset = (r1.xy * 1.2f + r2.xy * 0.7f) * intensity;
    refractOffset.y = -refractOffset.y;
    float dropMask = saturate(r1.z + r2.z * 0.7f);

    float2 finalUV = saturate(pUV - refractOffset * 1.35f);
    float mip = max(blurGlow - 1.0f, 0.0f) * (1.0f - dropMask) * 1.8f;

    // Subtle RGB chromatic split on bass + rain refraction
    float ca = (0.0012f + bass * bass * 0.008f) * intensity;
    float2 caDir = normalize(aspectUV + 1e-4f) * ca;

    float3 col;
    col.r = iBackground.SampleLevel(iSampler, saturate(finalUV + caDir), mip).r;
    col.g = iBackground.SampleLevel(iSampler, finalUV, mip).g;
    col.b = iBackground.SampleLevel(iSampler, saturate(finalUV - caDir), mip).b;

    // Droplet specular glint
    float spec = pow(max(dot(normalize(float3(refractOffset * 22.0f, 1.0f)), normalize(float3(-0.35f, -0.75f, 0.55f))), 0.0f), 20.0f);
    col += float3(0.75f, 0.90f, 1.0f) * spec * dropMask * 0.4f;

    // 3. Floating Glowing Embers / Bokeh Particles
    float e1 = EmberLayer(aspectUV, t, 5.5f * scale, camOffset * 2.5f);
    float e2 = EmberLayer(aspectUV + 2.3f, t * 1.2f, 3.6f * scale, camOffset * 4.5f);
    float3 emberCol = CosinePalette(
        t * 0.08f + colorShift,
        float3(0.75f, 0.65f, 0.55f),
        float3(0.25f, 0.25f, 0.35f),
        float3(1.0f, 1.0f, 1.0f),
        float3(0.05f, 0.25f, 0.55f)
    );
    col += emberCol * (e1 * 0.45f + e2 * 0.65f) * blurGlow * (0.7f + mid * 0.8f);

    // 4. Interactive Cursor Glow
    float mDist = length(aspectUV - mouseAspectUV);
    float mGlow = exp(-mDist * (8.0f / max(mouseReact, 0.2f))) * (iMouse.z > 0.5f ? 0.35f : 0.14f) * mouseReact * blurGlow;
    col += emberCol * mGlow;

    col = HueShift(col, colorShift);
    col *= saturate(1.0f - 0.50f * vignette * dot(aspectUV, aspectUV));
    return float4(saturate(col), 1.0f);
}
