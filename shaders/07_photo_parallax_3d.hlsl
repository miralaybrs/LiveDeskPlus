#include "common.hlsli"

// 07_photo_parallax_3d.hlsl — Lively-style 3D Depth Parallax + Floating Atmospheric Particles

// Estimates a smooth pseudo-depth map [0=far, 1=near] directly from the photo
float EstimateDepth(float2 bgUV) {
    float3 blurCol = iBackground.SampleLevel(iSampler, saturate(bgUV), 3.5f).rgb;
    float luma = dot(blurCol, float3(0.299f, 0.587f, 0.114f));
    // Lower foreground elements & brighter highlights naturally feel closer to camera
    float verticalBias = smoothstep(0.05f, 0.95f, bgUV.y);
    return saturate(luma * 0.55f + verticalBias * 0.45f);
}

float ParticleLayer(float2 uv, float t, float scale, float speed, float2 parallax) {
    float2 st = (uv + parallax) * scale;
    st.y += t * speed;
    st.x += sin(t * 0.35f + st.y * 0.6f) * 0.25f;

    float2 id = floor(st);
    float2 gv = frac(st) - 0.5f;
    float2 rnd = Hash22(id);

    float2 pos = (rnd - 0.5f) * 0.65f;
    float d = length(gv - pos);
    float radius = lerp(0.015f, 0.065f, rnd.x);
    float glow = smoothstep(radius, radius * 0.15f, d);
    float twinkle = 0.55f + 0.45f * sin(t * (1.5f + rnd.y * 3.0f) + rnd.x * TAU);

    // Keep particle density tasteful and atmospheric
    float keep = step(0.68f, Hash21(id + 19.3f));
    return glow * twinkle * keep;
}

float4 main(PSIn input) : SV_Target {
    float2 res = max(iResolution, float2(1.0f, 1.0f));
    float2 uv = input.uv;
    float2 aspectUV = (input.pos.xy - 0.5f * res) / res.y;

    float speed      = iParams0.x;
    float intensity  = iParams0.y;
    float scale      = iParams0.z;
    float mouseReact = iParams0.w;
    float audioReact = iParams1.x;
    float blurGlow   = iParams1.y;
    float colorShift = iParams1.z;
    float vignette   = iParams1.w;

    float t = iTime * speed;

    // Normalized mouse offset [-1, 1] + gentle ambient camera breathing
    float2 mouseNorm = (iMouse.xy / res) * 2.0f - 1.0f;
    float2 idleDrift = float2(sin(t * 0.32f), cos(t * 0.24f)) * 0.18f;
    float2 camOffset = (mouseNorm * 0.85f * mouseReact + idleDrift) * 0.022f * intensity;

    // Slight zoom-in so parallax displacement never exposes border edges
    float breathZoom = 0.945f - 0.01f * sin(t * 0.45f) - iAudioEnergy.x * 0.015f * audioReact;
    float2 baseUV = (CoverUV(uv) - 0.5f) * breathZoom + 0.5f;

    // Iterative 3-step parallax occlusion refinement using photo's estimated depth
    float2 pUV = baseUV;
    float depth = EstimateDepth(pUV);
    pUV = baseUV - camOffset * (depth - 0.5f);
    depth = EstimateDepth(pUV);
    pUV = baseUV - camOffset * (depth - 0.5f) * 1.15f;

    // Subtle edge chromatic aberration for cinematic 3D lens feel
    float edgeFactor = dot(aspectUV, aspectUV) * 0.0035f * intensity;
    float2 caDir = normalize(aspectUV + 1e-4f) * edgeFactor;

    float3 col;
    col.r = iBackground.SampleLevel(iSampler, saturate(pUV + caDir), 0.0f).r;
    col.g = iBackground.SampleLevel(iSampler, saturate(pUV), 0.0f).g;
    col.b = iBackground.SampleLevel(iSampler, saturate(pUV - caDir), 0.0f).b;

    // Atmospheric floating dust motes / bokeh embers at 3 parallax depths
    float pFar  = ParticleLayer(aspectUV, t, 9.0f * scale,  0.14f, camOffset * 1.5f);
    float pMid  = ParticleLayer(aspectUV + 3.1f, t, 6.0f * scale,  0.22f, camOffset * 3.2f);
    float pNear = ParticleLayer(aspectUV - 1.7f, t, 3.8f * scale,  0.32f, camOffset * 5.5f);

    float3 warmDust = float3(1.00f, 0.86f, 0.65f);
    float3 coolDust = float3(0.60f, 0.84f, 1.00f);
    col += lerp(coolDust, warmDust, 0.5f + 0.5f * sin(t * 0.2f)) * (pFar * 0.22f + pMid * 0.35f + pNear * 0.50f) * blurGlow;

    col = HueShift(col, colorShift);
    col *= saturate(1.0f - 0.52f * vignette * dot(aspectUV, aspectUV));
    return float4(saturate(col), 1.0f);
}
