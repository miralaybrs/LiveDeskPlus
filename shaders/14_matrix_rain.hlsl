#include "common.hlsli"

// 14_matrix_rain.hlsl — Iconic cascading digital Matrix code rain (falls cleanly downward)

// Procedural crisp digital glyph bitmap inside a cell uv in [0, 1]
float DigitalGlyph(float2 cellUV, float seed) {
    float2 g = floor(cellUV * float2(5.0f, 7.0f));
    if (g.x < 1.0f || g.x > 3.0f || g.y < 1.0f || g.y > 5.0f) return 0.0f;
    // Symmetric tech-glyph bit pattern
    float symX = min(g.x, 4.0f - g.x);
    float bit = step(0.45f, Hash21(float2(symX + seed * 17.3f, g.y + seed * 31.7f)));
    // Soft pixel borders for crisp CRT/LCD look
    float2 sub = frac(cellUV * float2(5.0f, 7.0f));
    float mask = smoothstep(0.05f, 0.18f, sub.x) * smoothstep(0.95f, 0.82f, sub.x) *
                 smoothstep(0.05f, 0.18f, sub.y) * smoothstep(0.95f, 0.82f, sub.y);
    return bit * mask;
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

    // Gentle magnetic ripple around mouse cursor
    float2 toMouse = p - mouseP;
    float mDist = length(toMouse);
    float mBoost = exp(-mDist * 4.5f) * mouseReact;
    float2 warpUV = uv + normalize(toMouse + 1e-4f) * mBoost * 0.012f;

    // Subtle customizable dark-tinted gradient base so Matrix isn't flat dead black
    float3 bg = BgGradient(uv) * 0.35f;

    // 2 parallax layers of falling Matrix columns
    float cols1 = floor(58.0f * scale);
    float rows1 = floor(cols1 * (res.y / res.x));

    float2 grid1 = warpUV * float2(cols1, rows1);
    float2 cellId1 = floor(grid1);
    float2 cellUV1 = frac(grid1);

    float colRnd = Hash21(float2(cellId1.x, 13.7f));
    float colSpeed = lerp(5.5f, 13.5f, colRnd);
    // Subtract t * colSpeed from cellId1.y so drops fall DOWNWARD in DX11 Y-down space
    float streamLen = lerp(14.0f, 28.0f, Hash21(float2(cellId1.x, 47.1f)));
    float phase = frac((cellId1.y - t * colSpeed) / streamLen + colRnd);

    // Leading head is near phase == 1.0 (bottom of stream), tail fades upward toward 0.0
    float head = smoothstep(0.92f, 1.0f, phase);
    float tail = pow(saturate(phase), 3.2f);

    // Rapidly morphing glyph seed per cell
    float tick = floor(t * (3.5f + colRnd * 5.0f) + Hash21(cellId1) * 19.0f);
    float glyphSeed = floor(Hash21(cellId1 + tick * 0.13f) * 97.0f);
    float glyph = DigitalGlyph(cellUV1, glyphSeed);

    // Classic phosphor emerald green + bright white-mint leading character
    float3 matrixGreen = float3(0.10f, 0.96f, 0.42f);
    float3 matrixHead  = float3(0.86f, 1.00f, 0.92f);

    float3 col = bg;
    col += matrixGreen * glyph * tail * (0.95f + bass * 0.45f) * intensity;
    col += matrixHead * glyph * head * 1.35f * intensity;

    // Soft phosphor bloom glow behind active streams
    col += matrixGreen * tail * 0.14f * blurGlow * (1.0f + mBoost * 0.8f);

    // Faint distant background layer for 3D cyber depth
    float2 grid2 = warpUV * float2(cols1 * 1.6f, rows1 * 1.6f);
    float2 cellId2 = floor(grid2);
    float2 cellUV2 = frac(grid2);
    float colRnd2 = Hash21(float2(cellId2.x, 91.3f));
    float phase2 = frac((cellId2.y - t * lerp(3.0f, 7.5f, colRnd2)) / 22.0f + colRnd2);
    float glyph2 = DigitalGlyph(cellUV2, floor(Hash21(cellId2 + floor(t * 2.5f) * 0.11f) * 64.0f));
    col += matrixGreen * glyph2 * pow(saturate(phase2), 4.0f) * 0.32f * intensity;

    // Cursor energy highlight
    col += float3(0.25f, 1.00f, 0.65f) * mBoost * 0.18f * blurGlow;

    col = HueShift(col, colorShift);
    col *= saturate(1.0f - 0.38f * vignette * dot(p, p));
    return float4(saturate(col), 1.0f);
}
