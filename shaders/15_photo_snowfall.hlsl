#include "common.hlsli"

// 15_photo_snowfall.hlsl — Cozy multi-layer soft bokeh snowfall drifting downward over your photo

float SnowLayer(float2 uv, float t, float scale, float fallSpeed, float windX, float softness) {
    // In DX11 Y-down space, subtracting fallSpeed*t from st.y makes snowflakes fall DOWNWARD
    float2 st = uv * scale;
    st.y -= t * fallSpeed;
    st.x -= windX * t * 0.35f;

    float2 id = floor(st);
    float2 gv = frac(st) - 0.5f;
    float2 rnd = Hash22(id);

    // Natural gentle horizontal flutter per snowflake
    float sway = sin(t * (1.1f + rnd.x * 1.4f) + rnd.y * TAU) * 0.24f;
    float2 flakePos = (rnd - 0.5f) * 0.58f + float2(sway, 0.0f);

    float d = length(gv - flakePos);
    float radius = lerp(0.035f, 0.105f, rnd.y);
    float flake = smoothstep(radius, radius * (0.20f - softness * 0.10f), d);
    float twinkle = 0.72f + 0.28f * sin(t * (2.0f + rnd.x * 3.0f) + rnd.y * TAU);

    // Keep natural density
    float keep = step(0.42f, Hash21(id + 23.7f));
    return flake * twinkle * keep;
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

    // 1. Sample user's photo cleanly with 100% original colors
    float2 bgUV = CoverUV(uv);
    float3 col = iBackground.SampleLevel(iSampler, saturate(bgUV), 0.0f).rgb;

    // Wind steered gently by mouse X position
    float wind = mouseP.x * 1.35f * mouseReact + 0.18f * sin(t * 0.25f);

    // 2. 4 depth layers of falling snowflakes (far tiny flakes -> near soft bokeh flakes)
    float sFar  = SnowLayer(p, t, 14.0f * scale, 0.55f, wind * 0.4f, 0.2f);
    float sMid1 = SnowLayer(p + float2(1.7f, 0.4f), t, 9.5f * scale, 0.85f, wind * 0.8f, 0.35f);
    float sMid2 = SnowLayer(p - float2(2.3f, 1.1f), t, 6.2f * scale, 1.18f, wind * 1.1f, 0.55f);
    float sNear = SnowLayer(p + float2(0.8f, 2.9f), t, 3.6f * scale, 1.55f, wind * 1.5f, 0.85f);

    float snow = (sFar * 0.38f + sMid1 * 0.58f + sMid2 * 0.78f + sNear * 0.92f) * intensity;
    float3 snowColor = float3(0.96f, 0.98f, 1.00f);

    // Soft additive + alpha blend so snow looks luminous over both dark and bright photos
    col = lerp(col, snowColor, saturate(snow * 0.82f));
    col += snowColor * snow * (0.14f + bass * 0.12f) * blurGlow;

    col = HueShift(col, colorShift);
    col *= saturate(1.0f - 0.28f * vignette * dot(p, p));
    return float4(saturate(col), 1.0f);
}
